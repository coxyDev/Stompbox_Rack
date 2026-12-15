// The wooden board: pan and zoom, drag pedals anywhere, patch them with cables.
#pragma once
#include "../../plugin/Processor.h"
#include "Pedal.h"

namespace ui
{
class BoardView final : public juce::Component, public PedalHost
{
public:
    std::function<void (int node, const juce::String& key)> onFileMenu;
    std::function<void (int node, int param)> onMidiMenu;

    explicit BoardView (RackProcessor& p) : processor (p), wood (planks()), canvas (*this)
    {
        setOpaque (true);
        addAndMakeVisible (canvas);
        canvas.setBounds (0, 0, width, height);
        refresh();
    }

    // Bring the pedals into line with the board.
    void refresh()
    {
        std::vector<std::unique_ptr<Pedal>> next;
        std::vector<Node> wanted;
        {
            const juce::ScopedLock l (processor.boardLock);
            for (const auto& n : processor.board.nodes) wanted.push_back ({ n.id, n.block, n.x, n.y });
            cables = processor.board.cables;
        }
        for (const auto& n : wanted)
        {
            std::unique_ptr<Pedal> pedal;
            for (auto& old : pedals)
                if (old != nullptr && old->id == n.id && old->block == n.block) pedal = std::move (old);
            if (pedal == nullptr)
            {
                pedal = std::make_unique<Pedal> (n.id, n.block, *this, getParentComponent() != nullptr ? getParentComponent() : this);
                canvas.addAndMakeVisible (*pedal);
            }
            pedal->setTopLeftPosition ((int) n.x, (int) n.y);
            pedal->sync();
            next.push_back (std::move (pedal));
        }
        pedals = std::move (next);
        hoveredCable = -1;
        canvas.repaint();
    }

    // follow knobs and switches that something else moved
    void syncControls()
    {
        for (auto& p : pedals) p->syncControls();
    }

    void tick()
    {
        for (auto& p : pedals)
            p->tick (p->key == "input" ? processor.inputPeak.load() : p->key == "output" ? processor.outputPeak.load() : 0.0f);
    }

    // zoom so every pedal is in view
    void fit()
    {
        juce::Rectangle<int> all;
        for (auto& p : pedals) all = all.isEmpty() ? p->getBounds() : all.getUnion (p->getBounds());
        if (all.isEmpty() || getWidth() < 50 || getHeight() < 50) return;
        all = all.expanded (16);
        scale = juce::jlimit (minZoom, 1.0f, juce::jmin ((float) getWidth() / (float) all.getWidth(),
                                                         (float) getHeight() / (float) all.getHeight()));
        offset = getLocalBounds().toFloat().getCentre() - all.toFloat().getCentre() * scale;
        place();
    }

    // Adds from the toolbar: goes last in the chain, in a clear spot on screen.
    void addAtEnd (const juce::String& key)
    {
        const auto size = Pedal::bodySize (key) + juce::Point<int> (margin * 2, margin * 2);
        const auto view = toCanvas (getLocalBounds().getCentre());
        juce::Rectangle<int> spot (juce::jmax (0, view.x - size.x / 2), juce::jmax (0, view.y - size.y / 2), size.x, size.y);
        const auto taken = [this] (juce::Rectangle<int> r)
        {
            for (auto& p : pedals)
                if (p->body().translated (p->getX(), p->getY()).intersects (r.reduced (margin))) return true;
            return false;
        };
        // nearest free place, searching outwards
        for (int ring = 0; ring < 30 && taken (spot); ++ring)
            for (const auto step : { juce::Point<int> (0, 1), { 1, 0 }, { -1, 0 }, { 0, -1 }, { 1, 1 }, { -1, 1 } })
            {
                auto r = juce::Rectangle<int> (size.x, size.y).withPosition (spot.getPosition() + step * (ring + 1) * 80);
                r.setPosition (juce::jmax (0, r.getX()), juce::jmax (0, r.getY()));
                if (! taken (r)) { spot = r; break; }
            }

        processor.edit ([&] (rack::Board& b)
        {
            const int id = b.add (key, (float) spot.getX(), (float) spot.getY());
            if (id != 0) b.append (id);
        });
        refresh();
        const auto shown = toCanvas (getLocalBounds());
        if (! shown.contains (spot)) fit();
    }

    static juce::PopupMenu addMenu()
    {
        juce::PopupMenu menu, group;
        juce::String groupName;
        const auto closeGroup = [&]
        {
            if (groupName.isNotEmpty()) menu.addSubMenu (groupName, group);
            group = {};
            groupName.clear();
        };
        int i = 0;
        for (const auto& t : rack::types())
        {
            ++i;                            // item id = position in types() + 1
            const juce::String key (t.key), in (t.group);
            if (key == "input" || key == "output") continue;
            if (in != groupName) closeGroup();
            if (in.isNotEmpty())
            {
                groupName = in;
                group.addItem (i, juce::String (t.title) + "  -  " + t.tag);
                continue;
            }
            if (key == "amp") menu.addSeparator();
            menu.addItem (i, key == "amp" ? "Amp (NAM model)" : key == "cab" ? "Cab (impulse)"
                             : key == "eq_graphic" ? "Skyline (graphic EQ)" : t.title);
        }
        closeGroup();
        return menu;
    }

    // ---- component --------------------------------------------------------

    void paint (juce::Graphics& g) override
    {
        g.setFillType (juce::FillType (wood, juce::AffineTransform::scale (scale).translated (offset.x, offset.y)));
        g.fillRect (getLocalBounds());
        g.setGradientFill (juce::ColourGradient (juce::Colours::transparentBlack, (float) getWidth() * 0.5f, (float) getHeight() * 0.45f,
                                                 juce::Colours::black.withAlpha (0.55f), 0.0f, 0.0f, true));
        g.fillRect (getLocalBounds());
    }

    void resized() override
    {
        if (! fitted && getWidth() > 50) { fit(); fitted = true; }
    }

    void mouseDown (const juce::MouseEvent& e) override     { boardDown (e); }
    void mouseDrag (const juce::MouseEvent& e) override     { boardDrag (e); }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        const auto at = e.getEventRelativeTo (this).position;
        const float next = juce::jlimit (minZoom, maxZoom, scale * std::pow (1.6f, wheel.deltaY));
        offset = at - (at - offset) * (next / scale);
        scale = next;
        place();
    }

private:
    static constexpr int width = 6000, height = 4000;
    static constexpr float minZoom = 0.3f, maxZoom = 1.6f;

    struct Node { int id; std::shared_ptr<rack::Block> block; float x, y; };

    // the zoomed surface that holds the pedals and draws the cables
    struct Canvas final : public juce::Component
    {
        explicit Canvas (BoardView& v) : view (v) {}
        void paint (juce::Graphics& g) override                 { view.paintCables (g); }
        void mouseDown (const juce::MouseEvent& e) override     { view.boardDown (e); }
        void mouseDrag (const juce::MouseEvent& e) override     { view.boardDrag (e); }
        void mouseMove (const juce::MouseEvent& e) override     { view.boardHover (e.getPosition()); }
        void mouseExit (const juce::MouseEvent&) override       { view.boardHover ({ -100, -100 }); }
        BoardView& view;
    };

    void place()
    {
        canvas.setTransform (juce::AffineTransform::scale (scale).translated (offset.x, offset.y));
        repaint();
    }

    juce::Point<int> toCanvas (juce::Point<int> p) const
    {
        return ((p.toFloat() - offset) / scale).roundToInt();
    }
    juce::Rectangle<int> toCanvas (juce::Rectangle<int> r) const
    {
        return { toCanvas (r.getTopLeft()), toCanvas (r.getBottomRight()) };
    }

    Pedal* pedal (int id) const
    {
        for (auto& p : pedals)
            if (p->id == id) return p.get();
        return nullptr;
    }

    // ---- cables -----------------------------------------------------------

    static juce::Path curve (juce::Point<float> a, juce::Point<float> b)
    {
        juce::Path path;
        path.startNewSubPath (a);
        if (b.x < a.x - 120.0f)
        {
            // running backwards: cross between the rows, or underneath if level
            const float across = std::abs (b.y - a.y) > 260.0f ? (a.y + b.y) * 0.5f
                                                               : juce::jmax (a.y, b.y) + 230.0f;
            path.cubicTo (a.x + 70, a.y, a.x + 70, across, a.x - 40, across);
            path.lineTo (b.x + 40, across);
            path.cubicTo (b.x - 70, across, b.x - 70, b.y, b.x, b.y);
            return path;
        }
        const float reach = juce::jlimit (50.0f, 210.0f, std::abs (b.x - a.x) * 0.5f);
        const float sag = 24.0f + juce::jmin (90.0f, a.getDistanceFrom (b) * 0.09f);
        path.cubicTo (a.x + reach, a.y + sag, b.x - reach, b.y + sag, b.x, b.y);
        return path;
    }

    juce::Path cablePath (const rack::Cable& c) const
    {
        auto* from = pedal (c.from);
        auto* to = pedal (c.to);
        if (from == nullptr || to == nullptr) return {};
        return curve ((from->getPosition() + from->outputJack()).toFloat(), (to->getPosition() + to->inputJack()).toFloat());
    }

    static void paintCable (juce::Graphics& g, const juce::Path& path, juce::Point<float> a, juce::Point<float> b,
                            juce::Colour colour, bool bright)
    {
        const juce::PathStrokeType thick (8.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        g.setColour (juce::Colours::black.withAlpha (0.4f));
        g.strokePath (path, thick, juce::AffineTransform::translation (3.0f, 9.0f));
        g.setColour (bright ? colour.brighter (0.5f) : colour);
        g.strokePath (path, thick);
        g.setColour (juce::Colours::white.withAlpha (0.22f));
        g.strokePath (path, juce::PathStrokeType (1.8f), juce::AffineTransform::translation (0.0f, -2.0f));

        // plug bodies where the cable meets the jacks
        for (const auto plug : { juce::Rectangle<float> (a.x - 2, a.y - 6, 17, 12), juce::Rectangle<float> (b.x - 15, b.y - 6, 17, 12) })
        {
            g.setGradientFill (juce::ColourGradient (chromeLight, 0, plug.getY(), chromeDark, 0, plug.getBottom(), false));
            g.fillRoundedRectangle (plug, 3.0f);
            g.setColour (juce::Colours::black.withAlpha (0.5f));
            g.drawRoundedRectangle (plug, 3.0f, 1.0f);
        }
    }

    static juce::Colour cableColour (int from)
    {
        static const juce::Colour colours[] = { juce::Colour (0xff232120), juce::Colour (0xff9b2f26), juce::Colour (0xff23506e),
                                                juce::Colour (0xff2f5c3a), juce::Colour (0xff8a6a1d), juce::Colour (0xff4d3566) };
        return colours[from % 6];
    }

    // Cables lie on the board, under the pedals.
    void paintCables (juce::Graphics& g)
    {
        for (int i = 0; i < (int) cables.size(); ++i)
        {
            auto* from = pedal (cables[(size_t) i].from);
            auto* to = pedal (cables[(size_t) i].to);
            if (from == nullptr || to == nullptr) continue;
            const auto path = cablePath (cables[(size_t) i]);
            paintCable (g, path, (from->getPosition() + from->outputJack()).toFloat(),
                        (to->getPosition() + to->inputJack()).toFloat(), cableColour (from->id), i == hoveredCable);
            if (i == hoveredCable)
            {
                const auto x = removeButton (path);
                g.setColour (juce::Colour (0xf0201c19));
                g.fillEllipse (x);
                g.setColour (cream);
                g.drawEllipse (x, 1.5f);
                g.drawLine (x.getX() + 7, x.getY() + 7, x.getRight() - 7, x.getBottom() - 7, 2.0f);
                g.drawLine (x.getRight() - 7, x.getY() + 7, x.getX() + 7, x.getBottom() - 7, 2.0f);
            }
        }
        if (dragging)
            paintCable (g, curve (dragFrom, dragTo), dragFrom, dragTo, juce::Colour (0xffc8642f), true);
    }

    static juce::Rectangle<float> removeButton (const juce::Path& path)
    {
        return juce::Rectangle<float> (24, 24).withCentre (path.getPointAlongPath (path.getLength() * 0.5f));
    }

    int cableAt (juce::Point<float> p, float reach = 10.0f) const
    {
        for (int i = (int) cables.size(); --i >= 0;)
        {
            const auto path = cablePath (cables[(size_t) i]);
            if (path.isEmpty()) continue;
            juce::Point<float> nearest;
            path.getNearestPoint (p, nearest);
            if (nearest.getDistanceFrom (p) < reach || (i == hoveredCable && removeButton (path).contains (p))) return i;
        }
        return -1;
    }

    // ---- empty board ------------------------------------------------------

    void boardHover (juce::Point<int> p)
    {
        const int next = cableAt (p.toFloat());
        if (next != hoveredCable) { hoveredCable = next; canvas.repaint(); }
    }

    void boardDown (const juce::MouseEvent& e)
    {
        panStart = offset;
        const auto at = toCanvas (e.getEventRelativeTo (this).getPosition());
        const int cable = cableAt (at.toFloat());
        panning = false;

        if (cable >= 0)
        {
            const auto c = cables[(size_t) cable];
            if (e.mods.isPopupMenu() || removeButton (cablePath (c)).contains (at.toFloat()))
            {
                processor.edit ([c] (rack::Board& b) { b.disconnect (c); });
                refresh();
            }
            return;
        }
        if (e.mods.isPopupMenu())
        {
            addMenu().showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                                     [safe = juce::Component::SafePointer<BoardView> (this), at] (int r)
                                     {
                                         if (safe != nullptr && r > 0) safe->addAt (rack::types()[(size_t) r - 1].key, at);
                                     });
            return;
        }
        panning = true;
    }

    void boardDrag (const juce::MouseEvent& e)
    {
        if (! panning) return;
        const auto moved = e.getScreenPosition() - e.getMouseDownScreenPosition();
        offset = panStart + moved.toFloat();
        place();
    }

    // right-click on empty board: placed there, spliced in if it lands on a cable
    void addAt (const juce::String& key, juce::Point<int> centre)
    {
        const auto size = Pedal::bodySize (key) + juce::Point<int> (margin * 2, margin * 2);
        const int x = juce::jmax (0, centre.x - size.x / 2), y = juce::jmax (0, centre.y - size.y / 2);
        const juce::Rectangle<int> where (x, y, size.x, size.y);
        const int under = cableUnder (where, 0);
        const auto cable = under >= 0 ? cables[(size_t) under] : rack::Cable {};
        processor.edit ([&] (rack::Board& b)
        {
            const int id = b.add (key, (float) x, (float) y);
            if (id != 0 && under >= 0) b.insert (id, cable);
        });
        refresh();
    }

    // index of a cable passing under a pedal placed at 'where'
    int cableUnder (juce::Rectangle<int> where, int ignoreId) const
    {
        const auto inner = where.reduced (margin + 20).toFloat();
        for (int i = 0; i < (int) cables.size(); ++i)
        {
            if (cables[(size_t) i].from == ignoreId || cables[(size_t) i].to == ignoreId) continue;
            const auto path = cablePath (cables[(size_t) i]);
            const float length = path.getLength();
            for (float d = 0; d < length; d += 12.0f)
                if (inner.contains (path.getPointAlongPath (d))) return i;
        }
        return -1;
    }

    // ---- PedalHost --------------------------------------------------------

    void pedalPressed (Pedal& p) override       { p.toFront (false); }

    void pedalMoved (Pedal& p) override
    {
        const juce::ScopedLock l (processor.boardLock);
        if (auto* node = processor.board.find (p.id))
        {
            node->x = (float) p.getX();
            node->y = (float) p.getY();
        }
        canvas.repaint();
    }

    // an unplugged pedal dropped on a cable joins the chain there
    void pedalDropped (Pedal& p) override
    {
        if (p.isFixed()) return;
        for (const auto& c : cables)
            if (c.from == p.id || c.to == p.id) return;
        const int under = cableUnder (p.getBounds(), p.id);
        if (under < 0) return;
        const auto cable = cables[(size_t) under];
        const int id = p.id;
        processor.edit ([id, cable] (rack::Board& b) { b.insert (id, cable); });
        refresh();
    }

    void cableDrag (Pedal& p, bool fromOutput, juce::Point<int> at) override
    {
        dragging = true;
        const auto jack = (p.getPosition() + (fromOutput ? p.outputJack() : p.inputJack())).toFloat();
        dragFrom = fromOutput ? jack : at.toFloat();
        dragTo = fromOutput ? at.toFloat() : jack;
        canvas.repaint();
    }

    void cableDrop (Pedal& p, bool fromOutput, juce::Point<int> at) override
    {
        dragging = false;
        for (auto& other : pedals)
        {
            if (other.get() == &p || ! other->getBounds().contains (at)) continue;
            const int from = fromOutput ? p.id : other->id, to = fromOutput ? other->id : p.id;
            processor.edit ([from, to] (rack::Board& b) { b.connect (from, to); });
            refresh();
            return;
        }
        canvas.repaint();
    }

    void removeRequested (Pedal& p) override
    {
        const int id = p.id;
        // the pedal is still handling its click, so remove it afterwards
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<BoardView> (this), id]
        {
            if (safe == nullptr) return;
            safe->processor.edit ([id] (rack::Board& b) { b.remove (id); });
            safe->refresh();
        });
    }

    void unplugRequested (Pedal& p) override
    {
        const int id = p.id;
        processor.edit ([id] (rack::Board& b) { b.unplug (id); });
        refresh();
    }

    void fileMenu (Pedal& p) override           { if (onFileMenu) onFileMenu (p.id, p.key); }
    void midiMenu (Pedal& p, int param) override    { if (onMidiMenu) onMidiMenu (p.id, param); }

    juce::StringArray midiParams (int node) override
    {
        juce::StringArray params;
        const juce::ScopedLock l (processor.boardLock);
        for (const auto& m : processor.board.midi)
            if (m.node == node) params.add (m.param);
        return params;
    }

    RackProcessor& processor;
    juce::Image wood;
    Canvas canvas;
    std::vector<std::unique_ptr<Pedal>> pedals;
    std::vector<rack::Cable> cables;
    float scale = 1.0f;
    juce::Point<float> offset, panStart, dragFrom, dragTo;
    int hoveredCable = -1;
    bool panning = false, dragging = false, fitted = false;
};
} // namespace ui
