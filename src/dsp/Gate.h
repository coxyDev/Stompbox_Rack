// Noise gate with hysteresis, so a fading note does not chatter.
#pragma once
#include "Common.h"

namespace fx
{
class Gate
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        fall = timeCoeff (0.02f, sr);
        attack = timeCoeff (0.001f, sr);
        set (thresholdDb, releaseMs);
        reset();
    }

    void reset() { envelope = 0.0f; gain = 0.0f; open = false; hold = 0; }

    void set (float threshold, float release)
    {
        thresholdDb = threshold;
        releaseMs = release;
        opensAt = dbToGain (threshold);
        closesAt = opensAt * 0.5f;          // 6 dB lower
        releaseCoeff = timeCoeff (release * 0.001f / 3.0f, sr);
    }

    void process (float* left, float* right, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            const float peak = std::max (std::abs (left[i]), std::abs (right[i]));
            envelope = flush (std::max (peak, envelope - fall * envelope));
            if (envelope > opensAt)        { open = true; hold = (int) (sr * 0.03); }
            else if (envelope < closesAt)  { if (hold > 0) --hold; else open = false; }
            gain = flush (gain + (open ? attack : releaseCoeff) * ((open ? 1.0f : 0.0f) - gain));
            left[i] *= gain;
            right[i] *= gain;
        }
    }

private:
    double sr = 48000.0;
    float thresholdDb = -60.0f, releaseMs = 80.0f, opensAt = 0.001f, closesAt = 0.0005f;
    float fall = 0, attack = 0, releaseCoeff = 0, envelope = 0, gain = 0;
    bool open = false;
    int hold = 0;
};
} // namespace fx
