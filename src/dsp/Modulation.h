// Chorus, flanger, phaser, vibe, tremolo and doubler.
#pragma once
#include "Motion.h"

namespace fx
{
class Modulation
{
public:
    enum class Voice { chorus, flanger, phaser, vibe, tremolo, doubler };

    struct Params
    {
        float rateHz = 1.0f;
        float depth = 0.5f;
        float manual = 0.5f;        // flanger and phaser: where the sweep sits
        float feedback = 0.0f;      // flanger: -1 to 1, negative also flips the wet; phaser: resonance
        float mix = 0.5f;
        float shape = 0.2f;         // tremolo: 0 smooth, 1 choppy
        float spread = 0.0f;        // tremolo: left/right offset
        float spreadMs = 14.0f;     // doubler
        float drift = 0.5f;         // doubler
        int mode = 0;               // chorus: single, trio, stereo
    };

    explicit Modulation (Voice v) : voice (v) {}

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (auto& l : line) l.prepare ((size_t) (sr * 0.08));
        for (auto* s : { &depth, &manual, &feedback, &polarity, &mix, &active, &shape, &spread }) s->prepare (sr);
        rate.prepare (sr, 0.05f);
        spreadTime.prepare (sr, 0.2f);
        setParams (params);
        for (auto* s : { &depth, &manual, &feedback, &polarity, &mix, &shape, &spread, &rate, &spreadTime }) s->snap();
        reset();
    }

    void reset()
    {
        for (auto& l : line) l.reset();
        for (auto& side : stage) side.fill (0.0f);
        for (auto& f : wetLow) f.reset();
        for (auto& f : wetHigh) f.reset();
        lfo.reset();
        last[0] = last[1] = lamp = drift = driftTarget = 0.0f;
        gainState[0] = gainState[1] = 1.0f;
        untilDrift = 0;
        seed = 0x2468aceu;
    }

    void setActive (bool on) { active.set (on ? 1.0f : 0.0f); }

    void setParams (const Params& p)
    {
        params = p;
        rate.set (clampf (p.rateHz, 0.02f, 20.0f));
        depth.set (p.depth);
        manual.set (p.manual);
        feedback.set (p.feedback);
        polarity.set (p.feedback < 0.0f ? -1.0f : 1.0f);
        mix.set (p.mix);
        shape.set (p.shape);
        spread.set (p.spread);
        spreadTime.set (clampf (p.spreadMs, 2.0f, 50.0f));
        for (auto& f : wetLow) f.highpass (sr, 80.0, 0.707);
        for (auto& f : wetHigh) f.lowpass (sr, 9000.0, 0.707);
    }

    void process (float* left, float* right, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            const float a = active.next(), r = rate.next(), d = depth.next(), man = manual.next();
            const float fb = feedback.next(), pol = polarity.next(), m = mix.next();
            const float sh = shape.next(), sp = spread.next(), sms = spreadTime.next();
            const float phase = lfo.advance (r, sr);
            const float in[2] = { left[i], right[i] };
            float out[2] = { in[0], in[1] };

            switch (voice)
            {
                case Voice::chorus:     chorus (in, out, phase, r, d, m); break;
                case Voice::flanger:    flanger (in, out, phase, r, d, man, fb, pol, m); break;
                case Voice::phaser:     phaser (in, out, phase, d, man, fb, m); break;
                case Voice::vibe:       vibe (in, out, phase, d, m); break;
                case Voice::tremolo:    tremolo (in, out, phase, d, sh, sp); break;
                case Voice::doubler:    doubler (in, out, sms, m); break;
            }

            left[i]  = in[0] + a * (out[0] - in[0]);
            right[i] = in[1] + a * (out[1] - in[1]);
        }
    }

private:
    float samples (float ms) const  { return ms * 0.001f * (float) sr; }

    void chorus (const float in[2], float out[2], float phase, float r, float d, float m)
    {
        line[0].push (0.5f * (in[0] + in[1]));
        // narrower as it speeds up, so the pitch wobble sounds about the same at any rate
        const float sweep = d * 2.6f * std::min (1.0f, 1.3f / (r + 0.3f));
        float wet[2];
        if (params.mode == 1)
        {
            float v[3];
            static constexpr float base[3] = { 8.0f, 13.0f, 19.0f };
            for (int k = 0; k < 3; ++k)
                v[k] = line[0].read (samples (base[k] + 1.3f * sweep * sinTurns (phase + (float) k / 3.0f)));
            wet[0] = (v[0] + 0.7f * v[1]) * 0.65f;
            wet[1] = (v[2] + 0.7f * v[1]) * 0.65f;
        }
        else if (params.mode == 2)
        {
            const float t = sweep * triTurns (phase);
            wet[0] = line[0].read (samples (6.2f + t));
            wet[1] = line[0].read (samples (6.2f - t));
        }
        else
            wet[0] = wet[1] = line[0].read (samples (4.5f + 0.8f * sweep * sinTurns (phase)));

        for (int k = 0; k < 2; ++k)
            out[k] = in[k] * (1.0f - 0.3f * m) + m * wetHigh[k].process (wetLow[k].process (wet[k]));
    }

    void flanger (const float in[2], float out[2], float phase, float r, float d, float man, float fb, float pol, float m)
    {
        const float centre = 6.0f * std::pow (0.15f, man);
        const float octaves = 1.6f * d * clampf (1.5f / (r + 1.0f), 0.35f, 1.0f);
        const float ms = clampf (centre * std::pow (2.0f, octaves * sinTurns (phase)), 0.35f, 14.0f);
        const float back = 0.85f * std::abs (fb) * pol;
        for (int k = 0; k < 2; ++k)
        {
            const float y = line[k].read (samples (ms));
            line[k].push (flush (in[k] + back * y));
            out[k] = (in[k] + pol * m * y) * (1.0f - 0.3f * m);
        }
    }

    // first-order all-pass with its 90 degree point at 'hz'
    float allpass (float x, float& z, float hz) const
    {
        const float t = std::tan (kPi * clampf (hz, 20.0f, 0.45f * (float) sr) / (float) sr);
        const float c = (t - 1.0f) / (t + 1.0f);
        const float y = c * x + z;
        z = flush (x - c * y);
        return y;
    }

    void phaser (const float in[2], float out[2], float phase, float d, float man, float fb, float m)
    {
        // four equal stages give two notches that travel together
        const float hz = 280.0f * std::pow (7.1f, man) * std::pow (2.0f, 1.45f * d * sinTurns (phase));
        const float res = 0.8f * clampf (fb, 0.0f, 1.0f);
        for (int k = 0; k < 2; ++k)
        {
            float y = in[k] + res * last[k];
            for (int s = 0; s < 4; ++s) y = allpass (y, stage[k][(size_t) s], hz);
            last[k] = y;
            out[k] = (in[k] + 0.5f * m * (y * (1.0f - 0.5f * res) - in[k])) * (1.0f + 0.35f * m);      // make up for the notches
        }
    }

    void vibe (const float in[2], float out[2], float phase, float d, float m)
    {
        // the lamp heats quickly and cools slowly, which makes the sweep lopsided
        const float s = 0.5f + 0.5f * sinTurns (phase);
        const float target = s * s;
        lamp += timeCoeff (target > lamp ? 0.012f : 0.055f, sr) * (target - lamp);
        const float sweep = std::pow (2.0f, 2.6f * d * (lamp - 0.35f));
        static constexpr float base[4] = { 300.0f, 700.0f, 1600.0f, 3800.0f };     // unequal stages
        for (int k = 0; k < 2; ++k)
        {
            float y = in[k];
            for (int i = 0; i < 4; ++i) y = allpass (y, stage[k][(size_t) i], base[i] * sweep);
            out[k] = (in[k] + m * (y - in[k])) * (1.0f + 1.2f * m * (1.0f - m));      // half = chorus, full = vibrato
        }
    }

    void tremolo (const float in[2], float out[2], float phase, float d, float sh, float sp)
    {
        const float k = 0.05f + 7.0f * sh;
        const float smoothing = timeCoeff (0.0015f, sr);
        for (int c = 0; c < 2; ++c)
        {
            const float wave = std::tanh (k * sinTurns (phase + (c == 1 ? 0.5f * sp : 0.0f))) / std::tanh (k);
            const float g = 1.0f - d * (0.5f - 0.5f * wave);
            gainState[c] += smoothing * (g - gainState[c]);
            out[c] = in[c] * gainState[c] * (1.0f + 0.25f * d);
        }
    }

    // Left is left alone; right is a second "take" that arrives late and drifts.
    void doubler (const float in[2], float out[2], float spreadMs, float m)
    {
        line[1].push (in[1]);
        if (--untilDrift <= 0)
        {
            untilDrift = (int) (0.24 * sr);
            seed = seed * 1664525u + 1013904223u;
            driftTarget = (float) (seed >> 8) / 16777216.0f;       // 0 to 1
        }
        drift += timeCoeff (0.3f, sr) * (driftTarget - drift);
        const float late = line[1].read (samples (spreadMs + 6.0f * params.drift * drift));
        out[1] = in[1] + m * (late - in[1]);
    }

    const Voice voice;
    Params params;
    double sr = 48000.0;
    DelayLine line[2];
    std::array<float, 4> stage[2] {};
    Biquad wetLow[2], wetHigh[2];
    Lfo lfo;
    float last[2] {}, gainState[2] { 1.0f, 1.0f }, lamp = 0.0f, drift = 0.0f, driftTarget = 0.0f;
    int untilDrift = 0;
    uint32_t seed = 0x2468aceu;
    Smoothed depth, manual, feedback, polarity, mix, active, shape, spread, rate, spreadTime;
};
} // namespace fx
