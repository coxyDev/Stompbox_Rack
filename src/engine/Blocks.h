// Everything that can sit on the board: one Block per pedal, amp or cab.
#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>

#include "NAM/get_dsp.h"

#include "../dsp/Cloud.h"
#include "../dsp/Compressor.h"
#include "../dsp/Drive.h"
#include "../dsp/Echo.h"
#include "../dsp/Feedback.h"
#include "../dsp/Gate.h"
#include "../dsp/GraphicEq.h"
#include "../dsp/Modulation.h"
#include "../dsp/Resampler.h"
#include "../dsp/Reverb.h"
#include "../dsp/TapeDelay.h"

namespace rack
{
enum class Kind { knob, toggle, choice };
enum class FileKind { none, nam, ir };

struct Param
{
    const char* id;
    const char* name;
    Kind kind;
    float min, max, def;
    float centre = 0;               // 0 = linear, otherwise the mid-travel value
    const char* choices = "";       // "a|b|c"
    const char* unit = "";
};

struct TypeInfo
{
    const char* key;                // stored in presets, never rename
    const char* title;
    juce::uint32 colour;
    FileKind file;
    std::vector<Param> params;
    const char* tag = "";           // a few words about the sound
    const char* group = "";         // submenu in "Add pedal"

    int indexOf (const char* id) const
    {
        for (size_t i = 0; i < params.size(); ++i)
            if (juce::String (params[i].id) == id) return (int) i;
        return -1;
    }
};

inline const Param onSwitch { "on", "On", Kind::toggle, 0, 1, 1 };

inline const char* const lowGain = "Drive stage 1: low gain";
inline const char* const midGain = "Drive stage 2: overdrive";
inline const char* const boost   = "Drive stage 3: boost";
inline const char* const delays     = "Delays";
inline const char* const reverbs    = "Reverbs";
inline const char* const modulation = "Modulation";

// note values a delay or a modulation can lock to
inline const char* const noteNames = "1/1|1/2|1/4 dotted|1/4|1/8 dotted|1/4 triplet|1/8|1/8 triplet|1/16";
inline const char* const sweepNames = "4 bars|2 bars|1 bar|1/2|1/4 dotted|1/4|1/8 dotted|1/4 triplet|1/8|1/8 triplet|1/16";

inline const std::vector<TypeInfo>& types()
{
    static const std::vector<TypeInfo> all = {
        { "input", "Input", 0xff55595f, FileKind::none, {
            { "source", "Source", Kind::choice, 0, 2, 0, 0, "Input 1|Input 2|Stereo" },
            { "gain", "Gain", Kind::knob, -24, 24, 0, 0, "", "dB" } } },
        { "output", "Output", 0xff55595f, FileKind::none, {
            { "level", "Level", Kind::knob, -48, 12, 0, 0, "", "dB" } } },
        { "gate", "Gate", 0xff4b5563, FileKind::none, {
            onSwitch,
            { "threshold", "Threshold", Kind::knob, -90, -20, -60, 0, "", "dB" },
            { "release", "Release", Kind::knob, 10, 500, 80, 80, "", "ms" } } },
        { "compressor", "Compressor", 0xff2f6f9f, FileKind::none, {
            onSwitch,
            { "ratio", "Ratio", Kind::choice, 0, 4, 0, 0, "4:1|8:1|12:1|20:1|All" },
            { "input", "Input", Kind::knob, 0, 36, 12, 0, "", "dB" },
            { "output", "Output", Kind::knob, -18, 18, 0, 0, "", "dB" },
            { "attack", "Attack", Kind::knob, 1, 7, 4 },
            { "release", "Release", Kind::knob, 1, 7, 4 },
            { "mix", "Mix", Kind::knob, 0, 1, 1 } } },
        { "eq_graphic", "Skyline", 0xff3b4658, FileKind::none, {
            onSwitch,
            { "b31", "31", Kind::knob, -15, 15, 0, 0, "", "dB" },
            { "b62", "62", Kind::knob, -15, 15, 0, 0, "", "dB" },
            { "b125", "125", Kind::knob, -15, 15, 0, 0, "", "dB" },
            { "b250", "250", Kind::knob, -15, 15, 0, 0, "", "dB" },
            { "b500", "500", Kind::knob, -15, 15, 0, 0, "", "dB" },
            { "b1k", "1k", Kind::knob, -15, 15, 0, 0, "", "dB" },
            { "b2k", "2k", Kind::knob, -15, 15, 0, 0, "", "dB" },
            { "b4k", "4k", Kind::knob, -15, 15, 0, 0, "", "dB" },
            { "b8k", "8k", Kind::knob, -15, 15, 0, 0, "", "dB" },
            { "b16k", "16k", Kind::knob, -15, 15, 0, 0, "", "dB" },
            { "level", "Level", Kind::knob, -15, 15, 0, 0, "", "dB" } },
          "10-band graphic EQ" },
        { "od_clear", "Clearwater", 0xff24707d, FileKind::none, {
            onSwitch,
            { "gain", "Gain", Kind::knob, 0, 1, 0.4f },
            { "tone", "Treble", Kind::knob, 0, 1, 0.6f },
            { "bass", "Bass", Kind::knob, 0, 1, 0.6f },
            { "level", "Level", Kind::knob, -24, 18, 0, 0, "", "dB" },
            { "mode", "Clip", Kind::choice, 0, 2, 0, 0, "Open|Warm|Tight" } },
          "transparent", lowGain },
        { "od_blues", "Bluebird", 0xff3f4f93, FileKind::none, {
            onSwitch,
            { "gain", "Gain", Kind::knob, 0, 1, 0.5f },
            { "tone", "Tone", Kind::knob, 0, 1, 0.5f },
            { "level", "Level", Kind::knob, -24, 18, 0, 0, "", "dB" } },
          "open blues breakup", lowGain },
        { "od_gilded", "Gilded", 0xff98711f, FileKind::none, {
            onSwitch,
            { "gain", "Gain", Kind::knob, 0, 1, 0.4f },
            { "tone", "Treble", Kind::knob, 0, 1, 0.5f },
            { "level", "Level", Kind::knob, -24, 18, 0, 0, "", "dB" } },
          "clean blend, big output", lowGain },
        { "od_mid", "Greenline", 0xff47802b, FileKind::none, {
            onSwitch,
            { "gain", "Drive", Kind::knob, 0, 1, 0.5f },
            { "tone", "Tone", Kind::knob, 0, 1, 0.5f },
            { "level", "Level", Kind::knob, -24, 18, 0, 0, "", "dB" } },
          "mid hump", midGain },
        { "od_open", "Open Road", 0xffb2621c, FileKind::none, {
            onSwitch,
            { "gain", "Drive", Kind::knob, 0, 1, 0.5f },
            { "tone", "Spectrum", Kind::knob, 0, 1, 0.5f },
            { "level", "Level", Kind::knob, -24, 18, 0, 0, "", "dB" },
            { "switch", "Bass cut", Kind::toggle, 0, 1, 0 } },
          "full and natural", midGain },
        { "od_day", "Daybreak", 0xff9c415b, FileKind::none, {
            onSwitch,
            { "gain", "Drive", Kind::knob, 0, 1, 0.5f },
            { "tone", "Tone", Kind::knob, 0, 1, 0.5f },
            { "level", "Level", Kind::knob, -24, 18, 0, 0, "", "dB" },
            { "switch", "Hot", Kind::toggle, 0, 1, 0 } },
          "open, with a hot switch", midGain },
        { "boost_clean", "Clean Boost", 0xff676b73, FileKind::none, {
            onSwitch,
            { "level", "Boost", Kind::knob, 0, 24, 6, 0, "", "dB" },
            { "tone", "Tone", Kind::knob, -1, 1, 0 },
            { "lowcut", "Low cut", Kind::knob, 20, 400, 20, 100, "", "Hz" } },
          "louder, nothing else", boost },
        { "boost_treble", "Treble Boost", 0xff77392b, FileKind::none, {
            onSwitch,
            { "level", "Boost", Kind::knob, 0, 30, 12, 0, "", "dB" },
            { "range", "Range", Kind::choice, 0, 2, 0, 0, "Treble|Mid|Full" } },
          "cuts through", boost },
        { "boost_solo", "Solo Boost", 0xff8a2b2b, FileKind::none, {
            onSwitch,
            { "level", "Boost", Kind::knob, 0, 18, 6, 0, "", "dB" },
            { "mids", "Mids", Kind::knob, 0, 12, 5, 0, "", "dB" },
            { "focus", "Focus", Kind::knob, 400, 2500, 900, 1000, "", "Hz" },
            { "tone", "Tone", Kind::knob, -1, 1, 0 } },
          "pushes a solo forward", boost },
        { "feedback", "Feedback", 0xffab3f2b, FileKind::none, {
            onSwitch,
            { "hold", "Hold", Kind::toggle, 0, 1, 0 },
            { "harmonic", "Harmonic", Kind::choice, 0, 3, 2, 0, "Octave down|Unison|Octave up|Octave + 5th" },
            { "bloom", "Bloom", Kind::knob, 0.1f, 8, 1.5f, 1.5f, "", "s" },
            { "fade", "Fade", Kind::knob, 0.05f, 5, 0.6f, 0.8f, "", "s" },
            { "threshold", "Threshold", Kind::knob, -60, -12, -38, 0, "", "dB" },
            { "level", "Level", Kind::knob, 0, 1, 0.6f },
            { "dry", "Dry", Kind::knob, 0, 1, 0.6f } } },
        { "delay", "Tape Echo", 0xff2f7d5b, FileKind::none, {
            onSwitch,
            { "reverse", "Reverse", Kind::toggle, 0, 1, 0 },
            { "time", "Time", Kind::knob, 20, 2000, 380, 400, "", "ms" },
            { "feedback", "Feedback", Kind::knob, 0, 1, 0.4f },
            { "mix", "Mix", Kind::knob, 0, 1, 0.35f },
            { "drive", "Drive", Kind::knob, 0, 1, 0.2f },
            { "tone", "Tone", Kind::knob, -1, 1, 0 },
            { "flutter", "Flutter", Kind::knob, 0, 1, 0.2f },
            { "width", "Width", Kind::knob, 0, 1, 0 },
            { "pitch", "Pitch", Kind::knob, -12, 12, 0, 0, "", "st" },
            { "lowcut", "Low cut", Kind::knob, 20, 1000, 90, 150, "", "Hz" },
            { "highcut", "High cut", Kind::knob, 1000, 16000, 5500, 4500, "", "Hz" },
            { "sync", "Sync", Kind::toggle, 0, 1, 0 },
            { "division", "Note", Kind::choice, 0, 8, 3, 0, noteNames },
            { "bpm", "Tempo", Kind::knob, 40, 240, 120, 0, "", "BPM" } },
          "warm, wobbly repeats", delays },
        { "delay_twin", "Twin Lines", 0xff2b6f74, FileKind::none, {
            onSwitch,
            { "time", "Time", Kind::knob, 30, 2000, 420, 400, "", "ms" },
            { "feedback", "Feedback", Kind::knob, 0, 1, 0.35f },
            { "mix", "Mix", Kind::knob, 0, 1, 0.35f },
            { "side", "Right side", Kind::choice, 0, 4, 0, 0, "Right: same|Right: dotted|Right: triplet|Right: half|Ping-pong" },
            { "lowcut", "Low cut", Kind::knob, 20, 800, 120, 150, "", "Hz" },
            { "highcut", "High cut", Kind::knob, 1000, 16000, 6500, 4500, "", "Hz" },
            { "cross", "Cross", Kind::knob, 0, 1, 0 },
            { "mod", "Mod", Kind::knob, 0, 1, 0.15f },
            { "duck", "Duck", Kind::knob, 0, 1, 0 },
            { "sync", "Sync", Kind::toggle, 0, 1, 0 },
            { "division", "Note", Kind::choice, 0, 8, 3, 0, noteNames },
            { "bpm", "Tempo", Kind::knob, 40, 240, 120, 0, "", "BPM" } },
          "clean stereo, two times", delays },
        { "delay_ember", "Ember", 0xff8c4a22, FileKind::none, {
            onSwitch,
            { "time", "Time", Kind::knob, 30, 1200, 320, 300, "", "ms" },
            { "feedback", "Feedback", Kind::knob, 0, 1, 0.45f },
            { "mix", "Mix", Kind::knob, 0, 1, 0.4f },
            { "tone", "Tone", Kind::knob, 800, 5000, 2600, 2200, "", "Hz" },
            { "grit", "Grit", Kind::knob, 0, 1, 0.35f },
            { "mod", "Wobble", Kind::knob, 0, 1, 0.3f },
            { "speed", "Speed", Kind::knob, 0.2f, 6, 1.1f, 1.5f, "", "Hz" },
            { "sync", "Sync", Kind::toggle, 0, 1, 0 },
            { "division", "Note", Kind::choice, 0, 8, 4, 0, noteNames },
            { "bpm", "Tempo", Kind::knob, 40, 240, 120, 0, "", "BPM" } },
          "dark, analogue, can run away", delays },
        { "delay_star", "Stardust", 0xff39518c, FileKind::none, {
            onSwitch,
            { "time", "Time", Kind::knob, 100, 2000, 480, 500, "", "ms" },
            { "feedback", "Feedback", Kind::knob, 0, 1, 0.5f },
            { "mix", "Mix", Kind::knob, 0, 1, 0.4f },
            { "sparkle", "Sparkle", Kind::knob, 0, 1, 0.6f },
            { "interval", "Interval", Kind::choice, 0, 3, 0, 0, "Octave up|Two octaves|Fifth up|Octave down" },
            { "lowcut", "Low cut", Kind::knob, 20, 800, 180, 150, "", "Hz" },
            { "highcut", "High cut", Kind::knob, 1000, 16000, 7000, 4500, "", "Hz" },
            { "mod", "Mod", Kind::knob, 0, 1, 0.25f },
            { "sync", "Sync", Kind::toggle, 0, 1, 0 },
            { "division", "Note", Kind::choice, 0, 8, 3, 0, noteNames },
            { "bpm", "Tempo", Kind::knob, 40, 240, 120, 0, "", "BPM" } },
          "repeats that climb", delays },
        { "reverb", "Reverb", 0xff63498f, FileKind::ir, {
            onSwitch,
            { "freeze", "Freeze", Kind::toggle, 0, 1, 0 },
            { "mode", "Space", Kind::choice, 0, 3, 1, 0, "Room|Hall|Plate|Impulse" },
            { "predelay", "Pre-delay", Kind::knob, 0, 250, 20, 50, "", "ms" },
            { "decay", "Decay", Kind::knob, 0.3f, 15, 2.2f, 2.5f, "", "s" },
            { "tone", "Tone", Kind::knob, 1000, 16000, 6000, 5000, "", "Hz" },
            { "lowcut", "Low cut", Kind::knob, 20, 800, 120, 150, "", "Hz" },
            { "mix", "Mix", Kind::knob, 0, 1, 0.3f },
            { "freezelevel", "Freeze lvl", Kind::knob, 0, 1, 0.7f } },
          "room, hall, plate or impulse", reverbs },
        { "reverb_cloud", "Cloudbank", 0xff4a4f86, FileKind::none, {
            onSwitch,
            { "freeze", "Freeze", Kind::toggle, 0, 1, 0 },
            { "mix", "Mix", Kind::knob, 0, 1, 0.35f },
            { "decay", "Decay", Kind::knob, 0.8f, 25, 5, 5, "", "s" },
            { "shimmer", "Shimmer", Kind::knob, 0, 1, 0.25f },
            { "predelay", "Pre-delay", Kind::knob, 0, 250, 40, 50, "", "ms" },
            { "tone", "Tone", Kind::knob, 1000, 16000, 5500, 5000, "", "Hz" },
            { "lowcut", "Low cut", Kind::knob, 20, 800, 150, 150, "", "Hz" },
            { "mod", "Drift", Kind::knob, 0, 1, 0.5f } },
          "wide wash with shimmer", reverbs },
        { "mod_chorus", "Tidepool", 0xff1f7f8f, FileKind::none, {
            onSwitch,
            { "rate", "Rate", Kind::knob, 0.05f, 8, 0.8f, 1, "", "Hz" },
            { "depth", "Depth", Kind::knob, 0, 1, 0.5f },
            { "mix", "Level", Kind::knob, 0, 1, 0.5f },
            { "voice", "Voices", Kind::choice, 0, 2, 2, 0, "One voice|Three voices|Stereo" },
            { "sync", "Sync", Kind::toggle, 0, 1, 0 },
            { "division", "Note", Kind::choice, 0, 10, 2, 0, sweepNames },
            { "bpm", "Tempo", Kind::knob, 40, 240, 120, 0, "", "BPM" } },
          "chorus", modulation },
        { "mod_flanger", "Jetstream", 0xff7a7f8c, FileKind::none, {
            onSwitch,
            { "rate", "Rate", Kind::knob, 0.05f, 8, 0.25f, 0.8f, "", "Hz" },
            { "depth", "Depth", Kind::knob, 0, 1, 0.6f },
            { "manual", "Manual", Kind::knob, 0, 1, 0.5f },
            { "feedback", "Feedback", Kind::knob, -1, 1, -0.5f },
            { "mix", "Mix", Kind::knob, 0, 1, 0.8f },
            { "sync", "Sync", Kind::toggle, 0, 1, 0 },
            { "division", "Note", Kind::choice, 0, 10, 1, 0, sweepNames },
            { "bpm", "Tempo", Kind::knob, 40, 240, 120, 0, "", "BPM" } },
          "flanger", modulation },
        { "mod_phaser", "Whirlpool", 0xffc06a1a, FileKind::none, {
            onSwitch,
            { "rate", "Rate", Kind::knob, 0.05f, 10, 0.6f, 1.2f, "", "Hz" },
            { "depth", "Depth", Kind::knob, 0, 1, 0.7f },
            { "manual", "Manual", Kind::knob, 0, 1, 0.5f },
            { "feedback", "Resonance", Kind::knob, 0, 1, 0.45f },
            { "mix", "Mix", Kind::knob, 0, 1, 1 },
            { "sync", "Sync", Kind::toggle, 0, 1, 0 },
            { "division", "Note", Kind::choice, 0, 10, 2, 0, sweepNames },
            { "bpm", "Tempo", Kind::knob, 40, 240, 120, 0, "", "BPM" } },
          "two-notch phaser", modulation },
        { "mod_vibe", "Lantern", 0xff6d3b73, FileKind::none, {
            onSwitch,
            { "rate", "Rate", Kind::knob, 0.3f, 10, 2.2f, 2.5f, "", "Hz" },
            { "depth", "Depth", Kind::knob, 0, 1, 0.65f },
            { "mix", "Blend", Kind::knob, 0, 1, 0.5f },
            { "sync", "Sync", Kind::toggle, 0, 1, 0 },
            { "division", "Note", Kind::choice, 0, 10, 5, 0, sweepNames },
            { "bpm", "Tempo", Kind::knob, 40, 240, 120, 0, "", "BPM" } },
          "throbbing vibe", modulation },
        { "mod_trem", "Shiver", 0xff9a3b32, FileKind::none, {
            onSwitch,
            { "rate", "Rate", Kind::knob, 0.5f, 15, 4.5f, 4, "", "Hz" },
            { "depth", "Depth", Kind::knob, 0, 1, 0.6f },
            { "shape", "Shape", Kind::knob, 0, 1, 0.2f },
            { "spread", "Spread", Kind::knob, 0, 1, 0 },
            { "sync", "Sync", Kind::toggle, 0, 1, 0 },
            { "division", "Note", Kind::choice, 0, 10, 8, 0, sweepNames },
            { "bpm", "Tempo", Kind::knob, 40, 240, 120, 0, "", "BPM" } },
          "tremolo", modulation },
        { "mod_double", "Double Take", 0xff3d6b45, FileKind::none, {
            onSwitch,
            { "spread", "Spread", Kind::knob, 5, 35, 14, 0, "", "ms" },
            { "drift", "Drift", Kind::knob, 0, 1, 0.5f },
            { "mix", "Mix", Kind::knob, 0, 1, 1 } },
          "widens to two players", modulation },
        { "amp", "Amp", 0xff1d1c1b, FileKind::nam, {
            onSwitch,
            { "match", "Match", Kind::toggle, 0, 1, 1 },
            { "input", "Gain", Kind::knob, -24, 24, 0, 0, "", "dB" },
            { "bass", "Bass", Kind::knob, 0, 10, 5 },
            { "middle", "Middle", Kind::knob, 0, 10, 5 },
            { "treble", "Treble", Kind::knob, 0, 10, 5 },
            { "output", "Volume", Kind::knob, -30, 18, 0, 0, "", "dB" } } },
        { "cab", "Cab", 0xff2b2724, FileKind::ir, {
            onSwitch,
            { "lowcut", "Low cut", Kind::knob, 20, 500, 60, 100, "", "Hz" },
            { "highcut", "High cut", Kind::knob, 2000, 20000, 12000, 7000, "", "Hz" },
            { "level", "Level", Kind::knob, -24, 24, 0, 0, "", "dB" },
            { "mix", "Mix", Kind::knob, 0, 1, 1 } } },
    };
    return all;
}

// A knob's travel, shared by the screen and MIDI.
inline juce::NormalisableRange<double> rangeOf (const Param& p)
{
    juce::NormalisableRange<double> range (p.min, p.max, juce::String (p.id) == "pitch" ? 1.0 : 0.0);
    if (p.centre != 0.0f) range.setSkewForCentre (p.centre);
    return range;
}

inline const TypeInfo* findType (const juce::String& key)
{
    for (const auto& t : types())
        if (key == t.key) return &t;
    return nullptr;
}

// ---------------------------------------------------------------------------

class Block
{
public:
    explicit Block (const TypeInfo& t) : info (t), values (new std::atomic<float>[t.params.size()])
    {
        for (size_t i = 0; i < t.params.size(); ++i) values[i] = t.params[i].def;
    }
    virtual ~Block() = default;

    const TypeInfo& info;

    float get (const char* id) const
    {
        const int i = info.indexOf (id);
        jassert (i >= 0);
        return i < 0 ? 0.0f : values[(size_t) i].load();
    }

    void set (const char* id, float v)
    {
        const int i = info.indexOf (id);
        if (i < 0 || ! std::isfinite (v)) return;
        const auto& p = info.params[(size_t) i];
        values[(size_t) i] = juce::jlimit (p.min, p.max, v);
    }

    float at (int i) const          { return values[(size_t) i].load (std::memory_order_relaxed); }
    std::atomic<float>& raw (int i) { return values[(size_t) i]; }

    // prepare and load run off the audio thread
    virtual void prepare (double sampleRate, int maxBlock) = 0;
    virtual void reset() = 0;
    virtual void process (float* left, float* right, int n) = 0;
    virtual int latency() const     { return 0; }
    // the host's tempo, or 0 when it has none
    virtual void setTempo (double)  {}

    // Returns an empty string on success, otherwise why it failed.
    virtual juce::String load (const juce::File&)   { return "This pedal takes no file"; }
    virtual void unload()           { file = juce::File(); }
    virtual bool isLoaded() const   { return false; }
    juce::File getFile() const      { return file; }
    // a preset may point at a file that has moved; keep the path anyway
    void rememberFile (const juce::File& f)         { file = f; }

protected:
    juce::File file;

private:
    std::unique_ptr<std::atomic<float>[]> values;     // one per entry in info.params
};

// ---- pedals ----------------------------------------------------------------

class InputBlock final : public Block
{
public:
    using Block::Block;
    void prepare (double sr, int) override  { gain.prepare (sr); gain.set (fx::dbToGain (at (1))); gain.snap(); }
    void reset() override                   {}
    void process (float* l, float* r, int n) override
    {
        const int source = (int) at (0);
        gain.set (fx::dbToGain (at (1)));
        for (int i = 0; i < n; ++i)
        {
            const float g = gain.next();
            const float a = source == 1 ? r[i] : l[i];
            const float b = source == 2 ? r[i] : a;
            l[i] = a * g;
            r[i] = b * g;
        }
    }
private:
    fx::Smoothed gain;
};

class OutputBlock final : public Block
{
public:
    using Block::Block;
    void prepare (double sr, int) override  { gain.prepare (sr); gain.set (fx::dbToGain (at (0))); gain.snap(); }
    void reset() override                   {}
    void process (float* l, float* r, int n) override
    {
        gain.set (fx::dbToGain (at (0)));
        for (int i = 0; i < n; ++i)
        {
            const float g = gain.next();
            l[i] *= g;
            r[i] *= g;
        }
    }
private:
    fx::Smoothed gain;
};

class GateBlock final : public Block
{
public:
    using Block::Block;
    void prepare (double sr, int) override  { gate.prepare (sr); }
    void reset() override                   { gate.reset(); }
    void process (float* l, float* r, int n) override
    {
        if (at (0) < 0.5f) return;
        gate.set (at (1), at (2));
        gate.process (l, r, n);
    }
private:
    fx::Gate gate;
};

class CompressorBlock final : public Block
{
public:
    using Block::Block;
    void prepare (double sr, int) override  { update(); dsp.prepare (sr); update(); }
    void reset() override                   { dsp.reset(); }
    void process (float* l, float* r, int n) override  { update(); dsp.process (l, r, n); }
private:
    void update()
    {
        dsp.setParams ({ at (2), at (3), at (4), at (5), (int) at (1), at (6) });
        dsp.setActive (at (0) > 0.5f);
    }
    fx::Compressor dsp;
};

class DriveBlock final : public Block
{
public:
    DriveBlock (const TypeInfo& t, fx::Drive::Voice voice)
        : Block (t), dsp (voice), gain (t.indexOf ("gain")), tone (t.indexOf ("tone")), bass (t.indexOf ("bass")),
          level (t.indexOf ("level")), mode (t.indexOf ("mode")), toggle (t.indexOf ("switch"))
    {}
    void prepare (double sr, int) override  { update(); dsp.prepare (sr); update(); }
    void reset() override                   { dsp.reset(); }
    void process (float* l, float* r, int n) override  { update(); dsp.process (l, r, n); }
    int latency() const override            { return fx::Drive::kLatency; }
private:
    float value (int i, float otherwise) const  { return i >= 0 ? at (i) : otherwise; }
    void update()
    {
        dsp.setParams ({ at (gain), at (tone), value (bass, 0.6f), at (level), (int) value (mode, 0), value (toggle, 0) > 0.5f });
        dsp.setActive (at (0) > 0.5f);
    }
    fx::Drive dsp;
    const int gain, tone, bass, level, mode, toggle;
};

class BoostBlock final : public Block
{
public:
    BoostBlock (const TypeInfo& t, fx::Boost::Voice voice)
        : Block (t), dsp (voice), level (t.indexOf ("level")), tone (t.indexOf ("tone")), lowCut (t.indexOf ("lowcut")),
          range (t.indexOf ("range")), mids (t.indexOf ("mids")), focus (t.indexOf ("focus"))
    {}
    void prepare (double sr, int) override  { update(); dsp.prepare (sr); update(); }
    void reset() override                   { dsp.reset(); }
    void process (float* l, float* r, int n) override  { update(); dsp.process (l, r, n); }
private:
    float value (int i, float otherwise) const  { return i >= 0 ? at (i) : otherwise; }
    void update()
    {
        dsp.setParams ({ at (level), value (tone, 0), value (lowCut, 20), (int) value (range, 0),
                         value (mids, 0), value (focus, 900) });
        dsp.setActive (at (0) > 0.5f);
    }
    fx::Boost dsp;
    const int level, tone, lowCut, range, mids, focus;
};

class FeedbackBlock final : public Block
{
public:
    using Block::Block;
    void prepare (double sr, int) override  { update(); dsp.prepare (sr); update(); }
    void reset() override                   { dsp.reset(); }
    void process (float* l, float* r, int n) override  { update(); dsp.process (l, r, n); }
private:
    void update()
    {
        dsp.setParams ({ (int) at (2), at (3), at (4), at (5), at (6), at (7), at (1) > 0.5f });
        dsp.setActive (at (0) > 0.5f);
    }
    fx::Feedback dsp;
};

// A pedal whose time or speed can follow a tempo. Needs "sync", "division" and "bpm".
class TempoBlock : public Block
{
public:
    explicit TempoBlock (const TypeInfo& t)
        : Block (t), syncAt (t.indexOf ("sync")), divisionAt (t.indexOf ("division")), bpmAt (t.indexOf ("bpm"))
    {}

    void setTempo (double bpm) override     { hostBpm = bpm; }

    bool synced() const                     { return at (syncAt) > 0.5f; }
    bool followsHost() const                { return hostBpm.load() > 0; }
    double tempo() const                    { const double h = hostBpm; return h > 0 ? h : (double) at (bpmAt); }
    int division() const                    { return (int) at (divisionAt); }

    virtual const char* freeParam() const = 0;      // the knob that Sync takes over
    virtual juce::String readout() const = 0;       // "375 ms", "1.25 Hz"

private:
    const int syncAt, divisionAt, bpmAt;
    std::atomic<double> hostBpm { 0.0 };
};

class DelayBlock final : public TempoBlock
{
public:
    using TempoBlock::TempoBlock;
    void prepare (double sr, int) override  { update(); dsp.prepare (sr); update(); }
    void reset() override                   { dsp.reset(); }
    void process (float* l, float* r, int n) override  { update(); dsp.process (l, r, n); }

    const char* freeParam() const override  { return "time"; }
    juce::String readout() const override   { return juce::String (juce::roundToInt (timeMs())) + " ms"; }
    float timeMs() const                    { return synced() ? noteMs (tempo(), division()) : at (2); }

    // Length of a note at a tempo. Halved until it fits the two-second tape.
    static float noteMs (double bpm, int division)
    {
        static constexpr double beats[] = { 4.0, 2.0, 1.5, 1.0, 0.75, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25 };
        double ms = 60000.0 / juce::jlimit (20.0, 400.0, bpm) * beats[juce::jlimit (0, 8, division)];
        while (ms > fx::TapeDelay::kMaxSeconds * 1000.0) ms *= 0.5;
        return (float) ms;
    }

private:
    void update()
    {
        dsp.setParams ({ timeMs(), at (3), at (5), at (6), at (7), at (8), at (10), at (11),
                         (int) std::lround (at (9)), at (1) > 0.5f, at (4) });
        dsp.setActive (at (0) > 0.5f);
    }
    fx::TapeDelay dsp;
};

// The other delays: one engine, three voicings.
class EchoBlock final : public TempoBlock
{
public:
    EchoBlock (const TypeInfo& t, fx::Echo::Voice voice)
        : TempoBlock (t), dsp (voice), time (t.indexOf ("time")), feedback (t.indexOf ("feedback")), mix (t.indexOf ("mix")),
          lowCut (t.indexOf ("lowcut")), highCut (t.indexOf ("highcut")), tone (t.indexOf ("tone")), grit (t.indexOf ("grit")),
          mod (t.indexOf ("mod")), speed (t.indexOf ("speed")), cross (t.indexOf ("cross")), duck (t.indexOf ("duck")),
          sparkle (t.indexOf ("sparkle")), side (t.indexOf ("side")), interval (t.indexOf ("interval"))
    {}
    void prepare (double sr, int) override  { update(); dsp.prepare (sr); update(); }
    void reset() override                   { dsp.reset(); }
    void process (float* l, float* r, int n) override  { update(); dsp.process (l, r, n); }

    const char* freeParam() const override  { return "time"; }
    juce::String readout() const override   { return juce::String (juce::roundToInt (timeMs())) + " ms"; }
    float timeMs() const                    { return synced() ? DelayBlock::noteMs (tempo(), division()) : at (time); }

private:
    float value (int i, float otherwise) const  { return i >= 0 ? at (i) : otherwise; }
    void update()
    {
        dsp.setParams ({ timeMs(), at (feedback), at (mix), value (lowCut, 120), value (highCut, 6000), value (tone, 2600),
                         value (grit, 0), value (mod, 0), value (speed, 1.1f), value (cross, 0), value (duck, 0),
                         value (sparkle, 0), (int) value (side, 0), (int) value (interval, 0) });
        dsp.setActive (at (0) > 0.5f);
    }
    fx::Echo dsp;
    const int time, feedback, mix, lowCut, highCut, tone, grit, mod, speed, cross, duck, sparkle, side, interval;
};

class CloudBlock final : public Block
{
public:
    using Block::Block;
    void prepare (double sr, int) override  { update(); dsp.prepare (sr); update(); }
    void reset() override                   { dsp.reset(); }
    void process (float* l, float* r, int n) override  { update(); dsp.process (l, r, n); }
private:
    void update()
    {
        const bool on = at (0) > 0.5f;
        dsp.setParams ({ at (3), at (5), at (6), at (7), at (8), at (4), at (2), at (1) > 0.5f && on });
        dsp.setActive (on);
    }
    fx::Cloud dsp;
};

// Chorus, flanger, phaser, vibe and tremolo.
class SweepBlock final : public TempoBlock
{
public:
    SweepBlock (const TypeInfo& t, fx::Modulation::Voice voice)
        : TempoBlock (t), dsp (voice), rate (t.indexOf ("rate")), depth (t.indexOf ("depth")), manual (t.indexOf ("manual")),
          feedback (t.indexOf ("feedback")), mix (t.indexOf ("mix")), shape (t.indexOf ("shape")),
          spread (t.indexOf ("spread")), mode (t.indexOf ("voice"))
    {}
    void prepare (double sr, int) override  { update(); dsp.prepare (sr); update(); }
    void reset() override                   { dsp.reset(); }
    void process (float* l, float* r, int n) override  { update(); dsp.process (l, r, n); }

    const char* freeParam() const override  { return "rate"; }
    juce::String readout() const override   { return juce::String (rateHz(), 2) + " Hz"; }
    float rateHz() const                    { return synced() ? noteHz (tempo(), division()) : at (rate); }

    // one sweep per note
    static float noteHz (double bpm, int division)
    {
        static constexpr double beats[] = { 16.0, 8.0, 4.0, 2.0, 1.5, 1.0, 0.75, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25 };
        return (float) (juce::jlimit (20.0, 400.0, bpm) / 60.0 / beats[juce::jlimit (0, 10, division)]);
    }

private:
    float value (int i, float otherwise) const  { return i >= 0 ? at (i) : otherwise; }
    void update()
    {
        dsp.setParams ({ rateHz(), at (depth), value (manual, 0.5f), value (feedback, 0), value (mix, 0.5f),
                         value (shape, 0), value (spread, 0), 14.0f, 0.0f, (int) value (mode, 0) });
        dsp.setActive (at (0) > 0.5f);
    }
    fx::Modulation dsp;
    const int rate, depth, manual, feedback, mix, shape, spread, mode;
};

class DoublerBlock final : public Block
{
public:
    using Block::Block;
    void prepare (double sr, int) override  { update(); dsp.prepare (sr); update(); }
    void reset() override                   { dsp.reset(); }
    void process (float* l, float* r, int n) override  { update(); dsp.process (l, r, n); }
private:
    void update()
    {
        fx::Modulation::Params p;
        p.spreadMs = at (1);
        p.drift = at (2);
        p.mix = at (3);
        dsp.setParams (p);
        dsp.setActive (at (0) > 0.5f);
    }
    fx::Modulation dsp { fx::Modulation::Voice::doubler };
};

// ---- impulse responses -----------------------------------------------------

// Holds a convolution that can be swapped while audio is running.
class Impulse
{
public:
    void prepare (double sampleRate, int blockSize, const juce::File& file)
    {
        sr = sampleRate;
        maxBlock = blockSize;
        buffer.setSize (2, maxBlock);
        swap (file.existsAsFile() ? build (file) : nullptr);
    }

    juce::String load (const juce::File& file)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        if (reader == nullptr || reader->lengthInSamples < 1)
            return "Could not read that audio file";
        if (reader->lengthInSamples > reader->sampleRate * 30.0)
            return "Impulse responses are limited to 30 seconds";
        reader.reset();
        if (sr > 0) swap (build (file));
        return {};
    }

    void clear()            { swap (nullptr); }
    void reset()            { const juce::SpinLock::ScopedLockType l (lock); if (conv) conv->reset(); }

    // Convolves (l, r) scaled by 'scale' into the internal buffer. False if nothing is loaded.
    bool process (const float* l, const float* r, float scale, int n)
    {
        const juce::SpinLock::ScopedTryLockType guard (lock);
        if (! guard.isLocked() || conv == nullptr) return false;
        buffer.copyFrom (0, 0, l, n);
        buffer.copyFrom (1, 0, r, n);
        buffer.applyGain (0, n, scale);
        auto block = juce::dsp::AudioBlock<float> (buffer).getSubBlock (0, (size_t) n);
        conv->process (juce::dsp::ProcessContextReplacing<float> (block));
        return true;
    }

    float* wet (int channel)    { return buffer.getWritePointer (channel); }
    int blockSize() const       { return maxBlock; }

private:
    std::unique_ptr<juce::dsp::Convolution> build (const juce::File& file)
    {
        auto c = std::make_unique<juce::dsp::Convolution> (juce::dsp::Convolution::NonUniform { 1024 }, *queue);
        c->loadImpulseResponse (file, juce::dsp::Convolution::Stereo::yes, juce::dsp::Convolution::Trim::yes, 0,
                                juce::dsp::Convolution::Normalise::yes);
        c->prepare ({ sr, (juce::uint32) maxBlock, 2 });    // finishes the load before returning
        return c;
    }

    void swap (std::unique_ptr<juce::dsp::Convolution> next)
    {
        { const juce::SpinLock::ScopedLockType l (lock); std::swap (conv, next); }
        // 'next' now holds the old one and is destroyed here, outside the lock
    }

    juce::SharedResourcePointer<juce::dsp::ConvolutionMessageQueue> queue;
    std::unique_ptr<juce::dsp::Convolution> conv;
    juce::SpinLock lock;
    juce::AudioBuffer<float> buffer;
    double sr = 0;
    int maxBlock = 512;
};

class ReverbBlock final : public Block
{
public:
    using Block::Block;

    void prepare (double sampleRate, int maxBlock) override
    {
        sr = sampleRate;
        update();
        dsp.prepare (sr);
        update();
        for (auto& p : preDelay) p.prepare ((size_t) (sr * 0.3));
        impulse.prepare (sr, maxBlock, file);
        loaded = file.existsAsFile();
    }

    void reset() override
    {
        dsp.reset();
        impulse.reset();
        for (auto& p : preDelay) p.reset();
    }

    juce::String load (const juce::File& f) override
    {
        auto error = impulse.load (f);
        if (error.isEmpty()) { file = f; loaded = true; }
        return error;
    }
    void unload() override          { loaded = false; impulse.clear(); Block::unload(); }
    bool isLoaded() const override  { return loaded; }

    void process (float* l, float* r, int n) override
    {
        update();
        // "Impulse" without a file falls back to the plate
        if ((int) at (2) != 3 || ! loaded) { dsp.process (l, r, n); return; }

        const float input = at (0) > 0.5f ? 1.0f : 0.0f;
        const float delay = at (3) * 0.001f * (float) sr;
        for (int start = 0; start < n; start += impulse.blockSize())
        {
            const int count = std::min (impulse.blockSize(), n - start);
            float* io[2] = { l + start, r + start };
            float* delayed[2] = { impulse.wet (0), impulse.wet (1) };
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < count; ++i)
                {
                    preDelay[c].push (io[c][i] * input);
                    delayed[c][i] = delay < 2.0f ? io[c][i] * input : preDelay[c].read (delay);
                }
            if (impulse.process (delayed[0], delayed[1], 1.0f, count))
                dsp.process (io[0], io[1], count, impulse.wet (0), impulse.wet (1));
            else
                dsp.process (io[0], io[1], count);
        }
    }

private:
    void update()
    {
        dsp.setParams ({ (int) at (2), at (3), at (4), at (5), at (6),
                         at (1) > 0.5f && at (0) > 0.5f, at (8), at (7) });
        dsp.setActive (at (0) > 0.5f);
    }

    fx::Reverb dsp;
    Impulse impulse;
    fx::DelayLine preDelay[2];
    std::atomic<bool> loaded { false };
    double sr = 48000.0;
};

class CabBlock final : public Block
{
public:
    using Block::Block;

    void prepare (double sampleRate, int maxBlock) override
    {
        sr = sampleRate;
        level.prepare (sr);
        level.set (fx::dbToGain (at (3)));
        level.snap();
        impulse.prepare (sr, maxBlock, file);
        loaded = file.existsAsFile();
        reset();
    }

    void reset() override
    {
        impulse.reset();
        for (auto& f : lowCut) f.reset();
        for (auto& f : highCut) f.reset();
    }

    juce::String load (const juce::File& f) override
    {
        auto error = impulse.load (f);
        if (error.isEmpty()) { file = f; loaded = true; }
        return error;
    }
    void unload() override          { loaded = false; impulse.clear(); Block::unload(); }
    bool isLoaded() const override  { return loaded; }

    void process (float* l, float* r, int n) override
    {
        if (at (0) < 0.5f || ! loaded) return;
        for (auto& f : lowCut) f.highpass (sr, at (1), 0.707);
        for (auto& f : highCut) f.lowpass (sr, at (2), 0.707);
        level.set (fx::dbToGain (at (3)));
        const float mix = at (4);
        for (int start = 0; start < n; start += impulse.blockSize())
        {
            const int count = std::min (impulse.blockSize(), n - start);
            float* io[2] = { l + start, r + start };
            if (! impulse.process (io[0], io[1], 1.0f, count)) continue;
            for (int i = 0; i < count; ++i)
            {
                const float g = level.next();
                for (int c = 0; c < 2; ++c)
                {
                    const float wet = highCut[c].process (lowCut[c].process (impulse.wet (c)[i])) * g;
                    io[c][i] += mix * (wet - io[c][i]);
                }
            }
        }
    }

private:
    Impulse impulse;
    fx::Biquad lowCut[2], highCut[2];
    fx::Smoothed level;
    std::atomic<bool> loaded { false };
    double sr = 48000.0;
};

// ---- Neural Amp Modeler ----------------------------------------------------

class AmpBlock final : public Block
{
public:
    using Block::Block;

    void prepare (double sampleRate, int blockSize) override
    {
        sr = sampleRate;
        maxBlock = blockSize;
        mono.assign ((size_t) maxBlock, 0.0f);
        for (auto* s : { &inGain, &outGain }) s->prepare (sr);
        dry.prepare (0);
        swap (nullptr);
        if (file.existsAsFile())
        {
            juce::String error;
            if (auto model = build (file, error)) swap (std::move (model));
        }
        reset();
    }

    void reset() override
    {
        const juce::SpinLock::ScopedLockType l (lock);
        if (current != nullptr) { current->bridge.reset(); current->dry.reset(); }
        for (auto* f : { &bass, &middle, &treble }) f->reset();
        dc.reset();
    }

    juce::String load (const juce::File& f) override
    {
        juce::String error;
        auto model = build (f, error);
        if (model == nullptr) return error;
        file = f;
        swap (std::move (model));
        return {};
    }
    void unload() override          { swap (nullptr); Block::unload(); }
    bool isLoaded() const override  { return loadedLatency >= 0; }
    int latency() const override    { return std::max (0, loadedLatency.load()); }

    void process (float* l, float* r, int n) override
    {
        const juce::SpinLock::ScopedTryLockType guard (lock);
        if (! guard.isLocked() || current == nullptr) return;
        auto& m = *current;

        const bool on = at (0) > 0.5f;
        inGain.set (fx::dbToGain (at (2)));
        const float match = at (1) > 0.5f ? m.matchGain : 1.0f;
        outGain.set (fx::dbToGain (at (6)) * match);
        bass.shelf (sr, 150.0, (at (3) - 5.0f) * 2.4f, false);
        middle.peak (sr, 650.0, 0.7, (at (4) - 5.0f) * 1.8f);
        treble.shelf (sr, 3200.0, (at (5) - 5.0f) * 2.4f, true);
        dc.setCutoff (12.0f, sr);

        for (int start = 0; start < n; start += maxBlock)
        {
            const int count = std::min (maxBlock, n - start);
            float* const a = l + start;
            float* const b = r + start;
            if (! on)
            {
                // keep the same delay when bypassed, so parallel paths stay aligned
                for (int i = 0; i < count; ++i)
                {
                    a[i] = m.dry.process (a[i]);
                    b[i] = m.dryRight.process (b[i]);
                }
                continue;
            }
            for (int i = 0; i < count; ++i)
            {
                const float x = 0.5f * (a[i] + b[i]);
                m.dry.process (a[i]); m.dryRight.process (b[i]);
                mono[(size_t) i] = x * inGain.next();
            }
            m.bridge.process (mono.data(), count, [&m] (const float* in, float* out, int samples)
            {
                NAM_SAMPLE* ins[1] = { const_cast<float*> (in) };
                NAM_SAMPLE* outs[1] = { out };
                m.dsp->process (ins, outs, samples);
            });
            for (int i = 0; i < count; ++i)
            {
                float y = treble.process (middle.process (bass.process (mono[(size_t) i])));
                y = dc.hp (y) * outGain.next();
                a[i] = b[i] = std::isfinite (y) ? y : 0.0f;
            }
        }
    }

private:
    struct Model
    {
        std::unique_ptr<nam::DSP> dsp;
        fx::RateBridge bridge;
        fx::FixedDelay dry, dryRight;
        float matchGain = 1.0f;
    };

    std::unique_ptr<Model> build (const juce::File& f, juce::String& error) const
    {
        try
        {
            auto model = std::make_unique<Model>();
            model->dsp = nam::get_dsp (std::filesystem::path (f.getFullPathName().toWideCharPointer()));
            if (model->dsp == nullptr) { error = "Not a NAM model"; return nullptr; }
            if (model->dsp->NumInputChannels() != 1 || model->dsp->NumOutputChannels() != 1)
            {
                error = "Only mono models are supported";
                return nullptr;
            }
            const double rate = sr > 0 ? sr : 48000.0;
            double modelRate = model->dsp->GetExpectedSampleRate();
            if (modelRate <= 0) modelRate = 48000.0;
            model->bridge.prepare (rate, modelRate, std::max (16, maxBlock));
            model->dsp->Reset (modelRate, model->bridge.innerBlock());
            model->dry.prepare (model->bridge.latency());
            model->dryRight.prepare (model->bridge.latency());
            // bring captures of different loudness to a similar level
            if (model->dsp->HasLoudness())
                model->matchGain = fx::dbToGain (juce::jlimit (-24.0f, 24.0f, -18.0f - (float) model->dsp->GetLoudness()));
            return model;
        }
        catch (const std::exception& e)
        {
            error = juce::String ("Could not load model: ") + e.what();
            return nullptr;
        }
    }

    void swap (std::unique_ptr<Model> next)
    {
        const int lag = next != nullptr ? next->bridge.latency() : -1;
        { const juce::SpinLock::ScopedLockType l (lock); std::swap (current, next); }
        loadedLatency = lag;
    }

    std::unique_ptr<Model> current;
    juce::SpinLock lock;
    std::atomic<int> loadedLatency { -1 };
    std::vector<float> mono;
    fx::Smoothed inGain, outGain;
    fx::Biquad bass, middle, treble;
    fx::OnePole dc;
    fx::FixedDelay dry;
    double sr = 0;
    int maxBlock = 512;
};

class EqBlock final : public Block
{
public:
    using Block::Block;
    void prepare (double sr, int) override  { update(); dsp.prepare (sr); update(); }
    void reset() override                   { dsp.reset(); }
    void process (float* l, float* r, int n) override  { update(); dsp.process (l, r, n); }
private:
    void update()
    {
        fx::GraphicEq::Params p;
        for (int band = 0; band < fx::GraphicEq::bands; ++band) p.gain[(size_t) band] = at (1 + band);
        p.level = at (1 + fx::GraphicEq::bands);
        dsp.setParams (p);
        dsp.setActive (at (0) > 0.5f);
    }
    fx::GraphicEq dsp;
};

inline std::shared_ptr<Block> makeBlock (const TypeInfo& t)
{
    const juce::String key (t.key);
    if (key == "input")      return std::make_shared<InputBlock> (t);
    if (key == "output")     return std::make_shared<OutputBlock> (t);
    if (key == "gate")       return std::make_shared<GateBlock> (t);
    if (key == "compressor") return std::make_shared<CompressorBlock> (t);
    if (key == "eq_graphic") return std::make_shared<EqBlock> (t);
    if (key == "od_clear")   return std::make_shared<DriveBlock> (t, fx::Drive::Voice::clear);
    if (key == "od_blues")   return std::make_shared<DriveBlock> (t, fx::Drive::Voice::blues);
    if (key == "od_gilded")  return std::make_shared<DriveBlock> (t, fx::Drive::Voice::gilded);
    if (key == "od_mid")     return std::make_shared<DriveBlock> (t, fx::Drive::Voice::mid);
    if (key == "od_open")    return std::make_shared<DriveBlock> (t, fx::Drive::Voice::open);
    if (key == "od_day")     return std::make_shared<DriveBlock> (t, fx::Drive::Voice::day);
    if (key == "boost_clean")  return std::make_shared<BoostBlock> (t, fx::Boost::Voice::clean);
    if (key == "boost_treble") return std::make_shared<BoostBlock> (t, fx::Boost::Voice::treble);
    if (key == "boost_solo")   return std::make_shared<BoostBlock> (t, fx::Boost::Voice::solo);
    if (key == "feedback")   return std::make_shared<FeedbackBlock> (t);
    if (key == "delay")      return std::make_shared<DelayBlock> (t);
    if (key == "delay_twin")  return std::make_shared<EchoBlock> (t, fx::Echo::Voice::twin);
    if (key == "delay_ember") return std::make_shared<EchoBlock> (t, fx::Echo::Voice::ember);
    if (key == "delay_star")  return std::make_shared<EchoBlock> (t, fx::Echo::Voice::star);
    if (key == "reverb")     return std::make_shared<ReverbBlock> (t);
    if (key == "reverb_cloud") return std::make_shared<CloudBlock> (t);
    if (key == "mod_chorus")  return std::make_shared<SweepBlock> (t, fx::Modulation::Voice::chorus);
    if (key == "mod_flanger") return std::make_shared<SweepBlock> (t, fx::Modulation::Voice::flanger);
    if (key == "mod_phaser")  return std::make_shared<SweepBlock> (t, fx::Modulation::Voice::phaser);
    if (key == "mod_vibe")    return std::make_shared<SweepBlock> (t, fx::Modulation::Voice::vibe);
    if (key == "mod_trem")    return std::make_shared<SweepBlock> (t, fx::Modulation::Voice::tremolo);
    if (key == "mod_double")  return std::make_shared<DoublerBlock> (t);
    if (key == "amp")        return std::make_shared<AmpBlock> (t);
    if (key == "cab")        return std::make_shared<CabBlock> (t);
    return nullptr;
}
} // namespace rack
