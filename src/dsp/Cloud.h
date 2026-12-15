// A wide ambient reverb: diffusers into an 8-line feedback delay network whose
// delay times drift, an octave-up "shimmer" inside the loop, and freeze.
#pragma once
#include "Motion.h"

namespace fx
{
class Cloud
{
public:
    static constexpr int kLines = 8;

    struct Params
    {
        float decaySeconds = 5.0f;
        float preDelayMs = 40.0f;
        float toneHz = 5500.0f;     // how fast highs die away
        float lowCutHz = 150.0f;
        float mod = 0.5f;           // drift of the delay times
        float shimmer = 0.25f;
        float mix = 0.3f;
        bool freeze = false;
    };

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (auto& p : pre) p.prepare ((size_t) (sr * 0.3));
        static constexpr float diffuserMs[2][4] = { { 6.1f, 9.7f, 13.9f, 22.3f }, { 5.7f, 10.3f, 14.9f, 20.9f } };
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 4; ++i)
            {
                diffusers[c][i].length = (size_t) (diffuserMs[c][i] * 0.001f * (float) sr);
                diffusers[c][i].line.prepare (diffusers[c][i].length + 8);
            }
        static constexpr float lineMs[kLines] = { 43.7f, 49.3f, 57.1f, 61.9f, 71.3f, 79.9f, 89.7f, 101.3f };
        for (int i = 0; i < kLines; ++i)
        {
            length[(size_t) i] = std::floor (lineMs[i] * 0.001f * (float) sr);
            live[(size_t) i].prepare ((size_t) (sr * 0.12));
            frozen[(size_t) i].prepare ((size_t) (sr * 0.12));
        }
        for (auto& s : shifters) s.prepare (sr, 0.09f);
        for (auto* s : { &mix, &active, &freezeGain, &shimmer, &mod }) s->prepare (sr, 0.03f);
        preDelay.prepare (sr, 0.1f);
        setParams (params);
        mix.snap(); preDelay.snap(); shimmer.snap(); mod.snap();
        reset();
    }

    void reset()
    {
        for (auto& p : pre) p.reset();
        for (auto& c : diffusers) for (auto& d : c) d.line.reset();
        for (auto& l : live) l.reset();
        for (auto& l : frozen) l.reset();
        for (auto& d : damp) d.reset();
        for (auto& d : rumble) d.reset();
        for (int i = 0; i < 4; ++i) shifters[i].reset (0.21f * (float) i);
        for (auto& f : lowCut) f.reset();
        for (auto& l : lfo) l.reset();
        wasFrozen = false;
    }

    void setActive (bool on) { active.set (on ? 1.0f : 0.0f); }

    void setParams (const Params& p)
    {
        params = p;
        for (int i = 0; i < kLines; ++i)
        {
            // -60 dB after decaySeconds
            gain[(size_t) i] = std::pow (10.0f, -3.0f * length[(size_t) i]
                                                / (clampf (p.decaySeconds, 0.3f, 60.0f) * (float) sr));
            damp[(size_t) i].setCutoff (p.toneHz, sr);
            rumble[(size_t) i].setCutoff (25.0f, sr);
        }
        for (auto& f : lowCut) f.highpass (sr, p.lowCutHz, 0.707);
        preDelay.set (clampf (p.preDelayMs, 0.0f, 250.0f) * 0.001f * (float) sr);
        mix.set (p.mix);
        mod.set (p.mod);
        shimmer.set (p.shimmer);
        freezeGain.set (p.freeze ? 0.8f : 0.0f);
    }

    void process (float* left, float* right, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            const float a = active.next(), m = mix.next(), fz = freezeGain.next();
            const float sh = shimmer.next() * 0.65f, md = mod.next() * 0.0016f * (float) sr;

            if (params.freeze && ! wasFrozen)
                for (int k = 0; k < kLines; ++k) frozen[(size_t) k] = live[(size_t) k];     // same sizes: no allocation
            wasFrozen = params.freeze;

            const float d = preDelay.next();
            float x[2] = { left[i] * a, right[i] * a };
            for (int c = 0; c < 2; ++c)
            {
                pre[c].push (x[c]);
                x[c] = pre[c].read (d + 2.0f);
                for (auto& ap : diffusers[c]) x[c] = ap.process (x[c], 0.66f);
            }

            std::array<float, kLines> v {};
            for (int k = 0; k < kLines; ++k)
            {
                const float phase = lfo[(size_t) k].advance (0.11 + 0.067 * k, sr);
                const float y = live[(size_t) k].read (length[(size_t) k] + md * sinTurns (phase));
                v[(size_t) k] = rumble[(size_t) k].hp (damp[(size_t) k].lp (y)) * gain[(size_t) k];
            }
            // half the lines swap part of their signal for an octave up; this never adds level
            for (int k = 0; k < 4; ++k)
            {
                const float up = shifters[k].process (v[(size_t) (k + 2)], 2.0f);
                v[(size_t) (k + 2)] += sh * (up - v[(size_t) (k + 2)]);
            }

            const float wetL = lowCut[0].process ((v[0] + v[2] + v[4] + v[6]) * 0.5f);
            const float wetR = lowCut[1].process ((v[1] + v[3] + v[5] + v[7]) * 0.5f);
            hadamard (v);
            for (int k = 0; k < kLines; ++k) live[(size_t) k].push (flush (v[(size_t) k] + x[k & 1] * 0.4f));

            // held tail: whole-sample delays and no damping, so nothing is lost
            std::array<float, kLines> f {};
            for (int k = 0; k < kLines; ++k) f[(size_t) k] = frozen[(size_t) k].readInt ((size_t) length[(size_t) k]);
            const float heldL = (f[0] + f[2] + f[4] + f[6]) * 0.5f;
            const float heldR = (f[1] + f[3] + f[5] + f[7]) * 0.5f;
            hadamard (f);
            for (int k = 0; k < kLines; ++k) frozen[(size_t) k].push (f[(size_t) k]);

            // dry stays at full for the first half of the knob
            const float wetGain = 1.3f * m * std::sqrt (std::max (0.0f, m));
            const float dryGain = m <= 0.5f ? 1.0f : std::max (0.0f, std::cos ((m - 0.5f) * kPi));
            left[i]  = left[i]  * (1.0f - a * (1.0f - dryGain)) + wetGain * wetL + fz * heldL;
            right[i] = right[i] * (1.0f - a * (1.0f - dryGain)) + wetGain * wetR + fz * heldR;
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

    Params params;
    double sr = 48000.0;
    DelayLine pre[2];
    Allpass diffusers[2][4];
    std::array<DelayLine, kLines> live, frozen;
    std::array<OnePole, kLines> damp, rumble;
    std::array<float, kLines> length {}, gain {};
    std::array<Lfo, kLines> lfo;
    Shifter shifters[4];
    Biquad lowCut[2];
    Smoothed mix, active, freezeGain, preDelay, shimmer, mod;
    bool wasFrozen = false;
};
} // namespace fx
