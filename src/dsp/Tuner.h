// What a tuner needs: the latest input, and the pitch of the note in it (YIN).
#pragma once
#include "Common.h"
#include <atomic>

namespace fx
{
// The audio thread writes, the screen reads the newest samples when it likes.
class SampleTap
{
public:
    static constexpr int size = 1 << 15;

    // writes the average of the two channels; pass the same pointer twice for mono
    void write (const float* a, const float* b, int n)
    {
        uint32_t at = written.load (std::memory_order_relaxed);
        for (int i = 0; i < n; ++i, ++at)
            data[at & (size - 1)].store (0.5f * (a[i] + b[i]), std::memory_order_relaxed);
        written.store (at, std::memory_order_release);
    }

    void read (float* out, int n) const
    {
        uint32_t at = written.load (std::memory_order_acquire) - (uint32_t) n;
        for (int i = 0; i < n; ++i, ++at) out[i] = data[at & (size - 1)].load (std::memory_order_relaxed);
    }

private:
    std::array<std::atomic<float>, size> data {};
    std::atomic<uint32_t> written { 0 };
};

class TunerPitch
{
public:
    void prepare (double sampleRate)
    {
        decimate = std::max (1, (int) std::lround (sampleRate / 48000.0));
        sr = sampleRate / decimate;
        window = (int) (sr * 0.085);
        longest = (int) (sr / 27.0);        // below a five-string bass's low B
        shortest = (int) (sr / 1500.0);     // above the top fret of the high E
        x.assign ((size_t) (window + longest + 1), 0.0f);
        d.assign ((size_t) longest + 2, 0.0);
    }

    int samplesNeeded() const   { return (window + longest + 1) * decimate; }

    // 'input' holds samplesNeeded() samples, newest last. 0 means no clear note.
    double detect (const float* input)
    {
        double sum = 0, power = 0;
        for (size_t i = 0; i < x.size(); ++i)
        {
            float v = 0;
            for (int k = 0; k < decimate; ++k) v += input[i * (size_t) decimate + (size_t) k];
            x[i] = v / (float) decimate;
            sum += x[i];
        }
        const double mean = sum / (double) x.size();
        for (auto v : x) power += (v - mean) * (v - mean);
        if (std::sqrt (power / (double) x.size()) < 0.001) return 0;       // under -60 dB

        // difference against itself, lag by lag, until it first matches well
        double total = 0, best = 1.0e9;
        int found = 0;
        for (int lag = 1; lag <= longest; ++lag)
        {
            double diff = 0;
            for (int i = 0; i < window; ++i)
            {
                const double e = (double) x[(size_t) i] - (double) x[(size_t) (i + lag)];
                diff += e * e;
            }
            d[(size_t) lag] = diff;
            total += diff;
            const double score = total > 0 ? diff * lag / total : 1.0;

            if (lag < shortest) continue;
            if (score < best)                   { best = score; found = lag; }
            else if (best < 0.12)               break;      // past the bottom of a good dip
        }
        if (found <= shortest || found >= longest || best > 0.2) return 0;

        // fit a parabola through the dip to land between samples
        const double before = d[(size_t) found - 1], at = d[(size_t) found], after = d[(size_t) found + 1];
        const double curve = before - 2.0 * at + after;
        const double shift = curve > 0 ? 0.5 * (before - after) / curve : 0.0;
        return sr / (found + std::max (-0.5, std::min (0.5, shift)));
    }

private:
    std::vector<float> x;
    std::vector<double> d;
    double sr = 48000;
    int decimate = 1, window = 0, longest = 0, shortest = 0;
};
} // namespace fx
