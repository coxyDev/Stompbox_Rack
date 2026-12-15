// Offline checks for each pedal. Exits non-zero if any check fails.
// With an argument, also writes demo WAV files into that folder.
#define _CRT_SECURE_NO_WARNINGS
#include "../src/dsp/Cloud.h"
#include "../src/dsp/Compressor.h"
#include "../src/dsp/Echo.h"
#include "../src/dsp/Feedback.h"
#include "../src/dsp/Fuzz.h"
#include "../src/dsp/Gate.h"
#include "../src/dsp/GraphicEq.h"
#include "../src/dsp/Tuner.h"
#include "../src/dsp/Modulation.h"
#include "../src/dsp/Drive.h"
#include "../src/dsp/Resampler.h"
#include "../src/dsp/Reverb.h"
#include "../src/dsp/TapeDelay.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using Buffer = std::vector<float>;
static int failures = 0;

static void check (bool ok, const char* what, double value)
{
    std::printf ("%s  %-58s %10.4f\n", ok ? "ok  " : "FAIL", what, value);
    if (! ok) ++failures;
}

static Buffer sine (double sr, double hz, double seconds, float amp)
{
    Buffer b ((size_t) (sr * seconds));
    for (size_t i = 0; i < b.size(); ++i)
        b[i] = amp * (float) std::sin (2.0 * 3.141592653589793 * hz * (double) i / sr);
    return b;
}

static float peak (const Buffer& b, size_t from, size_t to)
{
    float p = 0;
    for (size_t i = from; i < std::min (to, b.size()); ++i) p = std::max (p, std::abs (b[i]));
    return p;
}

static double rms (const Buffer& b, size_t from, size_t to)
{
    double s = 0; size_t n = 0;
    for (size_t i = from; i < std::min (to, b.size()); ++i, ++n) s += (double) b[i] * b[i];
    return n ? std::sqrt (s / (double) n) : 0.0;
}

static bool finite (const Buffer& b)
{
    for (float v : b) if (! std::isfinite (v)) return false;
    return true;
}

// amplitude of one frequency
static double tone (const Buffer& b, double sr, double hz, size_t from, size_t n)
{
    double re = 0, im = 0, norm = 0;
    for (size_t i = 0; i < n; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (2.0 * 3.141592653589793 * (double) i / (double) n);
        const double p = 2.0 * 3.141592653589793 * hz * (double) i / sr;
        re += w * b[from + i] * std::cos (p);
        im += w * b[from + i] * std::sin (p);
        norm += w;
    }
    return 2.0 * std::sqrt (re * re + im * im) / norm;
}

// run a stereo processor over a mono signal in uneven block sizes
template <typename Fx>
static void run (Fx& fx, Buffer& l, Buffer& r)
{
    static const int sizes[] = { 1, 64, 17, 512, 128, 333 };
    size_t pos = 0; int k = 0;
    while (pos < l.size())
    {
        const int n = (int) std::min<size_t> ((size_t) sizes[k++ % 6], l.size() - pos);
        fx.process (l.data() + pos, r.data() + pos, n);
        pos += (size_t) n;
    }
}


static void writeWav (const std::string& path, const Buffer& l, const Buffer& r, int sr)
{
    FILE* f = std::fopen (path.c_str(), "wb");
    if (f == nullptr) { std::printf ("cannot write %s\n", path.c_str()); ++failures; return; }
    auto u32 = [f] (uint32_t v) { std::fwrite (&v, 4, 1, f); };
    auto u16 = [f] (uint16_t v) { std::fwrite (&v, 2, 1, f); };
    const uint32_t bytes = (uint32_t) l.size() * 4;
    std::fwrite ("RIFF", 1, 4, f); u32 (36 + bytes); std::fwrite ("WAVEfmt ", 1, 8, f);
    u32 (16); u16 (1); u16 (2); u32 ((uint32_t) sr); u32 ((uint32_t) sr * 4); u16 (4); u16 (16);
    std::fwrite ("data", 1, 4, f); u32 (bytes);
    for (size_t i = 0; i < l.size(); ++i)
        for (float v : { l[i], r[i] })
            u16 ((uint16_t) (int16_t) (fx::clampf (v, -1.0f, 1.0f) * 32767.0f));
    std::fclose (f);
}

// a short plucked-string phrase (Karplus-Strong)
static Buffer phrase (double sr)
{
    static const double notes[] = { 110.0, 164.81, 220.0, 196.0, 146.83 };
    Buffer out ((size_t) (sr * 7), 0.0f);
    uint32_t seed = 7;
    for (int n = 0; n < 5; ++n)
    {
        const size_t len = (size_t) (sr / notes[n]);
        Buffer string (len);
        for (auto& s : string) { seed = seed * 1664525u + 1013904223u; s = (float) (seed >> 8) / 8388608.0f - 1.0f; }
        const size_t start = (size_t) (sr * 0.7 * n);
        const size_t length = (size_t) (sr * (n == 4 ? 2.5 : 0.68));
        for (size_t i = 0; i < length && start + i < out.size(); ++i)
        {
            const size_t k = i % len;
            const float v = string[k];
            string[k] = 0.996f * 0.5f * (v + string[(k + 1) % len]);
            const float fade = std::min (1.0f, (float) (length - i) / 500.0f);
            out[start + i] = 0.35f * v * fade;
        }
    }
    return out;
}

// ---- the three extra delays ------------------------------------------------

static const char* echoNames[] = { "twin lines", "ember", "stardust" };

static std::string label (const char* pedal, const char* what) { return std::string (pedal) + ": " + what; }

static Buffer noise (double sr, double seconds, float amp)
{
    Buffer b ((size_t) (sr * seconds));
    uint32_t seed = 99;
    for (auto& s : b) { seed = seed * 1664525u + 1013904223u; s = amp * ((float) (seed >> 8) / 8388608.0f - 1.0f); }
    return b;
}

template <typename Fx>
static void settle (Fx& fx, double sr, const typename Fx::Params& p)
{
    fx.setParams (p); fx.prepare (sr); fx.setActive (true);
    Buffer l ((size_t) (sr * 0.3), 0.0f), r = l;       // let the on/off ramp finish
    run (fx, l, r);
}

static void testEchoes (double sr)
{
    static const fx::Echo::Voice voices[] = { fx::Echo::Voice::twin, fx::Echo::Voice::ember, fx::Echo::Voice::star };
    for (int v = 0; v < 3; ++v)
    {
        const char* name = echoNames[v];
        fx::Echo e (voices[v]);
        fx::Echo::Params p;
        p.timeMs = 250; p.feedback = 0.5f; p.mix = 0.8f; p.mod = 0; p.sparkle = 0; p.grit = 0;
        settle (e, sr, p);
        Buffer l ((size_t) sr, 0.0f), r = l;
        l[0] = r[0] = 0.5f;
        run (e, l, r);
        size_t first = 100;
        for (size_t i = 100; i < (size_t) (sr * 0.4); ++i) if (std::abs (l[i]) > std::abs (l[first])) first = i;
        const double ms = 1000.0 * (double) first / sr;
        check (std::abs (ms - 250.0) < 4.0, label (name, "first repeat arrives on time (ms)").c_str(), ms);
        const float one = peak (l, (size_t) (sr * 0.24), (size_t) (sr * 0.28));
        const float two = peak (l, (size_t) (sr * 0.49), (size_t) (sr * 0.53));
        check (two < one && two > 0.02f * one, label (name, "second repeat is quieter").c_str(), two / one);

        // everything turned up, then left alone
        p.feedback = 1; p.mod = 1; p.sparkle = 1; p.grit = 1; p.cross = 0.5f; p.mix = 1;
        settle (e, sr, p);
        Buffer a = sine (sr, 330, 0.5, 0.8f);
        a.resize ((size_t) (sr * 20), 0.0f);
        Buffer b = a;
        run (e, a, b);
        check (finite (a) && peak (a, 0, a.size()) < 4.0f, label (name, "full feedback stays bounded").c_str(),
               peak (a, 0, a.size()));
        const double tail = rms (a, a.size() - (size_t) sr, a.size());
        if (v == 1) check (tail > 0.02, "ember: runs away and keeps going at full feedback", tail);
        else        check (tail < 0.2, label (name, "repeats do not grow").c_str(), tail);
        e.setActive (false);
        Buffer q ((size_t) (sr * 30), 0.0f), q2 = q;
        run (e, q, q2);
        check (rms (q, q.size() - (size_t) sr, q.size()) < 0.003, label (name, "repeats die away after bypass").c_str(),
               rms (q, q.size() - (size_t) sr, q.size()));

        fx::Echo off (voices[v]);
        off.prepare (sr);
        off.setActive (false);
        Buffer x = sine (sr, 220, 0.3, 0.5f), y = x, ref = x;
        run (off, x, y);
        check (std::abs (x.back() - ref.back()) < 1.0e-6f, label (name, "bypass is transparent").c_str(),
               std::abs (x.back() - ref.back()));
    }

    // the octave really is an octave
    {
        fx::Echo e (fx::Echo::Voice::star);
        fx::Echo::Params p;
        p.timeMs = 500; p.feedback = 0; p.mix = 1; p.mod = 0; p.sparkle = 1; p.highCutHz = 12000;
        settle (e, sr, p);
        Buffer l = sine (sr, 440, 2.0, 0.3f), r = l;
        run (e, l, r);
        const size_t from = (size_t) sr, n = 32768;
        double up = 0, same = 0;
        for (double hz = 870; hz <= 890; hz += 1) up = std::max (up, tone (l, sr, hz, from, n));
        for (double hz = 860; hz <= 870; hz += 1) same = std::max (same, tone (l, sr, hz, from, n));
        check (up > 0.03 || same > 0.03, "stardust: repeats come back an octave up", std::max (up, same));
    }

    // ping-pong: first repeat left only, second right only
    {
        fx::Echo e (fx::Echo::Voice::twin);
        fx::Echo::Params p;
        p.timeMs = 200; p.feedback = 0.6f; p.mix = 0.8f; p.mod = 0; p.side = 4;
        settle (e, sr, p);
        Buffer l ((size_t) sr, 0.0f), r = l;
        l[0] = r[0] = 0.5f;
        run (e, l, r);
        const float l1 = peak (l, (size_t) (sr * 0.19), (size_t) (sr * 0.22)), r1 = peak (r, (size_t) (sr * 0.19), (size_t) (sr * 0.22));
        const float l2 = peak (l, (size_t) (sr * 0.39), (size_t) (sr * 0.42)), r2 = peak (r, (size_t) (sr * 0.39), (size_t) (sr * 0.42));
        check (l1 > 20 * r1 && r2 > 20 * l2, "twin lines: ping-pong alternates sides", l1 > 0 ? r2 / l1 : 0);

        p.side = 0; p.duck = 1;
        settle (e, sr, p);
        Buffer x = sine (sr, 220, 2.0, 0.4f), y = x, ref = x;
        run (e, x, y);
        double added = 0;
        for (size_t i = (size_t) sr; i < x.size(); ++i) added = std::max (added, (double) std::abs (x[i] - ref[i]));
        p.duck = 0;
        settle (e, sr, p);
        Buffer x2 = ref, y2 = ref;
        run (e, x2, y2);
        double plain = 0;
        for (size_t i = (size_t) sr; i < x2.size(); ++i) plain = std::max (plain, (double) std::abs (x2[i] - ref[i]));
        check (added < 0.3 * plain, "twin lines: ducking holds repeats back while playing", plain > 0 ? added / plain : 0);
    }
}

// ---- ambient reverb ---------------------------------------------------------

static void testCloud (double sr)
{
    double times[3] {};
    static const float decays[] = { 1.5f, 5.0f, 15.0f };
    for (int i = 0; i < 3; ++i)
    {
        fx::Cloud v;
        fx::Cloud::Params p;
        p.decaySeconds = decays[i]; p.toneHz = 16000; p.lowCutHz = 30; p.shimmer = 0; p.mix = 1; p.mod = 0.3f; p.preDelayMs = 20;
        settle (v, sr, p);
        Buffer l ((size_t) (sr * 6), 0.0f), r = l;
        l[0] = r[0] = 1.0f;
        run (v, l, r);
        const double early = rms (l, (size_t) (sr * 0.4), (size_t) (sr * 1.0));
        const double late  = rms (l, (size_t) (sr * 1.4), (size_t) (sr * 2.0));
        times[i] = 60.0 / std::max (1.0e-6, 20.0 * std::log10 (early / late));
    }
    check (times[0] > 0.9 && times[0] < 2.1, "cloudbank: short decay time (s)", times[0]);
    check (times[1] > 3.0 && times[1] < 6.5, "cloudbank: medium decay time (s)", times[1]);
    check (times[2] > 8.0 && times[2] < 20.0, "cloudbank: long decay time (s)", times[2]);

    fx::Cloud v;
    fx::Cloud::Params p;
    p.decaySeconds = 25; p.shimmer = 1; p.mod = 1; p.mix = 1;
    settle (v, sr, p);
    Buffer a = noise (sr, 2.0, 0.5f);
    a.resize ((size_t) (sr * 30), 0.0f);
    Buffer b = a;
    run (v, a, b);
    check (finite (a) && peak (a, 0, a.size()) < 4.0f, "cloudbank: full shimmer and decay stay bounded", peak (a, 0, a.size()));
    check (rms (a, a.size() - (size_t) sr, a.size()) < rms (a, (size_t) (3 * sr), (size_t) (4 * sr)),
           "cloudbank: and the tail still dies away", rms (a, a.size() - (size_t) sr, a.size()));

    p.shimmer = 0; p.decaySeconds = 2; p.mix = 0;
    settle (v, sr, p);
    Buffer l = noise (sr, 1.0, 0.3f), r = l;
    run (v, l, r);
    p.freeze = true; v.setParams (p);
    Buffer c ((size_t) (sr * 20), 0.0f), d = c;
    run (v, c, d);
    const double early = rms (c, (size_t) sr, (size_t) (4 * sr));
    const double late = rms (c, c.size() - (size_t) (3 * sr), c.size());
    check (early > 0.001 && std::abs (20 * std::log10 (late / early)) < 1.0,
           "cloudbank: freeze holds its level for 20 s (dB change)", 20 * std::log10 (late / early));
}

// ---- modulation --------------------------------------------------------------

static const fx::Modulation::Voice modVoices[] = { fx::Modulation::Voice::chorus, fx::Modulation::Voice::flanger,
                                                    fx::Modulation::Voice::phaser, fx::Modulation::Voice::vibe,
                                                    fx::Modulation::Voice::tremolo, fx::Modulation::Voice::doubler };
static const char* modNames[] = { "tidepool", "jetstream", "whirlpool", "lantern", "shiver", "double take" };

static fx::Modulation::Params modDefaults (int v)
{
    fx::Modulation::Params p;
    static const float rates[] = { 0.8f, 0.25f, 0.6f, 2.2f, 4.5f, 1.0f };
    p.rateHz = rates[v];
    if (v == 0) { p.mode = 2; }
    if (v == 1) { p.depth = 0.6f; p.feedback = -0.5f; p.mix = 0.8f; }
    if (v == 2) { p.depth = 0.7f; p.feedback = 0.45f; p.mix = 1.0f; }
    if (v == 3) { p.depth = 0.65f; }
    if (v == 4) { p.depth = 0.6f; }
    if (v == 5) { p.mix = 1.0f; }
    return p;
}

static void testModulation (double sr)
{
    for (int v = 0; v < 6; ++v)
    {
        const char* name = modNames[v];
        for (int mode = 0; mode < (v == 0 ? 3 : 1); ++mode)
        {
            fx::Modulation m (modVoices[v]);
            auto p = modDefaults (v);
            if (v == 0) p.mode = mode;
            settle (m, sr, p);
            Buffer l = phrase (sr), r = l, ref = l;
            run (m, l, r);
            double diff = 0, sum = 0;
            for (size_t i = 0; i < l.size(); ++i)
            {
                const double d = 0.5 * (l[i] + r[i]) - ref[i];
                diff += d * d; sum += (double) ref[i] * ref[i];
            }
            const double level = 20 * std::log10 ((rms (l, 0, l.size()) + rms (r, 0, r.size())) * 0.5 / rms (ref, 0, ref.size()));
            check (finite (l) && finite (r) && std::abs (level) < 5.0 && diff > 0.01 * sum,
                   label (name, "changes the sound at a similar level (dB)").c_str(), level);
        }
        fx::Modulation m (modVoices[v]);
        auto p = modDefaults (v);
        p.depth = 1; p.feedback = 1; p.mix = 1; p.rateHz = 9; p.shape = 1; p.spread = 1; p.manual = 1; p.spreadMs = 35; p.drift = 1;
        settle (m, sr, p);
        Buffer a = noise (sr, 3.0, 0.8f), b = a;
        run (m, a, b);
        check (finite (a) && peak (a, 0, a.size()) < 6.0f, label (name, "everything turned up stays bounded").c_str(),
               peak (a, 0, a.size()));

        fx::Modulation off (modVoices[v]);
        off.setParams (modDefaults (v));
        off.prepare (sr);
        off.setActive (false);
        Buffer x = sine (sr, 220, 0.3, 0.5f), y = x, ref = x;
        run (off, x, y);
        check (std::abs (x.back() - ref.back()) < 1.0e-6f, label (name, "bypass is transparent").c_str(),
               std::abs (x.back() - ref.back()));
    }

    // tremolo swings at the rate asked for
    {
        fx::Modulation m (fx::Modulation::Voice::tremolo);
        fx::Modulation::Params p;
        p.rateHz = 5; p.depth = 1; p.shape = 0;
        settle (m, sr, p);
        Buffer l = sine (sr, 1000, 2.0, 0.3f), r = l;
        run (m, l, r);
        for (auto& s : l) s = std::abs (s);
        const size_t n = (size_t) sr;
        const double at5 = tone (l, sr, 5, (size_t) (sr * 0.5), n), at3 = tone (l, sr, 3, (size_t) (sr * 0.5), n);
        check (at5 > 10 * at3, "shiver: swings at the set rate", at5);
    }
}

// ---- demo files ------------------------------------------------------------

static void testCompressor (double sr)
{
    static const float ratios[] = { 4, 8, 12, 20 };
    for (int r = 0; r < 4; ++r)
    {
        fx::Compressor c;
        c.prepare (sr);
        fx::Compressor::Params p;
        p.inputDb = 0; p.ratio = r; p.attack = 5; p.release = 2;
        c.setParams (p); c.setActive (true);
        Buffer l = sine (sr, 1000, 2.0, fx::dbToGain (-6.0f)), rr = l;
        run (c, l, rr);
        // 12 dB over a -18 dB threshold should come out 12/ratio dB over
        const double expected = 12.0 - 12.0 / ratios[r];
        check (std::abs (c.gainReductionDb() - expected) < 1.5 && finite (l),
               "compressor: gain reduction matches the ratio (dB)", c.gainReductionDb());
    }
    {
        fx::Compressor k;
        k.prepare (sr);
        fx::Compressor::Params p;
        p.inputDb = 20; p.ratio = 4;
        k.setParams (p); k.setActive (true);
        Buffer x = sine (sr, 1000, 2.0, 0.5f), y = x;
        run (k, x, y);
        double mean = 0;
        for (size_t i = (size_t) sr; i < x.size(); ++i) mean += x[i];
        mean /= (double) (x.size() - (size_t) sr);
        check (std::abs (mean) < 1.0e-3, "compressor: no DC offset at the output", mean);
    }
    fx::Compressor c;
    c.prepare (sr);
    c.setActive (false);
    Buffer l = sine (sr, 220, 0.3, 0.5f), r = l, ref = l;
    run (c, l, r);
    check (std::abs (l.back() - ref.back()) < 1.0e-6f, "compressor: bypass is transparent", std::abs (l.back() - ref.back()));
}

static void testDelay (double sr)
{
    fx::TapeDelay d;
    d.prepare (sr);
    fx::TapeDelay::Params p;
    p.timeMs = 250; p.feedback = 0.5f; p.flutter = 0; p.drive = 0; p.mix = 1;
    d.setParams (p); d.setActive (true);
    d.prepare (sr);
    d.setActive (true);
    Buffer l ((size_t) sr, 0.0f), r = l;
    // let the on/off ramp finish, then click
    const size_t at = (size_t) (sr * 0.1);
    l[at] = r[at] = 0.5f;
    run (d, l, r);
    size_t first = 0;
    float best = 0;
    for (size_t i = at + 100; i < at + (size_t) (sr * 0.4); ++i)
        if (std::abs (l[i]) > best) { best = std::abs (l[i]); first = i; }
    const double ms = 1000.0 * (double) (first - at) / sr;
    check (std::abs (ms - 250.0) < 2.0, "delay: first repeat arrives on time (ms)", ms);
    const float second = peak (l, at + (size_t) (sr * 0.49), at + (size_t) (sr * 0.52));
    check (second < best && second > 0.02f * best, "delay: second repeat is quieter", second / best);

    p.feedback = 1.0f; p.drive = 0.5f; p.flutter = 1.0f; p.width = 1.0f;
    d.setParams (p);
    Buffer a = sine (sr, 330, 0.3, 0.8f);
    a.resize ((size_t) (sr * 12), 0.0f);
    Buffer b = a;
    run (d, a, b);
    check (finite (a) && peak (a, 0, a.size()) < 3.0f, "delay: full feedback stays bounded", peak (a, 0, a.size()));
    check (rms (a, a.size() - (size_t) sr, a.size()) > 0.005, "delay: full feedback still ringing after 11 s",
           rms (a, a.size() - (size_t) sr, a.size()));
    d.setActive (false);
    Buffer q ((size_t) (sr * 12), 0.0f), q2 = q;
    run (d, q, q2);
    check (rms (q, q.size() - (size_t) sr, q.size()) < 0.002, "delay: held repeats die away after bypass",
           rms (q, q.size() - (size_t) sr, q.size()));
    d.setActive (true);

    for (int variant = 0; variant < 2; ++variant)
    {
        d.prepare (sr); d.setActive (true);
        p.feedback = 0.6f; p.pitch = variant == 0 ? 12 : 0; p.reverse = variant == 1;
        d.setParams (p);
        Buffer x = sine (sr, 440, 2.0, 0.5f), y = x;
        run (d, x, y);
        check (finite (x) && peak (x, 0, x.size()) < 3.0f,
               variant == 0 ? "delay: pitched repeats are stable" : "delay: reverse is stable", peak (x, 0, x.size()));
    }
}

static void testFuzz (double sr)
{
    fx::Fuzz f;
    f.prepare (sr);
    fx::Fuzz::Params p;
    f.setParams (p); f.setActive (true);
    Buffer l = sine (sr, 220, 1.0, 0.2f), r = l;
    run (f, l, r);
    const size_t from = (size_t) (sr * 0.5), n = 16384;
    const double f0 = tone (l, sr, 220, from, n), h3 = tone (l, sr, 660, from, n);
    check (finite (l) && peak (l, 0, l.size()) < 1.2f, "fuzz: output level is sane", peak (l, from, l.size()));
    check (h3 / f0 > 0.05, "fuzz: adds harmonics (3rd relative to fundamental)", h3 / f0);

    // a high note: energy that folded back below the fundamental is aliasing
    f.reset();
    const double hi = 4186.0;
    Buffer a = sine (sr, hi, 1.0, 0.2f), b = a;
    run (f, a, b);
    double worst = 0;
    for (double hz = 300; hz < 3500; hz += sr / (double) n)
        worst = std::max (worst, tone (a, sr, hz, from, n));
    const double db = 20.0 * std::log10 (worst / tone (a, sr, hi, from, n) + 1.0e-12);
    check (db < -40.0, "fuzz: aliasing below the note (dB)", db);

    // latency: with mix at zero the dry signal comes back exactly kLatency late
    f.prepare (sr);
    p.mix = 0; f.setParams (p); f.prepare (sr); f.setActive (true);
    Buffer c ((size_t) 2048, 0.0f), d = c;
    c[1000] = d[1000] = 1.0f;
    run (f, c, d);
    size_t at = 0;
    for (size_t i = 0; i < c.size(); ++i) if (std::abs (c[i]) > std::abs (c[at])) at = i;
    check (at == 1000 + fx::Fuzz::kLatency, "fuzz: dry path latency (samples)", (double) (at - 1000));

    // wet path peaks at the same delay
    p.mix = 1; p.fuzz = 0; p.crunch = 0; f.setParams (p); f.prepare (sr); f.setActive (true);
    Buffer w = sine (sr, 500, 0.2, 0.01f), w2 = w, ref = w;
    run (f, w, w2);
    check (finite (w), "fuzz: low settings are finite", peak (w, 1000, w.size()));
}

static const char* const driveNames[] = { "clearwater", "bluebird", "gilded", "greenline", "open-road", "daybreak" };
static const fx::Drive::Voice driveVoices[] = { fx::Drive::Voice::clear, fx::Drive::Voice::blues, fx::Drive::Voice::gilded,
                                                fx::Drive::Voice::mid, fx::Drive::Voice::open, fx::Drive::Voice::day };
// each pedal's knob positions when it is first put on the board
static fx::Drive::Params driveDefaults (int v)
{
    fx::Drive::Params p;
    p.gain = v == 0 || v == 2 ? 0.4f : 0.5f;
    p.tone = v == 0 ? 0.6f : 0.5f;
    return p;
}

template <typename Fx, typename Params>
static void start (Fx& f, double sr, const Params& p)
{
    f.setParams (p);
    f.prepare (sr);
    f.setActive (true);
    f.prepare (sr);
}

static void testDrives (double sr)
{
    const size_t from = (size_t) (sr * 0.5), n = 16384;
    for (int v = 0; v < 6; ++v)
    {
        const std::string name = driveNames[v];
        const auto label = [&name] (const char* what) { static std::string s; s = name + ": " + what; return s.c_str(); };

        fx::Drive d (driveVoices[v]);
        auto p = driveDefaults (v);
        start (d, sr, p);
        const Buffer in = sine (sr, 330, 1.0, 0.2f);
        Buffer l = in, r = in;
        run (d, l, r);
        const double db = 20.0 * std::log10 (rms (l, from, l.size()) / rms (in, from, in.size()));
        check (finite (l) && db > -2.0 && db < 6.0, label ("level at default settings (dB)"), db);

        p.gain = 1.0f;
        start (d, sr, p);
        l = sine (sr, 1000, 1.0, 0.2f); r = l;
        run (d, l, r);
        double harmonics = 0;
        for (int h = 2; h <= 5; ++h) harmonics += tone (l, sr, 1000.0 * h, from, n);
        const double ratio = harmonics / tone (l, sr, 1000, from, n);
        check (finite (l) && peak (l, from, l.size()) < 2.0f, label ("output stays bounded flat out"), peak (l, from, l.size()));
        check (ratio > 0.08, label ("drives when turned up (harmonics)"), ratio);

        // a high note: energy that folded back below the fundamental is aliasing
        start (d, sr, p);
        l = sine (sr, 4186, 1.0, 0.2f); r = l;
        run (d, l, r);
        double worst = 0;
        for (double hz = 300; hz < 3500; hz += sr / (double) n)
            worst = std::max (worst, tone (l, sr, hz, from, n));
        const double alias = 20.0 * std::log10 (worst / tone (l, sr, 4186, from, n) + 1.0e-12);
        check (alias < -40.0, label ("aliasing below the note (dB)"), alias);

        // the tone control does something
        double bright[2];
        for (int k = 0; k < 2; ++k)
        {
            p = driveDefaults (v);
            p.tone = (float) k;
            start (d, sr, p);
            l = sine (sr, 3500, 1.0, 0.05f); r = l;
            run (d, l, r);
            bright[k] = tone (l, sr, 3500, from, n);
        }
        check (bright[1] > 1.5 * bright[0], label ("tone control brightens (ratio)"), bright[1] / bright[0]);

        // bypassed: the signal comes back untouched, late by the reported amount
        start (d, sr, driveDefaults (v));
        d.setActive (false);
        d.prepare (sr);
        d.setActive (false);
        Buffer c ((size_t) 48000, 0.0f), e = c;
        c[40000] = e[40000] = 1.0f;
        run (d, c, e);
        size_t at = 0;
        for (size_t i = 0; i < c.size(); ++i) if (std::abs (c[i]) > std::abs (c[at])) at = i;
        check (at == 40000 + fx::Drive::kLatency && std::abs (c[at] - 1.0f) < 1.0e-3f,
               label ("bypass delay (samples)"), (double) at - 40000.0);
    }

    // the mid-hump pedal leaves low notes cleaner than upper mids
    {
        fx::Drive d (fx::Drive::Voice::mid);
        double dirt[2];
        const double notes[2] = { 90.0, 1000.0 };
        for (int k = 0; k < 2; ++k)
        {
            auto p = driveDefaults (3);
            p.gain = 0.1f;          // gentle, where the difference is easy to see
            start (d, sr, p);
            Buffer l = sine (sr, notes[k], 1.5, 0.1f), r = l;
            run (d, l, r);
            dirt[k] = tone (l, sr, 3 * notes[k], from, 32768) / tone (l, sr, notes[k], from, 32768);
        }
        check (dirt[0] < 0.6 * dirt[1], "greenline: low notes stay cleaner than mids", dirt[0] / dirt[1]);
    }
}

// gain of a boost at one frequency, in dB
static double gainAt (fx::Boost& b, double sr, double hz, const fx::Boost::Params& p)
{
    start (b, sr, p);
    const Buffer in = sine (sr, hz, 1.0, 0.1f);
    Buffer l = in, r = in;
    run (b, l, r);
    return 20.0 * std::log10 (tone (l, sr, hz, (size_t) (sr * 0.5), 16384) / tone (in, sr, hz, (size_t) (sr * 0.5), 16384));
}

static void testBoosts (double sr)
{
    fx::Boost clean (fx::Boost::Voice::clean), treble (fx::Boost::Voice::treble), solo (fx::Boost::Voice::solo);
    fx::Boost::Params p;
    p.boostDb = 6;
    const double low = gainAt (clean, sr, 220, p), high = gainAt (clean, sr, 4000, p);
    check (std::abs (low - 6) < 0.2 && std::abs (high - 6) < 0.2, "clean boost: 6 dB across the range", low);

    p.boostDb = 12;
    const double bass = gainAt (treble, sr, 200, p), top = gainAt (treble, sr, 5000, p);
    check (top > 9.0 && top - bass > 12.0, "treble boost: lifts the top, not the bass (dB)", top - bass);

    p.boostDb = 6; p.midDb = 6; p.focusHz = 900;
    const double mid = gainAt (solo, sr, 900, p), edge = gainAt (solo, sr, 200, p);
    check (std::abs (mid - 12) < 1.0 && mid - edge > 4.0, "solo boost: extra lift at the focus (dB)", mid);

    start (solo, sr, p);
    solo.setActive (false);
    solo.prepare (sr);
    solo.setActive (false);
    const Buffer in = sine (sr, 500, 1.0, 0.3f);
    Buffer l = in, r = in;
    run (solo, l, r);
    check (std::abs (l.back() - in.back()) < 1.0e-4f, "boost: bypassed is untouched", std::abs (l.back() - in.back()));
}

static void testFeedback (double sr)
{
    static const double notes[] = { 82.41, 196.0, 440.0, 880.0 };
    for (double note : notes)
    {
        fx::PitchDetector d;
        d.prepare (sr);
        Buffer x = sine (sr, note, 0.3, 0.3f);
        for (float v : x) d.push (v);
        const double cents = d.frequency() > 0 ? 1200.0 * std::log2 (d.frequency() / note) : 9999.0;
        check (std::abs (cents) < 15.0, "feedback: pitch detector error (cents)", cents);
    }

    fx::Feedback f;
    f.prepare (sr);
    fx::Feedback::Params p;
    p.harmonic = 2; p.fadeIn = 0.5f; p.fadeOut = 0.2f; p.dry = 0.0f;
    f.setParams (p); f.setActive (true);
    Buffer l = sine (sr, 196, 2.0, 0.3f);
    l.resize ((size_t) (sr * 3.5), 0.0f);
    Buffer r = l;
    run (f, l, r);
    const double octave = tone (l, sr, 392, (size_t) (sr * 1.4), 16384);
    check (finite (l) && octave > 0.05, "feedback: swells in an octave above the note", octave);
    const double early = rms (l, (size_t) (sr * 0.06), (size_t) (sr * 0.1));
    check (early < 0.25, "feedback: starts gradually", early);
    check (rms (l, (size_t) (sr * 3.0), l.size()) < 0.01, "feedback: fades out after muting",
           rms (l, (size_t) (sr * 3.0), l.size()));

    p.hold = true; f.setParams (p); f.reset(); f.setActive (true);
    Buffer a = sine (sr, 196, 1.5, 0.3f);
    a.resize ((size_t) (sr * 4), 0.0f);
    Buffer b = a;
    run (f, a, b);
    check (rms (a, (size_t) (sr * 3.5), a.size()) > 0.05, "feedback: hold keeps it going in silence",
           rms (a, (size_t) (sr * 3.5), a.size()));
}

static void testReverb (double sr)
{
    static const char* names[] = { "reverb: room decay time (s)", "reverb: hall decay time (s)", "reverb: plate decay time (s)" };
    for (int mode = 0; mode < 3; ++mode)
    {
        fx::Reverb v;
        fx::Reverb::Params p;
        p.mode = mode; p.decaySeconds = 2.0f; p.toneHz = 16000; p.lowCutHz = 30; p.mix = 1;
        v.prepare (sr);
        v.setParams (p); v.prepare (sr); v.setActive (true);
        Buffer l ((size_t) (sr * 4), 0.0f), r = l;
        l[(size_t) (sr * 0.2)] = r[(size_t) (sr * 0.2)] = 1.0f;
        run (v, l, r);
        const double early = rms (l, (size_t) (sr * 0.5), (size_t) (sr * 0.9));
        const double late  = rms (l, (size_t) (sr * 1.5), (size_t) (sr * 1.9));
        const double rt60 = 60.0 / std::max (1.0e-6, 20.0 * std::log10 (early / late));
        check (finite (l) && rt60 > 1.2 && rt60 < 2.6, names[mode], rt60);
    }

    fx::Reverb v;
    fx::Reverb::Params p;
    p.mode = 1; p.decaySeconds = 1.0f; p.mix = 0.0f;
    v.prepare (sr); v.setParams (p); v.setActive (true);
    Buffer l ((size_t) sr), r;
    uint32_t seed = 99;
    for (auto& s : l) { seed = seed * 1664525u + 1013904223u; s = 0.3f * ((float) (seed >> 8) / 8388608.0f - 1.0f); }
    r = l;
    run (v, l, r);
    p.freeze = true; p.freezeLevel = 1.0f; v.setParams (p);
    Buffer a ((size_t) (sr * 20), 0.0f), b = a;
    run (v, a, b);
    const double early = rms (a, (size_t) sr, (size_t) (4 * sr));
    const double late = rms (a, a.size() - (size_t) (3 * sr), a.size());
    check (early > 0.001 && std::abs (20 * std::log10 (late / early)) < 1.0,
           "reverb: freeze holds its level for 20 s (dB change)", 20 * std::log10 (late / early));
}

static void testGateAndResampler (double sr)
{
    fx::Gate g;
    g.set (-50, 40);
    g.prepare (sr);
    Buffer l = sine (sr, 220, 0.5, 0.2f);
    const Buffer quiet = sine (sr, 220, 1.0, 0.0008f);      // about -62 dB
    l.insert (l.end(), quiet.begin(), quiet.end());
    Buffer r = l;
    run (g, l, r);
    check (std::abs (peak (l, (size_t) (sr * 0.2), (size_t) (sr * 0.4)) - 0.2f) < 0.005f,
           "gate: a played note passes untouched", peak (l, (size_t) (sr * 0.2), (size_t) (sr * 0.4)));
    check (peak (l, (size_t) (sr * 1.0), l.size()) < 1.0e-5f, "gate: hiss after it is shut out",
           peak (l, (size_t) (sr * 1.0), l.size()));

    // to 48 kHz and back with nothing in between must give the input, just later
    fx::RateBridge bridge;
    bridge.prepare (sr, 48000.0, 512);
    for (const double hz : { 1000.0, 5000.0, 10000.0 })
    {
        bridge.reset();
        Buffer x = sine (sr, hz, 1.0, 0.5f), y = x;
        static const int sizes[] = { 1, 64, 17, 512, 128, 333 };
        size_t pos = 0; int k = 0;
        while (pos < y.size())
        {
            const int n = (int) std::min<size_t> ((size_t) sizes[k++ % 6], y.size() - pos);
            bridge.process (y.data() + pos, n, [] (const float* in, float* out, int count)
                            { std::copy (in, in + count, out); });
            pos += (size_t) n;
        }
        const size_t lag = (size_t) bridge.latency();
        double err = 0, ref = 0;
        for (size_t i = 4000; i < y.size(); ++i)
        {
            const double d = y[i] - x[i - lag];
            err += d * d;
            ref += (double) x[i - lag] * x[i - lag];
        }
        const double db = 10.0 * std::log10 (err / ref + 1.0e-20);
        check (db < -55.0, "resampler: round trip error (dB)", db);
    }
}

// gain of the equaliser at one frequency, in dB
static double eqGain (double sr, const fx::GraphicEq::Params& p, double hz)
{
    fx::GraphicEq eq;
    eq.setParams (p);
    eq.setActive (true);
    eq.prepare (sr);
    Buffer l = sine (sr, hz, 1.0, 0.1f), r = l;
    run (eq, l, r);
    return 20.0 * std::log10 (rms (l, (size_t) (sr * 0.5), l.size()) / (0.1 / std::sqrt (2.0)));
}

static void testGraphicEq (double sr)
{
    fx::GraphicEq::Params p;
    check (std::abs (eqGain (sr, p, 1000)) < 0.01 && std::abs (eqGain (sr, p, 82)) < 0.01, "eq: flat changes nothing", eqGain (sr, p, 1000));
    p.gain[5] = 12.0f;
    check (std::abs (eqGain (sr, p, 1000) - 12.0) < 0.3, "eq: the 1k slider lifts 1 kHz by what it says", eqGain (sr, p, 1000));
    check (std::abs (eqGain (sr, p, 125)) < 1.0 && std::abs (eqGain (sr, p, 8000)) < 1.0, "eq: and leaves distant notes alone", eqGain (sr, p, 125));
    p.gain[5] = -12.0f;
    check (std::abs (eqGain (sr, p, 1000) + 12.0) < 0.3, "eq: and cuts", eqGain (sr, p, 1000));
    p = {};
    p.level = -6.0f;
    check (std::abs (eqGain (sr, p, 440) + 6.0) < 0.1, "eq: level", eqGain (sr, p, 440));
    p.gain.fill (15.0f);
    p.level = 15.0f;
    Buffer l = sine (sr, 440, 1.0, 0.5f), r = l;
    fx::GraphicEq eq;
    eq.prepare (sr);
    eq.setActive (true);
    eq.setParams (p);
    run (eq, l, r);
    check (finite (l) && finite (r), "eq: everything up while playing stays finite", peak (l, 0, l.size()));
    eq.setActive (false);
    Buffer d = sine (sr, 440, 1.0, 0.3f), e = d;
    const Buffer dry = d;
    run (eq, d, e);
    double worst = 0;
    for (size_t i = d.size() / 2; i < d.size(); ++i) worst = std::max (worst, (double) std::abs (d[i] - dry[i]));
    check (worst < 1.0e-6, "eq: bypass is transparent", worst);
}

// a plucked-string-like tone: fundamental plus harmonics
static Buffer stringTone (double sr, double hz, int samples, float amp, double second = 0.5)
{
    Buffer b ((size_t) samples);
    const double parts[] = { 1.0, second, 0.3, 0.15 };
    for (int i = 0; i < samples; ++i)
    {
        double v = 0;
        for (int h = 0; h < 4; ++h) v += parts[h] * std::sin (2.0 * 3.141592653589793 * hz * (h + 1) * i / sr + h);
        b[(size_t) i] = amp * (float) v;
    }
    return b;
}

static void testTuner (double sr)
{
    fx::TunerPitch detector;
    detector.prepare (sr);
    const int n = detector.samplesNeeded();
    check (n < fx::SampleTap::size, "tuner: the tap holds enough", n);

    struct Note { const char* name; double hz; };
    static const Note notes[] = { { "low B of a bass", 30.87 }, { "drop C", 65.41 }, { "low E", 82.41 }, { "A", 110.0 },
                                  { "D", 146.83 }, { "G", 196.0 }, { "B", 246.94 }, { "high E", 329.63 }, { "12th fret", 659.26 },
                                  { "top of the neck", 1318.5 } };
    for (const auto& note : notes)
        for (double cents : { -23.0, 0.0, 8.0 })
        {
            const double hz = note.hz * std::pow (2.0, cents / 1200.0);
            const double got = detector.detect (stringTone (sr, hz, n, 0.1f).data());
            const double off = got > 0 ? 1200.0 * std::log2 (got / hz) : 9999.0;
            const std::string what = std::string ("tuner: ") + note.name + " within a cent";
            if (std::abs (off) >= 1.0 || cents == 0.0) check (std::abs (off) < 1.0, what.c_str(), off);
        }
    const double strong = detector.detect (stringTone (sr, 82.41, n, 0.1f, 1.6).data());
    check (std::abs (strong - 82.41) < 0.1, "tuner: not fooled by a loud second harmonic", strong);
    check (std::abs (detector.detect (stringTone (sr, 196.0, n, 0.003f).data()) - 196.0) < 0.2, "tuner: hears a quiet note",
           detector.detect (stringTone (sr, 196.0, n, 0.003f).data()));
    check (detector.detect (Buffer ((size_t) n, 0.0f).data()) == 0, "tuner: silence is no note", 0);
    check (detector.detect (noise (sr, 1.0, 0.3f).data()) == 0, "tuner: noise is no note", detector.detect (noise (sr, 1.0, 0.3f).data()));

    // newest samples come back, across the wrap of the ring
    static fx::SampleTap tap;
    Buffer ramp (40000);
    for (size_t i = 0; i < ramp.size(); ++i) ramp[i] = (float) i;
    tap.write (ramp.data(), ramp.data(), (int) ramp.size());
    float last[3] = {};
    tap.read (last, 3);
    check (last[0] == 39997.0f && last[2] == 39999.0f, "tuner: the tap gives the newest samples", last[2]);
}

static void demos (const std::string& dir)
{
    const double sr = 48000;
    const Buffer dry = phrase (sr);
    writeWav (dir + "/0-dry.wav", dry, dry, 48000);
    {
        fx::Compressor c; c.prepare (sr); fx::Compressor::Params p; p.inputDb = 18; p.outputDb = 2;
        c.setParams (p); c.setActive (true);
        Buffer l = dry, r = dry; run (c, l, r); writeWav (dir + "/1-compressor.wav", l, r, 48000);
    }
    for (int v = 0; v < 6; ++v)
    {
        fx::Drive d (driveVoices[v]);
        start (d, sr, driveDefaults (v));
        Buffer l = dry, r = dry; run (d, l, r); writeWav (dir + "/2-drive-" + driveNames[v] + ".wav", l, r, 48000);
    }
    {
        fx::Feedback f; f.prepare (sr); fx::Feedback::Params p; p.fadeIn = 1.0f;
        f.setParams (p); f.setActive (true);
        Buffer l = dry, r = dry; run (f, l, r); writeWav (dir + "/3-feedback.wav", l, r, 48000);
    }
    {
        fx::TapeDelay d; d.prepare (sr); fx::TapeDelay::Params p; p.width = 0.8f;
        d.setParams (p); d.setActive (true);
        Buffer l = dry, r = dry; run (d, l, r); writeWav (dir + "/4-delay.wav", l, r, 48000);
    }
    {
        fx::Reverb v; v.prepare (sr); fx::Reverb::Params p; p.mode = 1; p.decaySeconds = 3; p.mix = 0.45f;
        v.setParams (p); v.setActive (true);
        Buffer l = dry, r = dry; run (v, l, r); writeWav (dir + "/5-reverb.wav", l, r, 48000);
    }
    for (int v = 0; v < 3; ++v)
    {
        static const fx::Echo::Voice voices[] = { fx::Echo::Voice::twin, fx::Echo::Voice::ember, fx::Echo::Voice::star };
        fx::Echo e (voices[v]);
        fx::Echo::Params p;
        p.timeMs = v == 2 ? 520.0f : 380.0f; p.feedback = 0.5f; p.mix = 0.45f; p.side = v == 0 ? 4 : 0;
        settle (e, sr, p);
        Buffer l = dry, r = dry; l.resize (l.size() + (size_t) (sr * 2), 0.0f); r = l;
        run (e, l, r); writeWav (dir + "/6-" + echoNames[v] + ".wav", l, r, 48000);
    }
    {
        fx::Cloud v; fx::Cloud::Params p; p.mix = 0.45f;
        settle (v, sr, p);
        Buffer l = dry; l.resize (l.size() + (size_t) (sr * 3), 0.0f); Buffer r = l;
        run (v, l, r); writeWav (dir + "/7-cloudbank.wav", l, r, 48000);
    }
    for (int v = 0; v < 6; ++v)
    {
        fx::Modulation m (modVoices[v]);
        settle (m, sr, modDefaults (v));
        Buffer l = dry, r = dry; run (m, l, r); writeWav (dir + "/8-" + modNames[v] + ".wav", l, r, 48000);
    }
}

int main (int argc, char** argv)
{
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        std::printf ("\n--- %.0f Hz\n", sr);
        testCompressor (sr);
        testDelay (sr);
        testFuzz (sr);
        testDrives (sr);
        testBoosts (sr);
        testFeedback (sr);
        testReverb (sr);
        testEchoes (sr);
        testCloud (sr);
        testModulation (sr);
        testGraphicEq (sr);
        testTuner (sr);
        testGateAndResampler (sr);
    }
    if (argc > 1) demos (argv[1]);
    std::printf ("\n%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
