// FET-style feedback compressor: fixed threshold, the input knob drives into it.
#pragma once
#include "Common.h"

namespace fx
{
class Compressor
{
public:
    struct Params
    {
        float inputDb = 12.0f, outputDb = 0.0f;
        float attack = 4.0f, release = 4.0f;    // 1 (slow) to 7 (fast), like the classic hardware
        int ratio = 0;                          // 0=4:1 1=8:1 2=12:1 3=20:1 4=all buttons
        float mix = 1.0f;
    };

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (auto* s : { &inGain, &outGain, &mix, &active }) s->prepare (sr);
        slowAttack = timeCoeff (0.25f, sr);
        slowRelease = timeCoeff (1.2f, sr);
        for (auto& f : dc) f.setCutoff (10.0f, sr);
        setParams (params);
        inGain.snap(); outGain.snap(); mix.snap();
        reset();
    }

    void reset() { env = slow = 0.0f; reductionDb = 0.0f; dc[0].reset(); dc[1].reset(); }

    void setActive (bool on)    { active.set (on ? 1.0f : 0.0f); }
    float gainReductionDb() const { return reductionDb; }

    void setParams (const Params& p)
    {
        params = p;
        inGain.set (dbToGain (p.inputDb));
        outGain.set (dbToGain (p.outputDb));
        mix.set (p.mix);
        // 800 us to 20 us attack, 1.1 s to 50 ms release
        attackCoeff  = timeCoeff (800.0e-6f * std::pow (20.0f / 800.0f, (p.attack - 1.0f) / 6.0f), sr);
        releaseCoeff = timeCoeff (1.1f * std::pow (0.05f / 1.1f, (p.release - 1.0f) / 6.0f), sr);
        static constexpr float ratios[] = { 4.0f, 8.0f, 12.0f, 20.0f, 30.0f };
        const int r = std::max (0, std::min (4, p.ratio));
        loop = ratios[r] - 1.0f;
        thresholdDb = r == 4 ? -23.0f : -18.0f;
        colour = r == 4 ? 0.18f : 0.04f;
    }

    void process (float* left, float* right, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            const float dryL = left[i], dryR = right[i];
            const float g = inGain.next();
            const float xl = dryL * g, xr = dryR * g;

            // overshoot of the uncompressed level, with a 6 dB soft knee
            const float d = gainToDb (std::max (std::abs (xl), std::abs (xr))) - thresholdDb;
            const float s = d <= -3.0f ? 0.0f : d >= 3.0f ? d : (d + 3.0f) * (d + 3.0f) / 12.0f;

            // The detector listens to the output, which depends on the detector.
            // In the dB domain that loop is linear, so solve it exactly each sample.
            const bool rising = s - loop * env > env;
            const float c = rising ? attackCoeff : releaseCoeff;
            const bool above = s - loop * env > 0.0f;
            env = above ? (env * (1.0f - c) + c * s) / (1.0f + c * loop) : env * (1.0f - c);
            env = flush (env);

            // second, slower store: long loud passages take longer to recover
            slow = flush (slow + (env > slow ? slowAttack : slowRelease) * (env - slow));
            reductionDb = loop * std::max (env, 0.6f * slow);
            const float reduce = dbToGain (-reductionDb);

            const float amount = colour * std::min (1.0f, 0.25f + reductionDb / 20.0f);
            const float out = outGain.next(), m = mix.next(), a = active.next();
            // the even harmonics add a DC offset, so filter it off
            const float yl = dc[0].hp (shape (xl * reduce, amount)) * out;
            const float yr = dc[1].hp (shape (xr * reduce, amount)) * out;
            left[i]  = dryL + a * m * (yl - dryL);
            right[i] = dryR + a * m * (yr - dryR);
        }
    }

private:
    // gentle even and odd harmonics, growing with the amount of compression
    static float shape (float x, float amount)
    {
        const float c = clampf (x, -1.5f, 1.5f);
        return x + amount * (0.5f * c * c - 0.35f * c * c * c) * 0.5f;
    }

    Params params;
    double sr = 48000.0;
    OnePole dc[2];
    Smoothed inGain, outGain, mix, active;
    float attackCoeff = 0, releaseCoeff = 0, slowAttack = 0, slowRelease = 0;
    float loop = 3.0f, thresholdDb = -18.0f, colour = 0.04f;
    float env = 0, slow = 0, reductionDb = 0;
};
} // namespace fx
