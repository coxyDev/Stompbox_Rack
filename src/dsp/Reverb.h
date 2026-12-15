// Algorithmic reverb (diffusers into an 8-line feedback delay network) with a
// freeze that captures the tail into a second, lossless network.
#pragma once
#include "Common.h"

namespace fx
{
class Reverb
{
public:
    static constexpr int kLines = 8;

    struct Params
    {
        int mode = 0;                   // 0 room, 1 hall, 2 plate
        float preDelayMs = 20.0f;
        float decaySeconds = 2.2f;
        float toneHz = 6000.0f;         // damping
        float lowCutHz = 120.0f;
        bool freeze = false;
        float freezeLevel = 0.7f;
        float mix = 0.3f;
    };

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (auto& p : pre) p.prepare ((size_t) (sr * 0.3));
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 4; ++i)
            {
                static constexpr float ms[2][4] = { { 4.3f, 7.1f, 11.7f, 17.9f }, { 4.9f, 6.7f, 12.3f, 16.7f } };
                diffusers[c][i].length = (size_t) (ms[c][i] * 0.001f * (float) sr);
                diffusers[c][i].line.prepare (diffusers[c][i].length + 8);
            }
        const auto maxLine = (size_t) (sr * 0.12);
        for (auto* t : { &live, &frozen })
            for (auto& l : t->line) l.prepare (maxLine);
        for (auto* s : { &mix, &active, &freezeGain }) s->prepare (sr, 0.03f);
        preDelay.prepare (sr, 0.1f);
        setParams (params);
        mix.snap(); preDelay.snap();
        reset();
    }

    void reset()
    {
        for (auto& p : pre) p.reset();
        for (auto& c : diffusers) for (auto& d : c) d.line.reset();
        for (auto* t : { &live, &frozen })
        {
            for (auto& l : t->line) l.reset();
            for (auto& d : t->damp) d.reset();
        }
        for (auto& h : lowCut) h.reset();
        wasFrozen = false;
        modPhase = 0.0;
    }

    void setActive (bool on) { active.set (on ? 1.0f : 0.0f); }

    void setParams (const Params& p)
    {
        params = p;
        static constexpr float lengths[3][kLines] = {
            { 11.3f, 13.9f, 17.3f, 19.7f, 23.3f, 27.1f, 29.9f, 33.1f },     // room
            { 33.7f, 41.3f, 47.9f, 55.1f, 63.7f, 71.3f, 83.9f, 97.1f },     // hall
            { 17.9f, 22.1f, 25.7f, 31.3f, 36.1f, 41.9f, 46.3f, 51.7f } };   // plate
        const int m = std::max (0, std::min (2, p.mode));
        for (int i = 0; i < kLines; ++i)
        {
            live.length[(size_t) i] = std::floor (lengths[m][i] * 0.001f * (float) sr);
            // -60 dB after decaySeconds
            live.gain[(size_t) i] = std::pow (10.0f, -3.0f * live.length[(size_t) i]
                                                     / (std::max (0.1f, p.decaySeconds) * (float) sr));
            live.damp[(size_t) i].setCutoff (p.toneHz, sr);
        }
        diffusion = m == 2 ? 0.72f : 0.6f;
        preDelay.set (clampf (p.preDelayMs, 0.0f, 250.0f) * 0.001f * (float) sr);
        for (auto& h : lowCut) h.highpass (sr, p.lowCutHz, 0.707);
        mix.set (p.mix);
        freezeGain.set (p.freeze ? p.freezeLevel : 0.0f);
    }

    // Fills wet with the live reverb and frozen with the held one, both unscaled.
    void renderWet (float inL, float inR, float wet[2], float held[2])
    {
        if (params.freeze && ! wasFrozen)
        {
            // same sizes, so this copies without allocating
            for (int i = 0; i < kLines; ++i) frozen.line[(size_t) i] = live.line[(size_t) i];
            frozen.length = live.length;
            frozen.gain.fill (1.0f);
        }
        wasFrozen = params.freeze;

        const float d = preDelay.next();
        float x[2] = { inL, inR };
        for (int c = 0; c < 2; ++c)
        {
            pre[c].push (x[c]);
            x[c] = pre[c].read (d + 2.0f);
            for (auto& ap : diffusers[c]) x[c] = ap.process (x[c], diffusion);
        }

        modPhase += 0.37 / sr;  if (modPhase >= 1.0) modPhase -= 1.0;
        const float mod = std::sin (2.0f * kPi * (float) modPhase) * 0.00012f * (float) sr;

        std::array<float, kLines> v {};
        for (int i = 0; i < kLines; ++i)
        {
            const float wobble = i < 2 ? (i == 0 ? mod : -mod) : 0.0f;
            v[(size_t) i] = live.damp[(size_t) i].lp (live.line[(size_t) i].read (live.length[(size_t) i] + wobble))
                          * live.gain[(size_t) i];
        }
        wet[0] = lowCut[0].process ((v[0] + v[2] + v[4] + v[6]) * 0.6f);
        wet[1] = lowCut[1].process ((v[1] + v[3] + v[5] + v[7]) * 0.6f);
        hadamard (v);
        for (int i = 0; i < kLines; ++i)
            live.line[(size_t) i].push (v[(size_t) i] + x[i & 1] * 0.5f);

        // held tail: integer delays and no damping, so nothing is lost
        std::array<float, kLines> f {};
        for (int i = 0; i < kLines; ++i)
            f[(size_t) i] = frozen.line[(size_t) i].readInt ((size_t) std::max (1.0f, frozen.length[(size_t) i]));
        held[0] = (f[0] + f[2] + f[4] + f[6]) * 0.6f;
        held[1] = (f[1] + f[3] + f[5] + f[7]) * 0.6f;
        hadamard (f);
        for (int i = 0; i < kLines; ++i) frozen.line[(size_t) i].push (f[(size_t) i]);
    }

    // liveL/liveR let the host replace the algorithmic tail with a convolution.
    void process (float* left, float* right, int n, const float* liveL = nullptr, const float* liveR = nullptr)
    {
        for (int i = 0; i < n; ++i)
        {
            const float a = active.next(), m = mix.next(), fz = freezeGain.next();
            float wet[2], held[2];
            renderWet (left[i] * a, right[i] * a, wet, held);
            if (liveL != nullptr) { wet[0] = liveL[i]; wet[1] = liveR[i]; }
            left[i]  = left[i]  * (1.0f - 0.5f * m * a) + m * wet[0] + fz * held[0];
            right[i] = right[i] * (1.0f - 0.5f * m * a) + m * wet[1] + fz * held[1];
        }
    }

private:
    struct Allpass
    {
        DelayLine line;
        size_t length = 1;
        float process (float x, float g)
        {
            const float d = line.readInt (length);
            const float v = x + g * d;
            line.push (flush (v));
            return d - g * v;
        }
    };

    struct Tank
    {
        std::array<DelayLine, kLines> line;
        std::array<OnePole, kLines> damp;
        std::array<float, kLines> length {}, gain {};
    };

    Params params;
    double sr = 48000.0, modPhase = 0;
    DelayLine pre[2];
    Allpass diffusers[2][4];
    Tank live, frozen;
    Biquad lowCut[2];
    Smoothed mix, active, freezeGain, preDelay;
    float diffusion = 0.6f;
    bool wasFrozen = false;
};
} // namespace fx
