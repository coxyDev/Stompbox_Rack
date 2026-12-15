// Ten-band graphic equaliser, one slider per octave.
#pragma once
#include "Common.h"

namespace fx
{
class GraphicEq
{
public:
    static constexpr int bands = 10;
    static constexpr double centres[bands] = { 31.25, 62.5, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 };

    struct Params
    {
        std::array<float, bands> gain {};   // dB
        float level = 0.0f;                 // dB
    };

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        follow = 1.0f - std::exp (-(float) step / (0.02f * (float) sr));
        active.prepare (sr);
        current = target;
        active.snap();
        for (int b = 0; b < bands; ++b) design (b);
        reset();
    }

    void setParams (const Params& p)    { target = p; }
    void setActive (bool on)            { active.set (on ? 1.0f : 0.0f); }

    void reset()
    {
        for (auto& channel : filters)
            for (auto& f : channel) f.reset();
        count = 0;
    }

    void process (float* l, float* r, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            if (count == 0) glide();
            count = (count + 1) % step;

            float a = l[i], b = r[i];
            for (int band = 0; band < bands; ++band)
            {
                a = filters[0][(size_t) band].process (a);
                b = filters[1][(size_t) band].process (b);
            }
            const float wet = active.next(), gain = level;
            l[i] += wet * (a * gain - l[i]);
            r[i] += wet * (b * gain - r[i]);
        }
    }

private:
    static constexpr int step = 32;         // samples between coefficient updates

    void design (int band)
    {
        for (auto& channel : filters)
            channel[(size_t) band].peak (sr, centres[band], 1.414, current.gain[(size_t) band]);
        level = dbToGain (current.level);
    }

    // eases towards the sliders, so moving one does not crackle
    void glide()
    {
        const auto towards = [this] (float& value, float wanted)
        {
            if (value == wanted) return false;
            value += follow * (wanted - value);
            if (std::abs (wanted - value) < 0.01f) value = wanted;
            return true;
        };
        for (int b = 0; b < bands; ++b)
            if (towards (current.gain[(size_t) b], target.gain[(size_t) b])) design (b);
        if (towards (current.level, target.level)) level = dbToGain (current.level);
    }

    std::array<std::array<Biquad, bands>, 2> filters {};
    Params target, current;
    Smoothed active;
    double sr = 48000;
    float follow = 1.0f, level = 1.0f;
    int count = 0;
};
} // namespace fx
