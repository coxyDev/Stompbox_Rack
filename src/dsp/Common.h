// Small DSP building blocks shared by the pedals. No framework dependencies.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace fx
{
constexpr float kPi = 3.14159265358979f;

inline float clampf (float v, float lo, float hi)   { return std::min (hi, std::max (lo, v)); }
inline float dbToGain (float db)                    { return std::pow (10.0f, db * 0.05f); }
inline float gainToDb (float g)                     { return 20.0f * std::log10 (std::max (g, 1.0e-9f)); }
inline float flush (float v)                        { return std::abs (v) < 1.0e-15f ? 0.0f : v; }

// One-pole coefficient that covers about 63% of a step in 'seconds'.
inline float timeCoeff (float seconds, double sr)
{
    return 1.0f - std::exp (-1.0f / (std::max (1.0e-6f, seconds) * (float) sr));
}

struct OnePole
{
    float a = 1.0f, z = 0.0f;
    void setCutoff (float hz, double sr)
    {
        a = 1.0f - std::exp (-2.0f * kPi * clampf (hz, 1.0f, 0.45f * (float) sr) / (float) sr);
    }
    float lp (float x)  { z = flush (z + a * (x - z)); return z; }
    float hp (float x)  { return x - lp (x); }
    void reset()        { z = 0.0f; }
};

// Transposed direct form II with the usual "Audio EQ Cookbook" designs.
struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

    float process (float x)
    {
        const float y = b0 * x + z1;
        z1 = flush (b1 * x - a1 * y + z2);
        z2 = flush (b2 * x - a2 * y);
        return y;
    }
    void reset() { z1 = z2 = 0.0f; }

    void set (double B0, double B1, double B2, double A0, double A1, double A2)
    {
        b0 = (float) (B0 / A0); b1 = (float) (B1 / A0); b2 = (float) (B2 / A0);
        a1 = (float) (A1 / A0); a2 = (float) (A2 / A0);
    }
    static double w0 (double sr, double f)  { return 2.0 * kPi * std::min (f, 0.45 * sr) / sr; }

    void lowpass (double sr, double f, double q = 0.707)
    {
        const double w = w0 (sr, f), c = std::cos (w), al = std::sin (w) / (2 * q);
        set ((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void highpass (double sr, double f, double q = 0.707)
    {
        const double w = w0 (sr, f), c = std::cos (w), al = std::sin (w) / (2 * q);
        set ((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void shelf (double sr, double f, double db, bool high)
    {
        const double w = w0 (sr, f), c = std::cos (w), A = std::pow (10.0, db / 40.0);
        const double k = 2.0 * std::sqrt (A) * std::sin (w) / std::sqrt (2.0);
        const double s = high ? -1.0 : 1.0;
        set (A * ((A + 1) - s * (A - 1) * c + k),  s * 2 * A * ((A - 1) - s * (A + 1) * c),  A * ((A + 1) - s * (A - 1) * c - k),
             (A + 1) + s * (A - 1) * c + k,        -s * 2 * ((A - 1) + s * (A + 1) * c),     (A + 1) + s * (A - 1) * c - k);
    }
    void peak (double sr, double f, double q, double db)
    {
        const double w = w0 (sr, f), c = std::cos (w), al = std::sin (w) / (2 * q), A = std::pow (10.0, db / 40.0);
        set (1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }
};

struct Smoothed
{
    float current = 0, target = 0, k = 1;
    void prepare (double sr, float seconds = 0.02f) { k = timeCoeff (seconds, sr); }
    void set (float t)  { target = t; }
    void snap()         { current = target; }
    float next()        { current += k * (target - current); return current; }
};

// Circular buffer with 4-point Hermite interpolation.
class DelayLine
{
public:
    void prepare (size_t maxSamples)
    {
        size_t n = 16;
        while (n < maxSamples + 8) n <<= 1;
        buf.assign (n, 0.0f);
        mask = n - 1;
        w = 0;
    }
    void reset()            { std::fill (buf.begin(), buf.end(), 0.0f); }
    void push (float x)     { buf[w] = x; w = (w + 1) & mask; }

    // delay 1 returns the sample pushed last
    float readInt (size_t delay) const  { return buf[(w - delay) & mask]; }

    float read (float delay) const
    {
        delay = clampf (delay, 2.0f, (float) (mask - 4));
        const size_t i = (size_t) delay;
        const float f = delay - (float) i;
        const float ym = readInt (i - 1), y0 = readInt (i), y1 = readInt (i + 1), y2 = readInt (i + 2);
        const float c1 = 0.5f * (y1 - ym);
        const float c2 = ym - 2.5f * y0 + 2.0f * y1 - 0.5f * y2;
        const float c3 = 0.5f * (y2 - ym) + 1.5f * (y0 - y1);
        return ((c3 * f + c2) * f + c1) * f + y0;
    }

private:
    std::vector<float> buf;
    size_t mask = 0, w = 0;
};

// Orthogonal 8x8 mixing matrix for feedback delay networks: it preserves energy.
inline void hadamard (std::array<float, 8>& v)
{
    for (int step = 1; step < 8; step <<= 1)
        for (int i = 0; i < 8; i += step << 1)
            for (int j = i; j < i + step; ++j)
            {
                const float a = v[(size_t) j], b = v[(size_t) (j + step)];
                v[(size_t) j] = a + b;
                v[(size_t) (j + step)] = a - b;
            }
    for (auto& s : v) s *= 0.35355339f;
}

// 4x oversampling with a windowed-sinc FIR in each direction.
// Round trip delay is kLatency samples at the base rate.
class Oversampler4x
{
public:
    static constexpr int kTaps = 129;
    static constexpr int kLatency = 32;

    Oversampler4x()
    {
        const double fc = 0.45 / 4.0;       // cycles per oversampled sample
        double sum = 0.0;
        for (int i = 0; i < kTaps; ++i)
        {
            const double m = i - (kTaps - 1) / 2.0;
            const double s = m == 0.0 ? 2.0 * fc : std::sin (2.0 * kPi * fc * m) / (kPi * m);
            const double t = (double) i / (kTaps - 1);
            const double win = 0.35875 - 0.48829 * std::cos (2 * kPi * t)
                             + 0.14128 * std::cos (4 * kPi * t) - 0.01168 * std::cos (6 * kPi * t);
            h[(size_t) i] = (float) (s * win);
            sum += s * win;
        }
        for (auto& c : h) c = (float) (c / sum);
    }

    void reset() { up.fill (0.0f); down.fill (0.0f); upPos = downPos = 0; }

    void upsample (float x, float out[4])
    {
        upPos = (upPos + 1) & 63;
        up[(size_t) upPos] = x;
        for (int p = 0; p < 4; ++p)
        {
            float acc = 0.0f;
            for (int k = p, j = 0; k < kTaps; k += 4, ++j)
                acc += h[(size_t) k] * up[(size_t) ((upPos - j) & 63)];
            out[p] = 4.0f * acc;
        }
    }

    float downsample (const float in[4])
    {
        float result = 0.0f;
        for (int p = 0; p < 4; ++p)
        {
            downPos = (downPos + 1) & 255;
            down[(size_t) downPos] = in[p];
            if (p == 0)
                for (int k = 0; k < kTaps; ++k)
                    result += h[(size_t) k] * down[(size_t) ((downPos - k) & 255)];
        }
        return result;
    }

private:
    std::array<float, kTaps> h {};
    std::array<float, 64> up {};
    std::array<float, 256> down {};
    int upPos = 0, downPos = 0;
};
} // namespace fx
