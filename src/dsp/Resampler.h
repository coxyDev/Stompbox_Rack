// Streaming windowed-sinc resampler, and a wrapper that runs a mono process at
// another sample rate with a fixed, known latency.
#pragma once
#include "Common.h"

namespace fx
{
class SincResampler
{
public:
    static constexpr int kHalf = 32;        // input samples each side
    static constexpr int kSteps = 512;      // table points per input sample

    void prepare (double inRate, double outRate)
    {
        step = inRate / outRate;
        const double cutoff = 0.94 * std::min (1.0, outRate / inRate);
        table.assign ((size_t) (kHalf * kSteps + 2), 0.0f);
        for (int i = 0; i <= kHalf * kSteps; ++i)
        {
            const double x = (double) i / kSteps, px = 3.141592653589793 * x * cutoff;
            const double sinc = i == 0 ? 1.0 : std::sin (px) / px;
            const double w = x / kHalf;     // 0 at centre, 1 at the edge
            const double window = 0.42 + 0.5 * std::cos (3.141592653589793 * w)
                                + 0.08 * std::cos (2.0 * 3.141592653589793 * w);
            table[(size_t) i] = (float) (cutoff * sinc * window);
        }
        reset();
    }

    void reset()
    {
        ring.fill (0.0f);
        written = 0;
        position = 0.0;
    }

    // Feeds n input samples and writes every output sample that is now complete.
    // 'out' must hold at least n / step + 2 samples.
    int process (const float* in, int n, float* out)
    {
        int produced = 0;
        for (int i = 0; i < n; ++i)
        {
            ring[(size_t) (written & kMask)] = in[i];
            ++written;
            while (position + kHalf < (double) written)
            {
                out[produced++] = interpolate();
                position += step;
            }
        }
        return produced;
    }

private:
    static constexpr int kMask = 127;

    float interpolate() const
    {
        const auto base = (long long) position;
        const double frac = position - (double) base;
        float sum = 0.0f;
        for (long long k = base - kHalf + 1; k <= base + kHalf; ++k)
        {
            if (k < 0) continue;
            const double x = std::abs ((double) (k - base) - frac) * kSteps;
            const auto i = (size_t) x;
            const float f = (float) (x - (double) i);
            sum += ring[(size_t) (k & kMask)] * (table[i] + f * (table[i + 1] - table[i]));
        }
        return sum;
    }

    std::vector<float> table;
    std::array<float, 128> ring {};
    long long written = 0;
    double position = 0.0, step = 1.0;
};

// host rate -> inner rate -> process -> host rate
class RateBridge
{
public:
    void prepare (double hostRate, double innerRate, int maxBlock)
    {
        same = std::abs (hostRate - innerRate) < 1.0;
        maxHost = maxBlock;
        maxInner = same ? maxBlock : (int) std::ceil (maxBlock * innerRate / hostRate) + 4;
        inner.assign ((size_t) maxInner, 0.0f);
        processed.assign ((size_t) maxInner, 0.0f);
        lag = same ? 0 : (int) std::ceil (SincResampler::kHalf * (1.0 + hostRate / innerRate)) + 4;
        if (! same)
        {
            in.prepare (hostRate, innerRate);
            out.prepare (innerRate, hostRate);
            queue.assign ((size_t) (maxBlock + lag + 64), 0.0f);
            back.assign ((size_t) (maxBlock + 64), 0.0f);
        }
        reset();
    }

    void reset()
    {
        if (same) return;
        in.reset(); out.reset();
        std::fill (queue.begin(), queue.end(), 0.0f);
        queued = lag;       // start with 'lag' samples of silence
    }

    int latency() const     { return lag; }
    int innerBlock() const  { return maxInner; }

    // fn (const float* input, float* output, int count) runs at the inner rate.
    template <typename Fn>
    void process (float* data, int n, Fn&& fn)
    {
        for (int start = 0; start < n; start += maxHost)
        {
            const int count = std::min (maxHost, n - start);
            float* d = data + start;
            if (same)
            {
                fn (d, processed.data(), count);
                std::copy (processed.begin(), processed.begin() + count, d);
                continue;
            }
            const int m = in.process (d, count, inner.data());
            if (m > 0) fn (inner.data(), processed.data(), m);
            const int got = out.process (processed.data(), m, back.data());
            std::copy (back.begin(), back.begin() + got, queue.begin() + queued);
            queued += got;
            const int take = std::min (count, queued);
            std::copy (queue.begin(), queue.begin() + take, d);
            std::fill (d + take, d + count, 0.0f);
            std::copy (queue.begin() + take, queue.begin() + queued, queue.begin());
            queued -= take;
        }
    }

private:
    bool same = true;
    int lag = 0, maxHost = 512, maxInner = 512, queued = 0;
    SincResampler in, out;
    std::vector<float> inner, processed, queue, back;
};

// Whole-sample delay, used to line up parallel signal paths.
class FixedDelay
{
public:
    void prepare (int samples)  { ring.assign ((size_t) std::max (0, samples), 0.0f); pos = 0; }
    void reset()                { std::fill (ring.begin(), ring.end(), 0.0f); pos = 0; }
    float process (float x)
    {
        if (ring.empty()) return x;
        const float y = ring[pos];
        ring[pos] = x;
        pos = pos + 1 == ring.size() ? 0 : pos + 1;
        return y;
    }

private:
    std::vector<float> ring;
    size_t pos = 0;
};
} // namespace fx
