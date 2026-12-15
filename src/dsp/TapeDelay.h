// Tape-style echo: saturating record stage, moving read head (wow and flutter),
// filtered playback, ping-pong width, pitched or reversed repeats.
#pragma once
#include "Common.h"

namespace fx
{
class TapeDelay
{
public:
    static constexpr float kMaxSeconds = 2.0f;

    struct Params
    {
        float timeMs = 380.0f;
        float feedback = 0.4f;          // 1.0 holds the repeats
        float drive = 0.2f;
        float tone = 0.0f;              // -1 dark to +1 bright
        float flutter = 0.2f;
        float width = 0.0f;             // 0 mono, 1 ping-pong
        float lowCutHz = 90.0f, highCutHz = 5500.0f;
        int pitch = 0;                  // semitones added on each repeat
        bool reverse = false;
        float mix = 0.35f;
    };

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        const auto maxLen = (size_t) (sr * (2.0 * kMaxSeconds + 0.1));
        for (auto& c : ch)
        {
            c.tape.prepare (maxLen);
            c.shifter.prepare ((size_t) (sr * 0.1));
        }
        for (auto* s : { &feedback, &drive, &width, &mix, &active, &flutter }) s->prepare (sr);
        time.prepare (sr, 0.12f);       // slow, so changing the time bends pitch like tape
        setParams (params);
        time.snap(); feedback.snap(); drive.snap(); width.snap(); mix.snap(); flutter.snap();
        reset();
    }

    void reset()
    {
        for (auto& c : ch)
        {
            c.tape.reset(); c.shifter.reset();
            c.lowCut.reset(); c.highCut.reset(); c.tilt.reset();
        }
        wowPhase = flutterPhase = scrapePhase = 0.0;
        reversePos = shiftPhase = noise = 0.0f;
        seed = 0x1234567u;
    }

    void setActive (bool on) { active.set (on ? 1.0f : 0.0f); }

    void setParams (const Params& p)
    {
        params = p;
        time.set (clampf (p.timeMs * 0.001f, 0.02f, kMaxSeconds) * (float) sr);
        feedback.set (p.feedback);
        drive.set (p.drive);
        width.set (p.width);
        flutter.set (p.flutter);
        mix.set (p.mix);
        for (auto& c : ch)
        {
            c.lowCut.highpass (sr, p.lowCutHz, 0.6);
            c.highCut.lowpass (sr, p.highCutHz, 0.6);
            c.tilt.setCutoff (900.0f, sr);
        }
    }

    // Small signals pass at unity gain; loud ones compress like tape.
    // Uses the Langevin curve coth(x) - 1/x, the textbook magnetisation shape.
    static float saturate (float x, float amount)
    {
        const float g = 0.4f + 3.6f * amount;
        const float u = g * x;
        const float L = std::abs (u) < 0.05f ? u / 3.0f - u * u * u / 45.0f
                                              : 1.0f / std::tanh (u) - 1.0f / u;
        return 3.0f * L / g;
    }

    void process (float* left, float* right, int n)
    {
        const float ratio = std::pow (2.0f, (float) params.pitch / 12.0f);
        const float window = 0.05f * (float) sr;

        for (int i = 0; i < n; ++i)
        {
            const float T = time.next(), fb = feedback.next(), dr = drive.next();
            const float w = width.next(), fl = flutter.next(), m = mix.next(), a = active.next();

            // head movement in samples
            wowPhase     = wrap (wowPhase + 0.55 / sr);
            flutterPhase = wrap (flutterPhase + 7.3 / sr);
            scrapePhase  = wrap (scrapePhase + 2.1 / sr);
            seed = seed * 1664525u + 1013904223u;
            noise += 0.0008f * (((float) (seed >> 8) / 8388608.0f - 1.0f) - noise);
            const float wobble = fl * (float) sr * 0.001f
                               * (2.6f * sinTurns (wowPhase) + 0.22f * sinTurns (flutterPhase)
                                  + 0.5f * sinTurns (scrapePhase) + 6.0f * noise);

            float wet[2];
            for (int k = 0; k < 2; ++k)
            {
                auto& c = ch[(size_t) k];
                float y;
                if (params.reverse)
                {
                    // two overlapping grains that read backwards
                    y = 0.0f;
                    for (int grain = 0; grain < 2; ++grain)
                    {
                        float p = reversePos + 0.5f * (float) grain;
                        p -= std::floor (p);
                        const float s = std::sin (kPi * p);
                        y += s * s * c.tape.read (2.0f * p * T + 4.0f + wobble);
                    }
                }
                else
                {
                    // +1 because the newest sample is pushed after this read
                    y = c.tape.read (T + wobble);
                }

                y = c.highCut.process (c.lowCut.process (y));
                const float low = c.tilt.lp (y);
                const float t = clampf (params.tone, -1.0f, 1.0f);
                y = low * (1.0f - std::max (0.0f, t) * 0.5f) + (y - low) * (1.0f + std::min (0.0f, t) * 0.7f);

                c.shifter.push (y);
                if (params.pitch != 0)
                {
                    float shifted = 0.0f;
                    for (int head = 0; head < 2; ++head)
                    {
                        float p = shiftPhase + 0.5f * (float) head;
                        p -= std::floor (p);
                        const float s = std::sin (kPi * p);
                        shifted += s * s * c.shifter.read (2.0f + p * window);
                    }
                    y = shifted;
                }
                wet[k] = y;
            }

            reversePos += 1.0f / std::max (64.0f, T);
            reversePos -= std::floor (reversePos);
            shiftPhase += (1.0f - ratio) / window;
            shiftPhase -= std::floor (shiftPhase);

            const float in[2] = { left[i] * a, right[i] * a };
            // once bypassed, even "held" repeats have to fade
            const float loop = a * fb + (1.0f - a) * std::min (fb, 0.55f);
            ch[0].tape.push (saturate (in[0] + loop * ((1.0f - w) * wet[0] + w * wet[1]), dr));
            ch[1].tape.push (saturate (in[1] * (1.0f - w) + loop * ((1.0f - w) * wet[1] + w * wet[0]), dr));

            // dry is only reduced while the pedal is on, so repeats ring out after bypass
            left[i]  = left[i]  * (1.0f - 0.5f * m * a) + m * wet[0];
            right[i] = right[i] * (1.0f - 0.5f * m * a) + m * wet[1];
        }
    }

private:
    static double wrap (double p)       { return p >= 1.0 ? p - 1.0 : p; }
    static float sinTurns (double p)    { return std::sin (2.0f * kPi * (float) p); }

    struct Channel
    {
        DelayLine tape, shifter;
        Biquad lowCut, highCut;
        OnePole tilt;
    };

    Params params;
    double sr = 48000.0;
    std::array<Channel, 2> ch;
    Smoothed time, feedback, drive, width, mix, active, flutter;
    double wowPhase = 0, flutterPhase = 0, scrapePhase = 0;
    float reversePos = 0, shiftPhase = 0, noise = 0;
    uint32_t seed = 0x1234567u;
};
} // namespace fx
