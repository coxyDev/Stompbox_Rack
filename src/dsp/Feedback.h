// Controllable "amp feedback": follows the pitch of a ringing note and swells a
// harmonic of it in, sustaining while the note rings (or forever with Hold).
#pragma once
#include "Common.h"

namespace fx
{
// YIN pitch detector on a downsampled copy of the input.
class PitchDetector
{
public:
    static constexpr int kWindow = 512, kMaxLag = 200;

    void prepare (double sampleRate)
    {
        step = std::max (1, (int) std::lround (sampleRate / 12000.0));
        rate = sampleRate / step;
        antiAlias[0].lowpass (sampleRate, 1800.0, 0.54);
        antiAlias[1].lowpass (sampleRate, 1800.0, 1.31);
        hop = (int) (rate * 0.01);
        reset();
    }

    void reset()
    {
        ring.fill (0.0f);
        pos = count = phase = 0;
        antiAlias[0].reset(); antiAlias[1].reset();
        hz = 0.0f;
    }

    // Returns true when a new estimate is ready.
    bool push (float x)
    {
        x = antiAlias[1].process (antiAlias[0].process (x));
        if (++phase < step) return false;
        phase = 0;
        ring[(size_t) pos] = x;
        pos = (pos + 1) % kSize;
        if (++count < hop) return false;
        count = 0;
        analyse();
        return true;
    }

    // 0 when no clear pitch
    float frequency() const { return hz; }

private:
    static constexpr int kSize = kWindow + kMaxLag;

    void analyse()
    {
        std::array<float, kSize> x {};
        for (int i = 0; i < kSize; ++i) x[(size_t) i] = ring[(size_t) ((pos + i) % kSize)];

        std::array<float, kMaxLag + 1> d {};
        const int minLag = std::max (2, (int) (rate / 1400.0));
        float running = 0.0f;
        d[0] = 1.0f;
        for (int lag = 1; lag <= kMaxLag; ++lag)
        {
            float sum = 0.0f;
            for (int i = 0; i < kWindow; ++i)
            {
                const float diff = x[(size_t) i] - x[(size_t) (i + lag)];
                sum += diff * diff;
            }
            running += sum;
            d[(size_t) lag] = running > 1.0e-12f ? sum * (float) lag / running : 1.0f;
        }

        int best = 0;
        for (int lag = minLag; lag < kMaxLag; ++lag)
            if (d[(size_t) lag] < 0.15f)
            {
                while (lag + 1 < kMaxLag && d[(size_t) lag + 1] < d[(size_t) lag]) ++lag;
                best = lag;
                break;
            }

        if (best == 0) { hz = 0.0f; return; }
        const float a = d[(size_t) best - 1], b = d[(size_t) best], c = d[(size_t) best + 1];
        const float denom = a - 2.0f * b + c;
        const float shift = std::abs (denom) > 1.0e-9f ? 0.5f * (a - c) / denom : 0.0f;
        hz = (float) rate / ((float) best + shift);
    }

    std::array<float, kSize> ring {};
    Biquad antiAlias[2];
    double rate = 12000.0;
    int step = 4, hop = 120, pos = 0, count = 0, phase = 0;
    float hz = 0;
};

class Feedback
{
public:
    struct Params
    {
        int harmonic = 2;               // 0 octave below, 1 same note, 2 octave up, 3 octave + fifth
        float fadeIn = 1.5f, fadeOut = 0.6f;    // seconds
        float thresholdDb = -38.0f;
        float level = 0.6f;
        float dry = 0.6f;               // dry level while the feedback is fully up
        bool hold = false;
    };

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        detector.prepare (sr);
        follow = timeCoeff (0.08f, sr);
        glide = timeCoeff (0.03f, sr);
        setParams (params);
        reset();
    }

    void reset()
    {
        detector.reset();
        swell = envelope = peak = 0.0f;
        noteHz = targetHz = currentHz = candidate = 0.0f;
        stable = 0;
        phase = wobble = 0.0;
    }

    void setActive (bool on) { engaged = on; }

    void setParams (const Params& p)
    {
        params = p;
        up = timeCoeff (p.fadeIn / 3.0f, sr);
        down = timeCoeff (p.fadeOut / 3.0f, sr);
    }

    float swellAmount() const   { return swell; }
    float outputHz() const      { return swell > 0.001f ? currentHz : 0.0f; }

    void process (float* left, float* right, int n)
    {
        static constexpr float ratios[] = { 0.5f, 1.0f, 2.0f, 3.0f };
        const float ratio = ratios[std::max (0, std::min (3, params.harmonic))];
        const float threshold = dbToGain (params.thresholdDb);

        for (int i = 0; i < n; ++i)
        {
            const float mono = 0.5f * (left[i] + right[i]);
            const float mag = std::abs (mono);
            envelope = flush (mag > envelope ? mag : envelope - follow * envelope);

            if (detector.push (mono))
                track (detector.frequency(), threshold);

            // keep sustaining while the note still rings, 20 dB under the threshold
            const bool ringing = envelope > threshold * 0.1f;
            const bool sounding = engaged && noteHz > 0.0f && (params.hold || ringing);
            swell = flush (swell + (sounding ? up : down) * ((sounding ? 1.0f : 0.0f) - swell));
            if (! sounding && swell < 1.0e-4f) { swell = 0.0f; if (! ringing) noteHz = peak = 0.0f; }

            targetHz = noteHz * ratio;
            if (targetHz > 0.0f)
                currentHz = currentHz <= 0.0f || swell < 0.01f ? targetHz
                                                              : currentHz + glide * (targetHz - currentHz);

            wobble += 5.2 / sr;  if (wobble >= 1.0) wobble -= 1.0;
            const float vibrato = 1.0f + 0.002f * swell * std::sin (2.0f * kPi * (float) wobble);
            phase += (double) (currentHz * vibrato) / sr;  phase -= std::floor (phase);

            const float s = std::sin (2.0f * kPi * (float) phase);
            const float s2 = std::sin (4.0f * kPi * (float) phase);
            const float tone = std::tanh (1.6f * (s + 0.25f * s2)) * 0.85f;
            const float loud = clampf (peak * 1.2f, 0.05f, 0.7f);
            const float fb = tone * loud * params.level * swell * swell;

            const float dryGain = 1.0f - swell * (1.0f - params.dry);
            left[i]  = left[i] * dryGain + fb;
            right[i] = right[i] * dryGain + fb;
        }
    }

private:
    // Accept a new note only after three matching estimates above the threshold.
    void track (float hz, float threshold)
    {
        if (hz <= 0.0f || envelope < threshold) { stable = 0; return; }
        if (candidate > 0.0f && std::abs (std::log2 (hz / candidate)) < 0.03f) ++stable;
        else stable = 1;
        candidate = hz;
        if (stable < 3) return;

        const bool newNote = noteHz <= 0.0f || std::abs (std::log2 (hz / noteHz)) > 0.04f;
        // while holding a swelled note, ignore new ones
        if (params.hold && swell > 0.5f) return;
        if (newNote)
        {
            noteHz = hz;
            peak = envelope;
            if (swell > 0.3f) swell = 0.3f;     // the new note blooms again
        }
        else
        {
            noteHz += 0.3f * (hz - noteHz);
            peak = std::max (peak, envelope);
        }
    }

    Params params;
    double sr = 48000.0, phase = 0, wobble = 0;
    PitchDetector detector;
    bool engaged = false;
    float follow = 0, glide = 0, up = 0, down = 0;
    float swell = 0, envelope = 0, peak = 0;
    float noteHz = 0, targetHz = 0, currentHz = 0, candidate = 0;
    int stable = 0;
};
} // namespace fx
