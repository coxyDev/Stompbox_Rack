// The tuner: covers the board while it is open.
#pragma once
#include "../../plugin/Processor.h"
#include "Style.h"

namespace ui
{
class TunerView final : public juce::Component
{
public:
    explicit TunerView (RackProcessor& p) : processor (p)
    {
        for (auto* b : { &silentButton, &lowerButton, &higherButton, &closeButton }) addAndMakeVisible (*b);
        silentButton.onClick = [this] { processor.setTuningSilent (! processor.isTuningSilent()); label(); };
        lowerButton.onClick = [this] { processor.setTunerA4 (processor.tunerA4() - 1.0); label(); repaint(); };
        higherButton.onClick = [this] { processor.setTunerA4 (processor.tunerA4() + 1.0); label(); repaint(); };
        closeButton.onClick = [this] { processor.setTunerOpen (false); setVisible (false); };
        label();
    }

    bool hasNote() const            { return hz > 0 && quiet < holdTicks; }
    juce::String noteName() const
    {
        static const char* const names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return hz > 0 ? juce::String (names[juce::negativeAwareModulo (note(), 12)]) : juce::String();
    }
    int octave() const              { return note() / 12 - 1; }
    double cents() const            { return hz > 0 ? 100.0 * (exactNote() - note()) : 0.0; }
    double frequency() const        { return hz; }

    // from the editor's timer
    void tick()
    {
        if (! isVisible())
        {
            hz = 0;
            history.clear();
            return;
        }
        if ((++ticks & 1) == 0) listen();
    }

    // Reads what the guitar is playing now.
    void listen()
    {
        const double rate = processor.getSampleRate();
        if (rate <= 0) return;
        if (rate != preparedRate)
        {
            preparedRate = rate;
            detector.prepare (rate);
            samples.assign ((size_t) detector.samplesNeeded(), 0.0f);
            label();
        }
        processor.tunerTap.read (samples.data(), (int) samples.size());
        const double found = detector.detect (samples.data());

        if (found > 0)
        {
            quiet = 0;
            // a new note starts afresh; otherwise take the middle of the last few, so the needle is steady
            if (! history.empty() && std::abs (12.0 * std::log2 (found / history.back())) > 0.6) history.clear();
            history.push_back (found);
            if (history.size() > 5) history.erase (history.begin());
            auto sorted = history;
            std::sort (sorted.begin(), sorted.end());
            hz = sorted[sorted.size() / 2];
        }
        else if (quiet < holdTicks)
            ++quiet;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xf4141210));
        auto area = getLocalBounds().withSizeKeepingCentre (juce::jmin (640, getWidth() - 40), 360).translated (0, -20);

        const bool live = hasNote();
        const double off = cents();
        const bool good = live && std::abs (off) <= 3.0;
        const auto green = juce::Colour (0xff7ee06b), amber = juce::Colour (0xffffb340);
        const auto colour = ! live ? cream.withAlpha (0.3f) : good ? green : amber;

        g.setColour (colour);
        g.setFont (juce::Font (150.0f, juce::Font::bold));
        const auto top = area.removeFromTop (180);
        const auto name = hz > 0 ? noteName() : juce::String ("-");
        g.drawText (name, top, juce::Justification::centred);
        if (hz > 0)
        {
            g.setFont (juce::Font (30.0f, juce::Font::bold));
            const int half = juce::roundToInt (juce::Font (150.0f, juce::Font::bold).getStringWidthFloat (name) * 0.5f);
            g.drawText (juce::String (octave()), top.getCentreX() + half + 6, top.getBottom() - 62, 50, 34,
                        juce::Justification::bottomLeft);
        }

        // the scale runs from half a semitone flat to half a semitone sharp
        auto scale = area.removeFromTop (90).reduced (20, 0).toFloat();
        const float middle = scale.getCentreY(), centre = scale.getCentreX(), span = scale.getWidth() * 0.5f;
        for (int c = -50; c <= 50; c += 5)
        {
            const float x = centre + span * (float) c / 50.0f;
            const float h = c == 0 ? 44.0f : c % 25 == 0 ? 28.0f : 14.0f;
            g.setColour (c == 0 ? green.withAlpha (0.9f) : cream.withAlpha (0.3f));
            g.fillRect (x - 1.0f, middle - h * 0.5f, 2.0f, h);
        }
        if (live)
        {
            const float x = centre + span * juce::jlimit (-1.0f, 1.0f, (float) off / 50.0f);
            g.setColour (colour);
            g.fillRoundedRectangle (x - 5.0f, middle - 34.0f, 10.0f, 68.0f, 5.0f);
        }

        g.setFont (juce::Font (20.0f, juce::Font::bold));
        g.setColour (cream.withAlpha (live && off < -3.0 ? 1.0f : 0.25f));
        g.drawText ("FLAT", scale.withTrimmedRight (span).translated (0, 52).toNearestInt(), juce::Justification::centredLeft);
        g.setColour (cream.withAlpha (live && off > 3.0 ? 1.0f : 0.25f));
        g.drawText ("SHARP", scale.withTrimmedLeft (span).translated (0, 52).toNearestInt(), juce::Justification::centredRight);

        area.removeFromTop (30);
        g.setColour (cream.withAlpha (0.75f));
        g.setFont (juce::Font (17.0f));
        const auto reading = ! live ? juce::String ("Play one string")
                                    : (off >= 0 ? "+" : "") + juce::String (juce::roundToInt (off)) + " cents     "
                                          + juce::String (hz, 1) + " Hz";
        g.drawText (reading, area.removeFromTop (30), juce::Justification::centred);
    }

    void resized() override
    {
        auto row = getLocalBounds().removeFromBottom (80).withSizeKeepingCentre (520, 34);
        silentButton.setBounds (row.removeFromLeft (200));
        row.removeFromLeft (30);
        lowerButton.setBounds (row.removeFromLeft (36));
        row.removeFromLeft (100);           // the reference pitch is written here
        higherButton.setBounds (row.removeFromLeft (36));
        row.removeFromLeft (30);
        closeButton.setBounds (row);
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        g.setColour (cream);
        g.setFont (juce::Font (15.0f, juce::Font::bold));
        const juce::Rectangle<int> gap (lowerButton.getRight(), lowerButton.getY(),
                                        higherButton.getX() - lowerButton.getRight(), lowerButton.getHeight());
        g.drawText ("A = " + juce::String (juce::roundToInt (processor.tunerA4())) + " Hz", gap, juce::Justification::centred);
    }

    // clicks stop here, so the board underneath is left alone
    void mouseDown (const juce::MouseEvent&) override {}

private:
    static constexpr int holdTicks = 14;        // how long a note stays up after it dies away

    double exactNote() const    { return 69.0 + 12.0 * std::log2 (hz / processor.tunerA4()); }
    int note() const            { return hz > 0 ? juce::roundToInt (exactNote()) : 0; }

    void label()
    {
        silentButton.setButtonText (processor.isTuningSilent() ? "Muted while tuning" : "Sound stays on");
    }

    RackProcessor& processor;
    fx::TunerPitch detector;
    std::vector<float> samples;
    std::vector<double> history;
    double preparedRate = 0, hz = 0;
    int ticks = 0, quiet = holdTicks;
    juce::TextButton silentButton, lowerButton { "-" }, higherButton { "+" }, closeButton { "Close" };
};
} // namespace ui
