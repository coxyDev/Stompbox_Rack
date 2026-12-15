// Three-stage fuzz: asymmetric clipper, silicon diode pair, muff-style tone
// blend with adjustable mids, then a final soft limiter. 4x oversampled.
#pragma once
#include "Common.h"

namespace fx
{
class Fuzz
{
public:
    static constexpr int kLatency = Oversampler4x::kLatency;

    struct Params
    {
        float fuzz = 0.6f;      // drive into the first stage
        float tone = 0.5f;      // 0 dark, 1 bright
        float scoop = 0.6f;     // 0 mid push, 1 deep scoop
        float crunch = 0.5f;    // drive into the diode pair
        float levelDb = -6.0f;
        float mix = 1.0f;
        bool tight = false;     // less low end, more gain, noise gate
    };

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (auto* s : { &drive, &tone, &second, &level, &mix, &active }) s->prepare (sr);
        for (auto& c : ch)
        {
            c.dry.prepare (kLatency + 8);
            const double os = sr * 4.0;
            c.dc.setCutoff (30.0f, os);
            c.lp1.setCutoff (4200.0f, os);
            c.lp2.setCutoff (3200.0f, os);
            c.toneLp.setCutoff (750.0f, os);
            c.toneHp.setCutoff (1700.0f, os);
            c.outDc.setCutoff (20.0f, os);
        }
        gateAttack = timeCoeff (0.0005f, sr);
        gateRelease = timeCoeff (0.03f, sr);
        setParams (params);
        drive.snap(); tone.snap(); second.snap(); level.snap(); mix.snap();
        reset();
    }

    void reset()
    {
        for (auto& c : ch)
        {
            c.os.reset(); c.dry.reset();
            c.in.reset(); c.dc.reset(); c.lp1.reset(); c.lp2.reset();
            c.toneLp.reset(); c.toneHp.reset(); c.mid.reset(); c.outDc.reset();
        }
        envelope = gate = 0.0f;
    }

    void setActive (bool on) { active.set (on ? 1.0f : 0.0f); }

    void setParams (const Params& p)
    {
        params = p;
        drive.set (dbToGain (8.0f + 34.0f * p.fuzz + (p.tight ? 4.0f : 0.0f)));
        second.set (1.0f + 11.0f * p.crunch);
        tone.set (p.tone);
        level.set (dbToGain (p.levelDb));
        mix.set (p.mix);
        for (auto& c : ch)
        {
            c.in.setCutoff (p.tight ? 180.0f : 55.0f, sr * 4.0);
            c.mid.peak (sr * 4.0, 800.0, 0.7, 6.0 - 17.0 * p.scoop);
        }
    }

    void process (float* left, float* right, int n)
    {
        float* io[2] = { left, right };
        for (int i = 0; i < n; ++i)
        {
            const float g1 = drive.next(), g2 = second.next(), t = tone.next();
            const float out = level.next(), m = mix.next(), a = active.next();

            // noise gate, used in tight mode
            const float peak = std::max (std::abs (left[i]), std::abs (right[i]));
            envelope = flush (std::max (peak, envelope - gateRelease * envelope));
            const float open = (! params.tight || envelope > 0.004f) ? 1.0f : 0.0f;
            gate += (open > gate ? gateAttack : gateRelease) * (open - gate);

            for (int k = 0; k < 2; ++k)
            {
                auto& c = ch[(size_t) k];
                const float x = io[k][i];
                c.dry.push (x);
                const float dry = c.dry.readInt (kLatency + 1);

                float up[4];
                c.os.upsample (x * gate, up);
                for (float& s : up)
                {
                    float y = c.in.hp (s);
                    y = softClip (y * g1, 0.95f, 0.70f);
                    y = c.lp1.lp (c.dc.hp (y));
                    y = diodePair (y * g2) / 0.65f;
                    y = c.lp2.lp (y);
                    const float low = c.toneLp.lp (y), high = c.toneHp.hp (y);
                    y = (1.0f - t) * low + t * high * 1.4f;
                    y = c.mid.process (y);
                    y = std::tanh (1.8f * y);
                    s = c.outDc.hp (y);
                }
                const float wet = c.os.downsample (up) * out;
                io[k][i] = dry + a * m * (wet - dry);
            }
        }
    }

    // x / (1 + |x/limit|^2.5)^(1/2.5), with a different limit each side
    static float softClip (float x, float positive, float negative)
    {
        const float limit = x >= 0.0f ? positive : negative;
        const float u = std::abs (x) / limit;
        return x / std::pow (1.0f + u * u * std::sqrt (u), 0.4f);
    }

    // Two antiparallel silicon diodes after a resistor (1N914-type values),
    // solved with Newton's method.
    static float diodePair (float vin)
    {
        constexpr float Is = 2.52e-9f, nVt = 1.752f * 0.02585f, R = 4700.0f;
        float v = nVt * std::asinh (vin / (2.0f * Is * R));
        for (int i = 0; i < 12; ++i)
        {
            const float e = std::exp (v / nVt), inv = 1.0f / e;
            const float f = (vin - v) / R - Is * (e - inv);
            const float df = -1.0f / R - (Is / nVt) * (e + inv);
            const float step = f / df;
            v -= step;
            if (std::abs (step) < 1.0e-6f) break;
        }
        return v;
    }

private:
    struct Channel
    {
        Oversampler4x os;
        DelayLine dry;
        OnePole in, dc, lp1, lp2, toneLp, toneHp, outDc;
        Biquad mid;
    };

    Params params;
    double sr = 48000.0;
    std::array<Channel, 2> ch;
    Smoothed drive, tone, second, level, mix, active;
    float envelope = 0, gate = 0, gateAttack = 0, gateRelease = 0;
};
} // namespace fx
