// One thing on the board, drawn as a pedal, amp head, speaker cab or jack box.
#pragma once
#include "../engine/Board.h"
#include "Style.h"

namespace ui
{
constexpr int margin = 14;          // room around the body for jacks and shadow

class Pedal;

// what a pedal asks of the board around it
struct PedalHost
{
    virtual ~PedalHost() = default;
    virtual void pedalPressed (Pedal&) = 0;
    virtual void pedalMoved (Pedal&) = 0;
    virtual void pedalDropped (Pedal&) = 0;
    virtual void cableDrag (Pedal&, bool fromOutput, juce::Point<int> canvasPosition) = 0;
    virtual void cableDrop (Pedal&, bool fromOutput, juce::Point<int> canvasPosition) = 0;
    virtual void removeRequested (Pedal&) = 0;
    virtual void unplugRequested (Pedal&) = 0;
    virtual void fileMenu (Pedal&) = 0;
    virtual void midiMenu (Pedal&, int param) = 0;
    virtual juce::StringArray midiParams (int node) = 0;    // those a controller works
};

class Pedal final : public juce::Component
{
public:
    const int id;
    const std::shared_ptr<rack::Block> block;
    const juce::String key;

    // popupParent shows the value bubble while a knob is turned
    Pedal (int nodeId, std::shared_ptr<rack::Block> b, PedalHost& h, juce::Component* popupParent)
        : id (nodeId), block (std::move (b)), key (block->info.key), host (h), bubbles (popupParent)
    {
        build();
        sync();
    }

    static juce::Point<int> bodySize (const juce::String& k)
    {
        if (k == "input" || k == "output") return { 128, 232 };
        if (k == "gate")       return { 170, 290 };
        if (k == "compressor") return { 200, 372 };
        if (k == "eq_graphic") return { 370, 360 };
        if (k.startsWith ("od_") || k.startsWith ("boost_")) return { 200, 356 };
        if (k == "feedback")   return { 210, 372 };
        if (k.startsWith ("delay"))  return { 264, 480 };
        if (k.startsWith ("reverb")) return { 244, 412 };
        if (k == "mod_double") return { 200, 320 };
        if (k.startsWith ("mod_"))   return { 240, 372 };
        if (k == "amp")        return { 468, 272 };
        return { 250, 316 };    // cab
    }

    juce::Rectangle<int> body() const       { return getLocalBounds().reduced (margin); }
    bool hasInput() const                   { return key != "input"; }
    bool hasOutput() const                  { return key != "output"; }
    bool isFixed() const                    { return key == "input" || key == "output"; }

    juce::Point<int> inputJack() const      { return { margin - 4, getHeight() / 2 }; }
    juce::Point<int> outputJack() const     { return { getWidth() - margin + 4, getHeight() / 2 }; }

    // called from the editor's timer: meter and close button
    void tick (float peak)
    {
        setHovered (isMouseOver (true));
        refreshTempo();
        if (std::abs (peak - level) > 0.004f) { level = peak; repaint(); }
    }

    // copy the block's values into the knobs and switches
    void syncControls()
    {
        for (auto& c : controls)
        {
            const float v = block->at (c->index);
            if (c->slider)        c->slider->setValue (v, juce::dontSendNotification);
            else if (c->selector) c->selector->setIndex ((int) v);
            else if (c->button)   c->button->setToggleState (v > 0.5f, juce::dontSendNotification);
        }
        refreshTempo();
        repaint();
    }

    // everything: controls, the loaded file and the MIDI marks
    void sync()
    {
        const auto& info = block->info;
        mapped = host.midiParams (id);
        syncControls();
        if (info.file != rack::FileKind::none)
        {
            const auto file = block->getFile();
            screen.warning = false;
            if (file == juce::File())
            {
                screen.line1 = key == "amp" ? "No amp model loaded" : "No impulse loaded";
                screen.line2 = "click to choose";
            }
            else
            {
                screen.line1 = file.getFileNameWithoutExtension();
                screen.line2 = tone3000::Client::creditFor (file);
                if (! file.existsAsFile()) { screen.warning = true; screen.line2 = "file is missing"; }
                else if (! block->isLoaded()) { screen.warning = true; screen.line2 = "could not be loaded"; }
            }
            screen.repaint();
        }
        repaint();
    }

    // a dot on whatever a MIDI controller works
    void paintOverChildren (juce::Graphics& g) override
    {
        for (const auto& c : controls)
            if (mapped.contains (block->info.params[(size_t) c->index].id))
            {
                const auto r = c->where.translated (body().getX(), body().getY());
                const auto dot = juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ (float) r.getRight() - 3.0f, (float) r.getY() + 3.0f });
                g.setColour (juce::Colour (0xff120d06));
                g.fillEllipse (dot.expanded (1.5f));
                g.setColour (juce::Colour (0xffffb340));
                g.fillEllipse (dot);
            }
    }

    void resized() override
    {
        const auto b = body();
        for (auto& c : controls)
        {
            auto r = c->where.translated (b.getX(), b.getY());
            if (c->slider)        c->slider->setBounds (r);
            else if (c->selector) c->selector->setBounds (r);
            else                  c->button->setBounds (r);
        }
        if (block->info.file != rack::FileKind::none) screen.setBounds (screenArea.translated (b.getX(), b.getY()));
    }

    void paint (juce::Graphics& g) override
    {
        const auto b = body().toFloat();
        juce::Path outline;
        outline.addRoundedRectangle (b, key == "amp" || key == "cab" ? 12.0f : 20.0f);
        shadow (g, outline, 16, { 4, 9 }, 0.65f);

        if (key == "amp")       paintAmp (g, b, outline);
        else if (key == "cab")  paintCab (g, b, outline);
        else                    paintBox (g, b, outline);

        // the 0 dB line and the ends of the faders' travel
        if (key == "eq_graphic")
            for (const float at : { 0.0f, 0.5f, 1.0f })
            {
                const float y = (float) body().getY() + 52.0f + 166.0f * at;
                g.setColour (juce::Colours::white.withAlpha (at == 0.5f ? 0.35f : 0.14f));
                g.drawHorizontalLine ((int) y, (float) body().getX() + 14.0f, (float) body().getRight() - 14.0f);
            }

        // control names
        for (const auto& c : controls)
            if (c->slider)
            {
                const auto r = c->where.translated (body().getX(), body().getY());
                g.setColour (labelColour.withAlpha (c->slider->isEnabled() ? 0.92f : 0.35f));
                g.setFont (juce::Font (10.5f, juce::Font::bold));
                g.drawText (juce::String (block->info.params[(size_t) c->index].name).toUpperCase(),
                            r.getX() - 10, r.getBottom() - 3, r.getWidth() + 20, 13, juce::Justification::centred);
            }

        if (tempoLine.isNotEmpty())
        {
            const auto strip = juce::Rectangle<int> (18, 68, body().getWidth() - 36 - 68, 19)
                                   .translated (body().getX(), body().getY());
            g.setColour (juce::Colour (0xff120d06));
            g.fillRoundedRectangle (strip.toFloat(), 5.0f);
            g.setColour (juce::Colour (0xffffb340).withAlpha (synced ? 1.0f : 0.6f));
            g.setFont (juce::Font (12.0f, juce::Font::bold));
            g.drawFittedText (tempoLine, strip.reduced (6, 0), juce::Justification::centred, 1);
        }

        if (hasInput())  paintJack (g, inputJack().toFloat());
        if (hasOutput()) paintJack (g, outputJack().toFloat());

        if (hovered && ! isFixed())
        {
            const auto x = closeArea().toFloat();
            g.setColour (juce::Colour (0xe0201c19));
            g.fillEllipse (x);
            g.setColour (cream);
            g.drawLine (x.getX() + 6, x.getY() + 6, x.getRight() - 6, x.getBottom() - 6, 2.0f);
            g.drawLine (x.getRight() - 6, x.getY() + 6, x.getX() + 6, x.getBottom() - 6, 2.0f);
        }
    }

    // ---- mouse ------------------------------------------------------------

    void mouseDown (const juce::MouseEvent& e) override
    {
        mode = Mode::none;
        const auto p = e.getPosition();

        if (e.mods.isPopupMenu())
        {
            juce::PopupMenu menu;
            menu.addItem (1, "Unplug cables", true);
            menu.addItem (2, "Remove", ! isFixed());
            const int onIndex = block->info.indexOf ("on");
            if (onIndex >= 0) menu.addItem (3, "MIDI for on / off...");
            menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                                [safe = juce::Component::SafePointer<Pedal> (this), onIndex] (int r)
                                {
                                    if (safe == nullptr) return;
                                    if (r == 3) safe->host.midiMenu (*safe, onIndex);
                                    if (r == 1) safe->host.unplugRequested (*safe);
                                    if (r == 2) safe->host.removeRequested (*safe);
                                });
            return;
        }
        if (! isFixed() && closeArea().contains (p))        { host.removeRequested (*this); return; }
        if (hasOutput() && p.getDistanceFrom (outputJack()) < 18)   mode = Mode::cableOut;
        else if (hasInput() && p.getDistanceFrom (inputJack()) < 18) mode = Mode::cableIn;
        else
        {
            mode = Mode::move;
            host.pedalPressed (*this);
            start = getPosition();
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        const auto canvas = e.getEventRelativeTo (getParentComponent()).getPosition();
        if (mode == Mode::move)
        {
            // measured on the parent, so it stays right while the pedal moves
            const auto delta = canvas - e.getEventRelativeTo (getParentComponent()).getMouseDownPosition();
            const auto next = start + delta;
            setTopLeftPosition (juce::jmax (0, next.x), juce::jmax (0, next.y));
            host.pedalMoved (*this);
        }
        else if (mode != Mode::none)
            host.cableDrag (*this, mode == Mode::cableOut, canvas);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        const auto was = mode;
        mode = Mode::none;
        if (was == Mode::move && e.getDistanceFromDragStart() > 3) host.pedalDropped (*this);
        else if (was == Mode::cableOut || was == Mode::cableIn)
            host.cableDrop (*this, was == Mode::cableOut, e.getEventRelativeTo (getParentComponent()).getPosition());
    }

private:
    enum class Mode { none, move, cableOut, cableIn };

    struct Control
    {
        int index = 0;
        juce::Rectangle<int> where;
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<juce::Button> button;
        Selector* selector = nullptr;
        std::unique_ptr<Selector> owned;
    };

    juce::Rectangle<int> closeArea() const  { return { getWidth() - margin - 16, margin - 8, 22, 22 }; }
    void setHovered (bool h)                { if (hovered != h) { hovered = h; repaint(); } }

    // delays and modulations have a tempo: show it, and dim whatever it overrides
    void refreshTempo()
    {
        const auto* timed = dynamic_cast<const rack::TempoBlock*> (block.get());
        if (timed == nullptr) return;
        synced = timed->synced();
        const bool fromDaw = timed->followsHost();
        const auto value = timed->readout();
        const double bpm = timed->tempo();
        const auto tempo = juce::String (bpm, std::abs (bpm - std::round (bpm)) < 0.05 ? 0 : 1) + " BPM";
        const auto line = synced ? (fromDaw ? "DAW " : "") + tempo + "  =  " + value : "free  =  " + value;
        bool changed = line != tempoLine;
        tempoLine = line;

        const auto enable = [this, &changed] (const char* id, bool on)
        {
            const int index = block->info.indexOf (id);
            for (auto& c : controls)
                if (c->index == index)
                {
                    juce::Component* control = c->slider != nullptr ? static_cast<juce::Component*> (c->slider.get())
                                             : static_cast<juce::Component*> (c->selector);
                    if (control == nullptr || control->isEnabled() == on) continue;
                    control->setEnabled (on);
                    control->setAlpha (on ? 1.0f : 0.35f);
                    changed = true;
                }
        };
        enable (timed->freeParam(), ! synced);
        enable ("division", synced);
        enable ("bpm", synced && ! fromDaw);
        if (changed) repaint();
    }

    // ---- building the controls --------------------------------------------

    // note value and Sync switch across the top; the tempo line sits under them
    void syncRow (int w)
    {
        selector ("division", { 18, 34, w - 36 - 68, 26 });
        lever ("sync", w - 80, 30);
    }

    void knob (const char* id, int x, int y, int size)
    {
        const int i = block->info.indexOf (id);
        jassert (i >= 0);
        const auto& p = block->info.params[(size_t) i];

        auto c = std::make_unique<Control>();
        c->index = i;
        c->where = { x, y, size, size };
        auto slider = std::make_unique<Learnable<juce::Slider>> (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox);
        slider->onMenu = [this, i] { host.midiMenu (*this, i); };
        c->slider = std::move (slider);
        auto& s = *c->slider;
        s.setNormalisableRange (rack::rangeOf (p));
        s.setDoubleClickReturnValue (true, p.def);
        const double span = juce::jmax (std::abs (p.min), std::abs (p.max));
        const juce::String unit (p.unit);
        s.textFromValueFunction = [span, unit] (double v)
        {
            return juce::String (v, span >= 100 ? 0 : span >= 10 ? 1 : 2) + (unit.isEmpty() ? "" : " " + unit);
        };
        s.setPopupDisplayEnabled (true, false, bubbles);
        s.setColour (juce::Slider::thumbColourId, capColour);
        s.setColour (juce::Slider::rotarySliderFillColourId, arcColour);
        s.onValueChange = [this, i, &s] { block->raw (i) = (float) s.getValue(); };
        addAndMakeVisible (s);
        controls.push_back (std::move (c));
    }

    // an upright slider, for the equaliser
    void fader (const char* id, juce::Rectangle<int> where)
    {
        const int i = block->info.indexOf (id);
        jassert (i >= 0);
        const auto& p = block->info.params[(size_t) i];

        auto c = std::make_unique<Control>();
        c->index = i;
        c->where = where;
        auto slider = std::make_unique<Learnable<juce::Slider>> (juce::Slider::LinearVertical, juce::Slider::NoTextBox);
        slider->onMenu = [this, i] { host.midiMenu (*this, i); };
        c->slider = std::move (slider);
        auto& s = *c->slider;
        s.setNormalisableRange (rack::rangeOf (p));
        s.setDoubleClickReturnValue (true, p.def);
        s.textFromValueFunction = [] (double v) { return (v > 0.05 ? "+" : "") + juce::String (v, 1) + " dB"; };
        s.setPopupDisplayEnabled (true, false, bubbles);
        s.setColour (juce::Slider::thumbColourId, cream);
        s.setColour (juce::Slider::trackColourId, juce::Colour (0xffffb340));
        s.onValueChange = [this, i, &s] { block->raw (i) = (float) s.getValue(); };
        addAndMakeVisible (s);
        controls.push_back (std::move (c));
    }

    void lever (const char* id, int x, int y)
    {
        const int i = block->info.indexOf (id);
        jassert (i >= 0);
        auto c = std::make_unique<Control>();
        c->index = i;
        c->where = { x, y, 64, 46 };
        auto button = std::make_unique<Learnable<Lever>> (block->info.params[(size_t) i].name);
        button->onMenu = [this, i] { host.midiMenu (*this, i); };
        button->text = labelColour;
        auto* raw = button.get();
        raw->onClick = [this, i, raw] { block->raw (i) = raw->getToggleState() ? 1.0f : 0.0f; refreshTempo(); repaint(); };
        addAndMakeVisible (*raw);
        c->button = std::move (button);
        controls.push_back (std::move (c));
    }

    void footswitch (int x, int y, int size)
    {
        const int i = block->info.indexOf ("on");
        auto c = std::make_unique<Control>();
        c->index = i;
        c->where = { x, y, size, size };
        auto button = std::make_unique<Learnable<Footswitch>>();
        button->onMenu = [this, i] { host.midiMenu (*this, i); };
        auto* raw = button.get();
        raw->onClick = [this, i, raw] { block->raw (i) = raw->getToggleState() ? 1.0f : 0.0f; repaint(); };
        addAndMakeVisible (*raw);
        c->button = std::move (button);
        controls.push_back (std::move (c));
    }

    void selector (const char* id, juce::Rectangle<int> where)
    {
        const int i = block->info.indexOf (id);
        jassert (i >= 0);
        auto c = std::make_unique<Control>();
        c->index = i;
        c->where = where;
        auto owned = std::make_unique<Learnable<Selector>> (juce::StringArray::fromTokens (block->info.params[(size_t) i].choices, "|", ""));
        owned->onMenu = [this, i] { host.midiMenu (*this, i); };
        c->owned = std::move (owned);
        c->selector = c->owned.get();
        c->selector->onChange = [this, i] (int v) { block->raw (i) = (float) v; refreshTempo(); };
        addAndMakeVisible (*c->selector);
        controls.push_back (std::move (c));
    }

    // knobs spread evenly across the pedal
    void row (int y, int size, std::initializer_list<const char*> ids)
    {
        const int width = bodySize (key).x - 16;
        const int cell = width / (int) ids.size();
        int i = 0;
        for (const auto* id : ids)
            knob (id, 8 + cell * i++ + (cell - size) / 2, y, size);
    }

    void build()
    {
        const auto size = bodySize (key);
        const int w = size.x, h = size.y, mid = w / 2;
        setSize (w + margin * 2, h + margin * 2);
        capColour = juce::Colour (0xff24211e);
        arcColour = cream;
        labelColour = juce::Colours::white;

        if (key == "input")
        {
            row (46, 74, { "gain" });
            selector ("source", { 10, 150, w - 20, 26 });
        }
        else if (key == "output")
            row (46, 74, { "level" });
        else if (key == "gate")
        {
            row (52, 68, { "threshold", "release" });
        }
        else if (key == "compressor")
        {
            capColour = cream;
            selector ("ratio", { 26, 36, w - 52, 26 });
            row (72, 80, { "input", "output" });
            row (168, 56, { "attack", "release", "mix" });
        }
        else if (key == "eq_graphic")
        {
            // ten octaves, a gap, then the overall level; the slider ends sit 12 px inside
            int x = 14;
            for (const auto* id : { "b31", "b62", "b125", "b250", "b500", "b1k", "b2k", "b4k", "b8k", "b16k" })
            {
                fader (id, { x, 40, 30, 190 });
                x += 30;
            }
            fader ("level", { x + 12, 40, 30, 190 });
        }
        else if (key == "od_clear")
        {
            selector ("mode", { 26, 36, w - 52, 26 });
            row (72, 66, { "gain", "level" });
            row (154, 56, { "bass", "tone" });
        }
        else if (key == "od_blues" || key == "od_gilded" || key == "od_mid")
        {
            row (42, 72, { "gain", "level" });
            row (134, 66, { "tone" });
        }
        else if (key == "od_open" || key == "od_day")
        {
            row (42, 72, { "gain", "level" });
            knob ("tone", 30, 136, 62);
            lever ("switch", w - 90, 142);
        }
        else if (key == "boost_clean")
        {
            row (44, 92, { "level" });
            row (158, 58, { "tone", "lowcut" });
        }
        else if (key == "boost_treble")
        {
            row (52, 96, { "level" });
            selector ("range", { 26, 178, w - 52, 26 });
        }
        else if (key == "boost_solo")
        {
            row (42, 72, { "level", "mids" });
            row (134, 60, { "focus", "tone" });
        }
        else if (key == "feedback")
        {
            selector ("harmonic", { 26, 36, w - 52, 26 });
            row (72, 64, { "bloom", "fade", "level" });
            row (158, 58, { "threshold", "dry" });
            lever ("hold", mid - 32, 236);
        }
        else if (key == "delay")
        {
            syncRow (w);
            row (96, 68, { "time", "feedback", "mix" });
            row (182, 52, { "drive", "tone", "flutter" });
            row (254, 46, { "width", "pitch", "lowcut", "highcut" });
            knob ("bpm", mid - 76, 316, 44);
            lever ("reverse", mid + 14, 318);
        }
        else if (key == "reverb")
        {
            screenArea = { 18, 34, w - 36, 36 };
            selector ("mode", { 18, 78, w - 36 - 68, 26 });
            lever ("freeze", w - 80, 74);
            row (128, 58, { "predelay", "decay", "tone" });
            row (206, 52, { "lowcut", "mix", "freezelevel" });
        }
        else if (key == "delay_twin")
        {
            syncRow (w);
            row (96, 68, { "time", "feedback", "mix" });
            row (182, 52, { "lowcut", "highcut", "cross" });
            row (254, 46, { "mod", "duck" });
            knob ("bpm", 24, 316, 44);
            selector ("side", { 86, 325, w - 104, 26 });
        }
        else if (key == "delay_ember")
        {
            syncRow (w);
            row (96, 68, { "time", "feedback", "mix" });
            row (182, 52, { "tone", "grit" });
            row (254, 46, { "mod", "speed" });
            knob ("bpm", mid - 22, 316, 44);
        }
        else if (key == "delay_star")
        {
            syncRow (w);
            row (96, 68, { "time", "feedback", "mix" });
            row (182, 52, { "sparkle", "mod" });
            row (254, 46, { "lowcut", "highcut" });
            knob ("bpm", 24, 316, 44);
            selector ("interval", { 86, 325, w - 104, 26 });
        }
        else if (key == "reverb_cloud")
        {
            row (40, 68, { "mix", "decay", "shimmer" });
            row (128, 56, { "predelay", "tone", "lowcut" });
            knob ("mod", 48, 208, 52);
            lever ("freeze", w - 108, 210);
        }
        else if (key == "mod_chorus")
        {
            syncRow (w);
            row (96, 60, { "rate", "depth", "mix" });
            knob ("bpm", 22, 176, 50);
            selector ("voice", { 86, 188, w - 104, 26 });
        }
        else if (key == "mod_flanger")
        {
            syncRow (w);
            row (96, 60, { "rate", "depth", "manual" });
            row (176, 50, { "feedback", "mix", "bpm" });
        }
        else if (key == "mod_phaser")
        {
            syncRow (w);
            row (96, 60, { "rate", "depth", "feedback" });
            row (176, 50, { "manual", "mix", "bpm" });
        }
        else if (key == "mod_vibe")
        {
            syncRow (w);
            row (96, 60, { "rate", "depth", "mix" });
            row (176, 50, { "bpm" });
        }
        else if (key == "mod_trem")
        {
            syncRow (w);
            row (96, 60, { "rate", "depth", "shape" });
            row (176, 50, { "spread", "bpm" });
        }
        else if (key == "mod_double")
        {
            row (44, 66, { "spread", "drift" });
            row (126, 50, { "mix" });
        }
        else if (key == "amp")
        {
            capColour = cream;
            arcColour = juce::Colour (0xffffb340);
            screenArea = { 96, 22, w - 192, 40 };
            row (158, 76, { "input", "bass", "middle", "treble", "output" });
            lever ("match", w - 76, 82);
            footswitch (26, 78, 48);
        }
        else    // cab
        {
            capColour = cream;
            screenArea = { 18, 182, w - 36, 38 };
            row (236, 46, { "lowcut", "highcut", "level", "mix" });
            footswitch (18, 14, 34);
        }

        if (key != "input" && key != "output" && key != "amp" && key != "cab")
            footswitch (mid - 30, h - 68, 60);

        if (block->info.file != rack::FileKind::none)
        {
            screen.onClick = [this] { host.fileMenu (*this); };
            addAndMakeVisible (screen);
        }
        resized();
    }

    // ---- painting ----------------------------------------------------------

    bool isOn() const   { return block->info.indexOf ("on") >= 0 && block->get ("on") > 0.5f; }

    static void texture (juce::Graphics& g, const juce::Path& clip, juce::Rectangle<float> area,
                         juce::Colour colour, float amount, float opacity)
    {
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (clip);
        g.setTiledImageFill (speckle (colour, amount, 5), (int) area.getX(), (int) area.getY(), opacity);
        g.fillRect (area);
    }

    void paintBox (juce::Graphics& g, juce::Rectangle<float> b, const juce::Path& outline)
    {
        const juce::Colour colour (block->info.colour);
        g.setGradientFill (juce::ColourGradient (colour.brighter (0.28f), b.getX(), b.getY(),
                                                 colour.darker (0.45f), b.getX() + b.getWidth() * 0.4f, b.getBottom(), false));
        g.fillPath (outline);
        texture (g, outline, b, colour, 0.5f, 0.22f);
        g.setColour (juce::Colours::white.withAlpha (0.22f));
        g.drawRoundedRectangle (b.reduced (1.5f), 18.5f, 1.5f);
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.strokePath (outline, juce::PathStrokeType (1.5f));

        for (const auto p : { b.getTopLeft() + juce::Point<float> (13, 13), b.getTopRight() + juce::Point<float> (-13, 13),
                              b.getBottomLeft() + juce::Point<float> (13, -13), b.getBottomRight() + juce::Point<float> (-13, -13) })
            screw (g, p);

        g.setColour (juce::Colours::white);
        if (isFixed())
        {
            g.setFont (juce::Font (17.0f, juce::Font::bold));
            g.drawText (block->info.title, b.withHeight (38).translated (0, 6), juce::Justification::centred);

            // level meter, -60 to 0 dB
            const auto bar = juce::Rectangle<float> (b.getX() + 20, b.getBottom() - 34, b.getWidth() - 40, 9);
            g.setColour (juce::Colours::black.withAlpha (0.6f));
            g.fillRoundedRectangle (bar, 4.0f);
            const float amount = juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (level, -60.0f) + 60.0f) / 60.0f);
            g.setColour (level >= 0.99f ? juce::Colour (0xffff4636) : juce::Colour (0xff7ee06b));
            if (amount > 0.01f) g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * amount), 4.0f);
            return;
        }

        const auto plate = b.withTrimmedTop (b.getHeight() - 104).withHeight (26);
        g.setFont (juce::Font (key == "compressor" ? 19.0f : 22.0f, juce::Font::bold).withExtraKerningFactor (0.12f));
        const auto name = juce::String (block->info.title).toUpperCase();
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.drawFittedText (name, plate.translated (1, 2).toNearestInt().reduced (10, 0), juce::Justification::centred, 1);
        g.setColour (cream);
        g.drawFittedText (name, plate.toNearestInt().reduced (10, 0), juce::Justification::centred, 1);
        if (const juce::String tag (block->info.tag); tag.isNotEmpty())
        {
            g.setFont (juce::Font (11.0f, juce::Font::italic));
            g.setColour (cream.withAlpha (0.7f));
            g.drawFittedText (tag, plate.translated (0, 22).withHeight (14).toNearestInt(), juce::Justification::centred, 1);
        }
        led (g, { b.getCentreX() + 48, b.getBottom() - 38 }, isOn());
    }

    void paintAmp (juce::Graphics& g, juce::Rectangle<float> b, const juce::Path& outline)
    {
        const juce::Colour tolex (block->info.colour);
        g.setColour (tolex);
        g.fillPath (outline);
        texture (g, outline, b, tolex, 0.9f, 0.8f);

        // grille cloth behind the name and display
        const auto grille = b.reduced (12).withHeight (130);
        g.setColour (juce::Colour (0xff5b5347));
        g.fillRoundedRectangle (grille, 6.0f);
        {
            juce::Graphics::ScopedSaveState save (g);
            g.reduceClipRegion (grille.toNearestInt());
            for (float x = grille.getX() - grille.getHeight(); x < grille.getRight(); x += 5.0f)
            {
                g.setColour (juce::Colours::black.withAlpha (0.32f));
                g.drawLine (x, grille.getBottom(), x + grille.getHeight(), grille.getY(), 1.6f);
                g.setColour (juce::Colour (0xffc9b68e).withAlpha (0.16f));
                g.drawLine (x, grille.getY(), x + grille.getHeight(), grille.getBottom(), 1.0f);
            }
        }
        g.setColour (cream.withAlpha (0.8f));
        g.drawRoundedRectangle (grille, 6.0f, 1.5f);

        // faceplate
        const auto face = b.reduced (12).withTrimmedTop (132);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff4a4641), 0, face.getY(), juce::Colour (0xff23201d), 0, face.getBottom(), false));
        g.fillRoundedRectangle (face, 6.0f);
        g.setColour (juce::Colour (0xffd8c9a0));
        g.drawRoundedRectangle (face.reduced (3), 4.0f, 1.0f);

        g.setColour (cream);
        g.setFont (juce::Font (22.0f, juce::Font::bold | juce::Font::italic));
        g.drawText ("Amp", b.reduced (26, 20).withHeight (30), juce::Justification::topLeft);
        led (g, { b.getX() + 96, b.getY() + 102 }, isOn(), juce::Colour (0xffff4636));
    }

    void paintCab (juce::Graphics& g, juce::Rectangle<float> b, const juce::Path& outline)
    {
        const juce::Colour tolex (block->info.colour);
        g.setColour (tolex);
        g.fillPath (outline);
        texture (g, outline, b, tolex, 0.9f, 0.8f);

        const auto front = b.reduced (12).withHeight (158);
        g.setColour (juce::Colour (0xff17140f));
        g.fillRoundedRectangle (front, 8.0f);
        const auto speaker = juce::Rectangle<float> (144, 144).withCentre (front.getCentre());
        for (int i = 0; i < 4; ++i)
        {
            const auto ring = speaker.reduced ((float) i * 14.0f);
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xff4c4740), ring.getX(), ring.getY(),
                                                     juce::Colour (0xff141210), ring.getRight(), ring.getBottom(), false));
            g.fillEllipse (ring);
        }
        chromeDisc (g, speaker.reduced (56));
        {
            juce::Graphics::ScopedSaveState save (g);
            g.reduceClipRegion (front.toNearestInt());
            g.setColour (juce::Colour (0xffb7a57f).withAlpha (0.16f));
            for (float y = front.getY(); y < front.getBottom(); y += 4.0f) g.drawHorizontalLine ((int) y, front.getX(), front.getRight());
            for (float x = front.getX(); x < front.getRight(); x += 4.0f) g.drawVerticalLine ((int) x, front.getY(), front.getBottom());
        }
        g.setColour (cream.withAlpha (0.75f));
        g.drawRoundedRectangle (front, 8.0f, 1.5f);
        g.setFont (juce::Font (16.0f, juce::Font::bold | juce::Font::italic));
        g.drawText ("Cab", front.reduced (8), juce::Justification::topRight);
        led (g, { b.getX() + 66, b.getY() + 31 }, isOn());
    }

    void paintJack (juce::Graphics& g, juce::Point<float> at)
    {
        chromeDisc (g, juce::Rectangle<float> (19, 19).withCentre (at));
        g.setColour (ink);
        g.fillEllipse (juce::Rectangle<float> (8, 8).withCentre (at));
    }

    PedalHost& host;
    juce::Component* bubbles;
    std::vector<std::unique_ptr<Control>> controls;
    Screen screen;
    juce::Rectangle<int> screenArea;
    juce::Colour capColour, arcColour, labelColour;
    juce::String tempoLine;
    juce::StringArray mapped;
    bool synced = false;
    juce::Point<int> start;
    Mode mode = Mode::none;
    float level = 0.0f;
    bool hovered = false;
};
} // namespace ui
