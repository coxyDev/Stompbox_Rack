// Things that move: low-frequency oscillators and a two-head pitch shifter.
#pragma once
#include "Common.h"

namespace fx
{
inline float fract (float p)        { return p - std::floor (p); }
inline float sinTurns (float p)     { return std::sin (2.0f * kPi * p); }
inline float triTurns (float p)     { p = fract (p + 0.25f); return 1.0f - 4.0f * std::abs (p - 0.5f); }

// Phase in turns, 0 to 1.
struct Lfo
{
    double phase = 0.0;
    void reset()    { phase = 0.0; }
    float advance (double hz, double sr)
    {
        phase += hz / sr;
        phase -= std::floor (phase);
        return (float) phase;
    }
};

// Two read heads crossfading over a short buffer: plays its input 'ratio' times faster.
class Shifter
{
public:
    void prepare (double sr, float seconds = 0.06f)
    {
        window = seconds * (float) sr;
        line.prepare ((size_t) window + 8);
    }
    void reset (float startPhase = 0.0f)    { line.reset(); phase = startPhase; }

    float process (float x, float ratio)
    {
        line.push (x);
        float y = 0.0f;
        for (int head = 0; head < 2; ++head)
        {
            const float p = fract (phase + 0.5f * (float) head);
            const float s = std::sin (kPi * p);
            y += s * s * line.read (2.0f + p * window);
        }
        phase = fract (phase + (1.0f - ratio) / window);
        return y;
    }

private:
    DelayLine line;
    float window = 2880.0f, phase = 0.0f;
};
} // namespace fx
