// Drawing for the "real pedals" look: knobs, switches, textures.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace ui
{
const juce::Colour cream (0xffeee3c6), ink (0xff171513), chromeLight (0xfff2f3f5), chromeDark (0xff6d7076);

inline void shadow (juce::Graphics& g, const juce::Path& shape, int radius, juce::Point<int> offset, float alpha = 0.55f)
{
    juce::DropShadow (juce::Colours::black.withAlpha (alpha), radius, offset).drawForPath (g, shape);
}

inline void chromeDisc (juce::Graphics& g, juce::Rectangle<float> r)
{
    g.setGradientFill (juce::ColourGradient (chromeLight, r.getX(), r.getY(), chromeDark, r.getRight(), r.getBottom(), false));
    g.fillEllipse (r);
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.drawEllipse (r, 1.0f);
}

inline void screw (juce::Graphics& g, juce::Point<float> at)
{
    const auto r = juce::Rectangle<float> (9, 9).withCentre (at);
    chromeDisc (g, r);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.drawLine (at.x - 2.5f, at.y + 1.5f, at.x + 2.5f, at.y - 1.5f, 1.3f);
}

inline void led (juce::Graphics& g, juce::Point<float> at, bool lit, juce::Colour colour = juce::Colour (0xffff4636))
{
    if (lit)
    {
        g.setGradientFill (juce::ColourGradient (colour.withAlpha (0.55f), at.x, at.y, colour.withAlpha (0.0f), at.x + 16, at.y, true));
        g.fillEllipse (juce::Rectangle<float> (32, 32).withCentre (at));
    }
    chromeDisc (g, juce::Rectangle<float> (13, 13).withCentre (at));
    g.setColour (lit ? colour : colour.darker (0.8f).withMultipliedSaturation (0.6f));
    g.fillEllipse (juce::Rectangle<float> (9, 9).withCentre (at));
    g.setColour (juce::Colours::white.withAlpha (lit ? 0.8f : 0.25f));
    g.fillEllipse (at.x - 2.6f, at.y - 2.8f, 3.0f, 2.4f);
}

// speckled tile used for tolex, powder coat and the board itself
inline juce::Image speckle (juce::Colour base, float amount, int seed)
{
    juce::Image image (juce::Image::ARGB, 128, 128, true);
    juce::Random random (seed);
    juce::Image::BitmapData data (image, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < 128; ++y)
        for (int x = 0; x < 128; ++x)
        {
            const float d = (random.nextFloat() - 0.5f) * amount;
            data.setPixelColour (x, y, d >= 0 ? base.brighter (d) : base.darker (-d));
        }
    return image;
}

// wooden planks with a little grain
inline juce::Image planks()
{
    juce::Image image (juce::Image::RGB, 640, 384, true);
    juce::Graphics g (image);
    juce::Random random (11);
    const int height = 96;
    for (int row = 0; row < 4; ++row)
    {
        const auto base = juce::Colour (0xff2e2219).brighter (random.nextFloat() * 0.12f);
        g.setColour (base);
        g.fillRect (0, row * height, 640, height);
        for (int i = 0; i < 70; ++i)
        {
            const float y = (float) (row * height) + random.nextFloat() * (float) height;
            const float x = random.nextFloat() * 640.0f;
            g.setColour ((random.nextBool() ? juce::Colours::black : juce::Colour (0xff8a6a48))
                             .withAlpha (0.05f + random.nextFloat() * 0.10f));
            juce::Path grain;
            grain.startNewSubPath (x - 320, y);
            grain.quadraticTo (x - 160, y + random.nextFloat() * 6 - 3, x, y);
            grain.quadraticTo (x + 160, y - random.nextFloat() * 6 + 3, x + 320, y);
            g.strokePath (grain, juce::PathStrokeType (0.6f + random.nextFloat() * 1.6f));
        }
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.fillRect (0, row * height, 640, 2);
        g.fillRect ((int) (random.nextFloat() * 600), row * height, 2, height);
    }
    return image;
}

class Style final : public juce::LookAndFeel_V4
{
public:
    Style()
    {
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff1d1b19));
        setColour (juce::PopupMenu::textColourId, cream);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xffb0582f));
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
        setColour (juce::TextButton::buttonColourId, juce::Colour (0xff34302b));
        setColour (juce::TextButton::textColourOffId, cream);
        setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff0f0e0d));
        setColour (juce::TextEditor::textColourId, cream);
        setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff57504a));
        setColour (juce::ListBox::backgroundColourId, juce::Colour (0xff0f0e0d));
        setColour (juce::BubbleComponent::backgroundColourId, juce::Colour (0xf0121110));
        setColour (juce::BubbleComponent::outlineColourId, juce::Colour (0xff57504a));
        setColour (juce::TooltipWindow::textColourId, cream);
    }

    // thumbColourId = knob cap, rotarySliderFillColourId = value arc
    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float position,
                           float startAngle, float endAngle, juce::Slider& slider) override
    {
        const auto area = juce::Rectangle<int> (x, y, width, height).toFloat();
        const float size = juce::jmin (area.getWidth(), area.getHeight());
        const auto centre = area.getCentre();
        const float radius = size * 0.5f - 6.0f;
        const float angle = startAngle + position * (endAngle - startAngle);
        const auto cap = slider.findColour (juce::Slider::thumbColourId);

        juce::Path track, value;
        track.addCentredArc (centre.x, centre.y, radius + 4.0f, radius + 4.0f, 0, startAngle, endAngle, true);
        value.addCentredArc (centre.x, centre.y, radius + 4.0f, radius + 4.0f, 0, startAngle, angle, true);
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.strokePath (track, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (slider.findColour (juce::Slider::rotarySliderFillColourId));
        g.strokePath (value, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const auto outer = juce::Rectangle<float> (radius * 2, radius * 2).withCentre (centre);
        juce::Path body;
        body.addEllipse (outer);
        shadow (g, body, 8, { 2, 4 });

        // knurled skirt
        g.setColour (cap.darker (0.55f));
        g.fillEllipse (outer);
        for (int i = 0; i < 30; ++i)
        {
            const float a = angle + juce::MathConstants<float>::twoPi * (float) i / 30.0f;
            g.setColour (juce::Colours::white.withAlpha (0.10f));
            g.drawLine ({ centre.getPointOnCircumference (radius * 0.80f, a), centre.getPointOnCircumference (radius * 0.97f, a) }, 1.0f);
        }

        const auto top = outer.reduced (radius * 0.2f);
        g.setGradientFill (juce::ColourGradient (cap.brighter (0.55f), top.getX(), top.getY(),
                                                 cap.darker (0.35f), top.getRight(), top.getBottom(), false));
        g.fillEllipse (top);
        g.setColour (juce::Colours::white.withAlpha (0.18f));
        g.drawEllipse (top.reduced (0.6f), 1.0f);

        g.setColour (cap.getPerceivedBrightness() > 0.6f ? ink : juce::Colours::white);
        g.drawLine ({ centre.getPointOnCircumference (radius * 0.22f, angle),
                      centre.getPointOnCircumference (radius * 0.94f, angle) }, juce::jmax (2.0f, radius * 0.12f));
    }

    // upright faders: a slot, lit from the middle to the cap
    void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float position,
                           float, float, const juce::Slider::SliderStyle style, juce::Slider& slider) override
    {
        juce::ignoreUnused (style);
        const float cx = (float) x + (float) width * 0.5f;
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.fillRoundedRectangle (cx - 3.0f, (float) y - 4.0f, 6.0f, (float) height + 8.0f, 3.0f);

        const float middle = (float) y + (float) height * 0.5f;
        g.setColour (slider.findColour (juce::Slider::trackColourId));
        g.fillRect (cx - 1.5f, juce::jmin (middle, position), 3.0f, std::abs (position - middle));

        const auto cap = juce::Rectangle<float> (22.0f, 12.0f).withCentre ({ cx, position });
        juce::Path shape;
        shape.addRoundedRectangle (cap, 3.0f);
        shadow (g, shape, 6, { 1, 3 });
        const auto colour = slider.findColour (juce::Slider::thumbColourId);
        g.setGradientFill (juce::ColourGradient (colour.brighter (0.2f), 0, cap.getY(), colour.darker (0.35f), 0, cap.getBottom(), false));
        g.fillPath (shape);
        g.setColour (ink);
        g.fillRect (cap.getX() + 3.0f, position - 0.75f, cap.getWidth() - 6.0f, 1.5f);
    }

    int getSliderThumbRadius (juce::Slider&) override   { return 12; }

    juce::Font getPopupMenuFont() override          { return juce::Font (15.0f); }
    juce::Font getTextButtonFont (juce::TextButton&, int) override  { return juce::Font (14.0f, juce::Font::bold); }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& colour, bool over, bool down) override
    {
        const auto r = b.getLocalBounds().toFloat().reduced (1.0f);
        const auto c = colour.brighter (down ? 0.25f : over ? 0.12f : 0.0f);
        g.setGradientFill (juce::ColourGradient (c.brighter (0.12f), 0, r.getY(), c.darker (0.18f), 0, r.getBottom(), false));
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
        g.setColour (juce::Colours::white.withAlpha (0.14f));
        g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 1.0f);
    }
};

// little chrome bat switch with its name underneath
class Lever : public juce::Button
{
public:
    explicit Lever (const juce::String& name) : juce::Button (name) { setClickingTogglesState (true); }
    juce::Colour text = juce::Colours::white;

    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const float cx = (float) getWidth() * 0.5f;
        const juce::Point<float> base (cx, 15.0f);
        chromeDisc (g, juce::Rectangle<float> (18, 18).withCentre (base));
        const juce::Point<float> tip (cx, getToggleState() ? 4.0f : 26.0f);
        g.setColour (chromeDark);
        g.drawLine ({ base, tip }, 6.0f);
        chromeDisc (g, juce::Rectangle<float> (10, 10).withCentre (tip));
        g.setColour (text.withAlpha (getToggleState() || over ? 1.0f : 0.65f));
        g.setFont (juce::Font (11.0f, juce::Font::bold));
        g.drawText (getName().toUpperCase(), 0, 31, getWidth(), 13, juce::Justification::centred);
    }
};

// pill showing the current choice; click for the list
class Selector : public juce::Button
{
public:
    explicit Selector (const juce::StringArray& list) : juce::Button ("selector"), choices (list)
    {
        onClick = [this]
        {
            juce::PopupMenu menu;
            for (int i = 0; i < choices.size(); ++i)
                menu.addItem (i + 1, choices[i], true, i == index);
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                                [safe = juce::Component::SafePointer<Selector> (this)] (int result)
                                {
                                    if (safe == nullptr || result <= 0) return;
                                    safe->index = result - 1;
                                    safe->repaint();
                                    if (safe->onChange) safe->onChange (safe->index);
                                });
        };
    }

    std::function<void (int)> onChange;
    void setIndex (int i)   { if (i != index) { index = juce::jlimit (0, choices.size() - 1, i); repaint(); } }

    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (juce::Colours::black.withAlpha (over ? 0.6f : 0.45f));
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
        g.setColour (cream);
        g.setFont (juce::Font (12.5f, juce::Font::bold));
        g.drawFittedText (choices[index], getLocalBounds().reduced (16, 0).withTrimmedRight (4), juce::Justification::centred, 1);
        juce::Path arrow;
        arrow.addTriangle (r.getRight() - 16, r.getCentreY() - 2.5f, r.getRight() - 8, r.getCentreY() - 2.5f,
                           r.getRight() - 12, r.getCentreY() + 3.0f);
        g.fillPath (arrow);
    }

private:
    juce::StringArray choices;
    int index = 0;
};

class Footswitch : public juce::Button
{
public:
    Footswitch() : juce::Button ("on") { setClickingTogglesState (true); }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (5.0f);
        juce::Path nut;
        nut.addEllipse (r);
        shadow (g, nut, 7, { 1, 3 });
        chromeDisc (g, r);
        chromeDisc (g, r.reduced (r.getWidth() * (down ? 0.22f : 0.18f)));
        g.setColour (juce::Colours::white.withAlpha (over ? 0.45f : 0.2f));
        g.drawEllipse (r.reduced (r.getWidth() * 0.26f), 1.2f);
    }
};

// Any control, with its right click kept for the MIDI menu.
template <typename Base>
class Learnable final : public Base
{
public:
    using Base::Base;
    std::function<void()> onMenu;

    void mouseDown (const juce::MouseEvent& e) override
    {
        menuClick = e.mods.isPopupMenu();
        if (! menuClick) Base::mouseDown (e);
        else if (onMenu) onMenu();
    }
    void mouseDrag (const juce::MouseEvent& e) override     { if (! menuClick) Base::mouseDrag (e); }
    void mouseUp (const juce::MouseEvent& e) override       { if (! menuClick) Base::mouseUp (e); }

private:
    bool menuClick = false;
};

// amber display naming the loaded file
class Screen final : public juce::Button
{
public:
    Screen() : juce::Button ("file") {}
    juce::String line1, line2;
    bool warning = false;

    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (juce::Colour (0xff120d06));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (juce::Colours::white.withAlpha (over ? 0.35f : 0.14f));
        g.drawRoundedRectangle (r, 6.0f, 1.2f);
        const auto amber = warning ? juce::Colour (0xffff6a52) : juce::Colour (0xffffb340);
        auto text = getLocalBounds().reduced (8, 3);
        g.setColour (amber);
        g.setFont (juce::Font (13.0f, juce::Font::bold));
        g.drawFittedText (line1, line2.isEmpty() ? text : text.removeFromTop (text.getHeight() / 2 + 2),
                          juce::Justification::centred, 1);
        if (line2.isNotEmpty())
        {
            g.setColour (amber.withAlpha (0.7f));
            g.setFont (juce::Font (10.5f));
            g.drawFittedText (line2, text, juce::Justification::centred, 1);
        }
    }
};
} // namespace ui
