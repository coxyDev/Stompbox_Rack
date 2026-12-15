// Three stages of drive: low-gain overdrives, mid-gain overdrives and solo
// boosts. Original, simplified models of the familiar circuit families; none is
// a component-for-component copy of a particular product.
#pragma once
#include "Common.h"

namespace fx
{
// ---- clipping stages, 4x oversampled ----------------------------------------
class Drive
{
public:
    enum class Voice
    {
        clear,      // transparent: separate bass (before clipping) and treble (after)
        blues,      // open, lightly compressed low gain
        gilded,     // clean blended with a germanium-clipped path, big output
        mid,        // mid hump: lows stay clean, one tone control
        open,       // fuller and more natural, "spectrum" tone
        day         // open low-to-mid gain with a hot switch
    };
    static constexpr int kLatency = Oversampler4x::kLatency;

    struct Params
    {
        float gain = 0.5f;
        float tone = 0.5f;          // treble, tone or spectrum
        float bass = 0.6f;          // clear only
        float levelDb = 0.0f;       // 0 is about unity with the pedal at its defaults
        int mode = 0;               // clear: open, warm, tight
        bool toggle = false;        // open: bass cut, day: hot
    };

    explicit Drive (Voice v) : voice (v) {}

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (auto* s : { &gain, &level, &active }) s->prepare (sr);
        for (auto& c : ch) c.dry.prepare (kLatency + 8);
        setParams (params);
        gain.snap(); level.snap();
        reset();
    }

    void reset()
    {
        for (auto& c : ch)
        {
            c.os.reset(); c.dry.reset();
            c.pre.reset(); c.clean.reset(); c.post.reset(); c.split.reset(); c.dc.reset();
            c.low.reset(); c.high.reset();
        }
    }

    void setActive (bool on) { active.set (on ? 1.0f : 0.0f); }

    void setParams (const Params& p)
    {
        params = p;
        gain.set (clampf (p.gain, 0.0f, 1.0f));
        level.set (dbToGain (p.levelDb + makeup()));

        const double os = sr * 4.0;
        const float t = clampf (p.tone, 0.0f, 1.0f);
        for (auto& c : ch)
        {
            c.dc.setCutoff (15.0f, os);
            switch (voice)
            {
                case Voice::clear:
                    c.pre.setCutoff (700.0f * std::pow (0.05f, clampf (p.bass, 0.0f, 1.0f)), os);
                    c.post.setCutoff (1200.0f * std::pow (14.0f, t), os);
                    break;
                case Voice::blues:
                    c.pre.setCutoff (160.0f, os);
                    c.clean.setCutoff (80.0f, os);
                    c.post.setCutoff (1400.0f * std::pow (9.0f, t), os);
                    break;
                case Voice::gilded:
                    c.pre.setCutoff (280.0f, os);
                    c.post.setCutoff (4500.0f, os);
                    c.high.shelf (os, 1200.0, (t - 0.5f) * 22.0f, true);
                    break;
                case Voice::mid:
                    c.pre.setCutoff (720.0f, os);
                    c.post.setCutoff (5600.0f, os);
                    c.clean.setCutoff (60.0f, os);
                    c.split.setCutoff (723.0f, os);
                    break;
                case Voice::open:
                    c.pre.setCutoff (p.toggle ? 380.0f : 190.0f, os);
                    c.clean.setCutoff (p.toggle ? 220.0f : 40.0f, os);
                    c.post.setCutoff (6500.0f, os);
                    c.low.peak (os, 900.0, 0.7, 4.0 - 7.0 * t);
                    c.high.shelf (os, 2000.0, -8.0 + 16.0 * t, true);
                    break;
                case Voice::day:
                    c.pre.setCutoff (95.0f, os);
                    c.clean.setCutoff (60.0f, os);
                    c.post.setCutoff (1500.0f * std::pow (10.0f, t), os);
                    break;
            }
        }
    }

    void process (float* left, float* right, int n)
    {
        float* io[2] = { left, right };
        for (int i = 0; i < n; ++i)
        {
            const float g = gain.next(), out = level.next(), a = active.next();
            const float amount = stageGain (g);
            for (int k = 0; k < 2; ++k)
            {
                auto& c = ch[(size_t) k];
                const float x = io[k][i];
                c.dry.push (x);
                const float dry = c.dry.readInt (kLatency + 1);

                float up[4];
                c.os.upsample (x, up);
                for (float& s : up) s = c.dc.hp (shape (c, s, g, amount));
                const float wet = c.os.downsample (up) * out;
                io[k][i] = dry + a * (wet - dry);
            }
        }
    }

    // rounded clip, the knee of op-amp feedback diodes
    static float clipSoft (float x, float limit)
    {
        const float u = x / limit;
        return x / std::sqrt (1.0f + u * u);
    }
    // sharper knee, diodes to ground
    static float clipFirm (float x, float limit)
    {
        const float u = std::abs (x) / limit;
        return x / std::cbrt (1.0f + u * u * u);
    }

private:
    struct Channel
    {
        Oversampler4x os;
        DelayLine dry;
        OnePole pre, clean, post, split, dc;
        Biquad low, high;
    };

    float stageGain (float g) const
    {
        switch (voice)
        {
            case Voice::clear:  return 1.0f + 45.0f * g * g;
            case Voice::blues:  return 2.0f + 60.0f * g * g;
            case Voice::gilded: return 2.0f + 80.0f * g * g;
            case Voice::mid:    return 12.0f + 106.0f * g;
            case Voice::open:   return 5.0f + 80.0f * g * g;
            case Voice::day:    return (2.0f + 40.0f * g * g) * (params.toggle ? 3.0f : 1.0f);
        }
        return 1.0f;
    }

    float shape (Channel& c, float x, float g, float amount) const
    {
        const float t = clampf (params.tone, 0.0f, 1.0f);
        switch (voice)
        {
            case Voice::clear:
            {
                // lows that the bass control removes still pass clean, at unity
                const float v = (amount - 1.0f) * c.pre.hp (x);
                const float up = params.mode == 0 ? 0.9f : params.mode == 1 ? 0.5f : 0.45f;
                const float down = params.mode == 2 ? 0.45f : 0.9f;
                return c.post.lp (x + clipSoft (v, v >= 0.0f ? up : down));
            }
            case Voice::blues:
            {
                const float d = clipSoft (amount * c.pre.hp (x), 0.55f);
                return c.post.lp (0.85f * d + 0.3f * c.clean.hp (x));
            }
            case Voice::gilded:
            {
                const float d = c.post.lp (clipFirm (amount * c.pre.hp (x), 0.33f));
                const float driven = std::min (1.0f, g * 4.0f) * (0.4f + 1.1f * g);
                return c.high.process (x * (1.0f - 0.55f * g) + driven * d);
            }
            case Voice::mid:
            {
                const float v = c.post.lp ((amount - 1.0f) * c.pre.hp (x));
                const float y = c.clean.hp (x + clipFirm (v, 0.5f));
                const float low = c.split.lp (y);
                return low + (y - low) * (0.15f + 1.2f * t);
            }
            case Voice::open:
            {
                const float v = (amount - 1.0f) * c.pre.hp (x);
                const float y = c.post.lp (c.clean.hp (x) + clipSoft (v, v >= 0.0f ? 0.6f : 0.75f));
                return c.high.process (c.low.process (y));
            }
            case Voice::day:
            {
                const float d = clipSoft (amount * c.pre.hp (x), 0.75f);
                return c.post.lp (0.8f * d + 0.35f * c.clean.hp (x));
            }
        }
        return x;
    }

    // trims so that each pedal comes in at about the level of the bypassed signal
    float makeup() const
    {
        switch (voice)
        {
            case Voice::clear:  return -12.6f;
            case Voice::blues:  return -9.6f;
            case Voice::gilded: return -7.2f;
            case Voice::mid:    return -10.8f;
            case Voice::open:   return -13.9f;
            case Voice::day:    return -10.8f;
        }
        return 0.0f;
    }

    const Voice voice;
    Params params;
    double sr = 48000.0;
    std::array<Channel, 2> ch;
    Smoothed gain, level, active;
};

// ---- solo boosts: clean, no oversampling, no added delay ---------------------
class Boost
{
public:
    enum class Voice { clean, treble, solo };

    struct Params
    {
        float boostDb = 6.0f;
        float tone = 0.0f;          // -1 dark to +1 bright
        float lowCutHz = 20.0f;     // clean
        int range = 0;              // treble: treble, mid, full
        float midDb = 5.0f;         // solo
        float focusHz = 900.0f;     // solo
    };

    explicit Boost (Voice v) : voice (v) {}

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (auto* s : { &gain, &active }) s->prepare (sr);
        setParams (params);
        gain.snap();
        reset();
    }

    void reset()
    {
        for (auto& c : ch) { c.hp.reset(); c.mid.reset(); c.shelf.reset(); }
    }

    void setActive (bool on) { active.set (on ? 1.0f : 0.0f); }

    void setParams (const Params& p)
    {
        params = p;
        gain.set (dbToGain (p.boostDb));
        const float corner = voice == Voice::clean ? p.lowCutHz
                           : voice == Voice::solo  ? 100.0f
                           : p.range == 0 ? 1800.0f : p.range == 1 ? 800.0f : 150.0f;
        for (auto& c : ch)
        {
            c.hp.setCutoff (corner, sr);
            c.mid.peak (sr, p.focusHz, 0.8, voice == Voice::solo ? p.midDb : 0.0f);
            c.shelf.shelf (sr, voice == Voice::solo ? 3000.0 : 1500.0,
                           voice == Voice::treble ? 0.0f : clampf (p.tone, -1.0f, 1.0f) * 9.0f, true);
        }
    }

    void process (float* left, float* right, int n)
    {
        float* io[2] = { left, right };
        for (int i = 0; i < n; ++i)
        {
            const float g = gain.next(), a = active.next();
            for (int k = 0; k < 2; ++k)
            {
                auto& c = ch[(size_t) k];
                const float x = io[k][i];
                float y = c.hp.hp (x);
                y = c.shelf.process (c.mid.process (y)) * g;
                io[k][i] = x + a * (y - x);
            }
        }
    }

private:
    struct Channel
    {
        OnePole hp;
        Biquad mid, shelf;
    };

    const Voice voice;
    Params params;
    double sr = 48000.0;
    std::array<Channel, 2> ch;
    Smoothed gain, active;
};
} // namespace fx
