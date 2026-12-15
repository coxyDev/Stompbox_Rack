// MIDI control: what a message is, what it can drive, and tap tempo.
#pragma once
#include <juce_audio_basics/juce_audio_basics.h>

namespace rack
{
// The thing on the controller: a CC, a note or a program change on one channel.
struct MidiSource
{
    enum Type { none = 0, cc, note, program };

    Type type = none;
    int channel = 1, number = 0;

    bool valid() const                          { return type != none; }
    bool operator== (const MidiSource& o) const { return type == o.type && channel == o.channel && number == o.number; }

    // one int, so it can cross from the audio thread in an atomic
    int pack() const                            { return (int) type << 16 | channel << 8 | number; }
    static MidiSource unpack (int v)
    {
        const int type = v >> 16;
        if (type <= none || type > program) return {};
        return { (Type) type, juce::jlimit (1, 16, (v >> 8) & 0xff), juce::jlimit (0, 127, v & 0xff) };
    }

    juce::String describe() const
    {
        if (! valid()) return "not set";
        const auto name = type == cc ? "CC " + juce::String (number)
                        : type == note ? "Note " + juce::MidiMessage::getMidiNoteName (number, true, true, 3)
                        : "Program " + juce::String (number + 1);
        return name + " (ch " + juce::String (channel) + ")";
    }

    // Reads a message; 'value' is 0..127, with 0 for a note off.
    static MidiSource read (const juce::MidiMessage& m, int& value)
    {
        if (m.isController())
        {
            value = m.getControllerValue();
            return { cc, m.getChannel(), m.getControllerNumber() };
        }
        if (m.isNoteOnOrOff())
        {
            value = m.isNoteOn() ? 127 : 0;
            return { note, m.getChannel(), m.getNoteNumber() };
        }
        if (m.isProgramChange())
        {
            value = 127;
            return { program, m.getChannel(), m.getProgramChangeNumber() };
        }
        return {};
    }
};

// A knob or switch on a pedal. Saved with the preset.
struct MidiMapping
{
    MidiSource source;
    int node = 0;
    juce::String param;
    bool follow = false;            // switches: copy the controller instead of flipping on each press
    float heel = 0.0f, toe = 1.0f;  // knobs: where on their travel the controller's ends sit
};

// Things that belong to the whole rig, not to one preset.
// add new ones at the end: settings store them by position
enum class MidiAction { tapTempo, previousPreset, nextPreset, mute, tuner };
constexpr int midiActions = 5;

inline const char* actionName (MidiAction a)
{
    static const char* const names[] = { "Tap tempo", "Previous preset", "Next preset", "Mute", "Tuner" };
    return names[(int) a];
}

class TapTempo
{
public:
    // Returns the tempo once two taps are close enough together, else 0.
    double tap (double seconds)
    {
        const double gap = seconds - last;
        if (gap >= 0 && gap < 0.12) return 0;              // switch bounce
        last = seconds;
        if (gap < 0 || gap > 1.6) { count = 0; return 0; } // starting again
        gaps[count++ % 4] = gap;
        const int used = juce::jmin (count, 4);
        double total = 0;
        for (int i = 0; i < used; ++i) total += gaps[i];
        return juce::jlimit (40.0, 240.0, 60.0 * used / total);
    }

private:
    double last = -100.0, gaps[4] {};
    int count = 0;
};
} // namespace rack
