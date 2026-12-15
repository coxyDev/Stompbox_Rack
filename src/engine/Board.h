// The board: pedals placed anywhere, joined by cables. Cables may split and
// merge; loops are not allowed. A Plan is the board turned into processing order.
#pragma once
#include "Blocks.h"
#include "Midi.h"

namespace rack
{
struct Node
{
    int id = 0;
    std::shared_ptr<Block> block;
    float x = 0, y = 0;
};

struct Cable
{
    int from = 0, to = 0;
    bool operator== (const Cable& o) const  { return from == o.from && to == o.to; }
};

class Board
{
public:
    static constexpr int inputId = 1, outputId = 2;

    std::vector<Node> nodes;
    std::vector<Cable> cables;
    std::vector<MidiMapping> midi;      // controller to knob or switch

    Board() { clear(); }

    // just the input and output jacks
    void clear()
    {
        nodes.clear();
        cables.clear();
        midi.clear();
        nextId = 3;
        nodes.push_back ({ inputId, makeBlock (*findType ("input")), 40, 110 });
        nodes.push_back ({ outputId, makeBlock (*findType ("output")), 940, 620 });
    }

    Node* find (int id)
    {
        for (auto& n : nodes)
            if (n.id == id) return &n;
        return nullptr;
    }

    int add (const juce::String& key, float x, float y)
    {
        const auto* type = findType (key);
        if (type == nullptr || key == "input" || key == "output" || nodes.size() >= 64) return 0;
        nodes.push_back ({ nextId, makeBlock (*type), x, y });
        return nextId++;
    }

    // Removes a pedal and joins whatever fed it to whatever it fed.
    void remove (int id)
    {
        if (id == inputId || id == outputId || find (id) == nullptr) return;
        std::vector<int> sources, targets;
        for (const auto& c : cables)
        {
            if (c.to == id) sources.push_back (c.from);
            if (c.from == id) targets.push_back (c.to);
        }
        unplug (id);
        midi.erase (std::remove_if (midi.begin(), midi.end(), [id] (const MidiMapping& m) { return m.node == id; }), midi.end());
        nodes.erase (std::remove_if (nodes.begin(), nodes.end(), [id] (const Node& n) { return n.id == id; }), nodes.end());
        for (int s : sources)
            for (int t : targets)
                connect (s, t);
    }

    MidiMapping* mapping (int node, const juce::String& param)
    {
        for (auto& m : midi)
            if (m.node == node && m.param == param) return &m;
        return nullptr;
    }

    // One control per knob or switch; one controller may work several.
    bool assign (const MidiMapping& wanted)
    {
        const auto* node = find (wanted.node);
        if (node == nullptr || ! wanted.source.valid() || node->block->info.indexOf (wanted.param.toRawUTF8()) < 0)
            return false;
        if (auto* existing = mapping (wanted.node, wanted.param)) *existing = wanted;
        else midi.push_back (wanted);
        return true;
    }

    void forget (int node, const juce::String& param)
    {
        midi.erase (std::remove_if (midi.begin(), midi.end(), [&] (const MidiMapping& m)
                                    { return m.node == node && m.param == param; }), midi.end());
    }

    void unplug (int id)
    {
        cables.erase (std::remove_if (cables.begin(), cables.end(),
                                      [id] (const Cable& c) { return c.from == id || c.to == id; }), cables.end());
    }

    bool canConnect (int from, int to)
    {
        return from != to && from != outputId && to != inputId
            && find (from) != nullptr && find (to) != nullptr
            && std::find (cables.begin(), cables.end(), Cable { from, to }) == cables.end()
            && ! reaches (to, from);
    }

    bool connect (int from, int to)
    {
        if (! canConnect (from, to)) return false;
        cables.push_back ({ from, to });
        return true;
    }

    void disconnect (Cable cable)
    {
        cables.erase (std::remove (cables.begin(), cables.end(), cable), cables.end());
    }

    bool isConnected (int id) const
    {
        for (const auto& c : cables)
            if (c.from == id || c.to == id) return true;
        return false;
    }

    // Splices an unplugged pedal into the middle of a cable.
    bool insert (int id, Cable cable)
    {
        if (isConnected (id) || std::find (cables.begin(), cables.end(), cable) == cables.end()) return false;
        disconnect (cable);
        connect (cable.from, id);
        connect (id, cable.to);
        return true;
    }

    // Puts an unplugged pedal last, just before the output.
    void append (int id)
    {
        std::vector<int> sources;
        for (const auto& c : cables)
            if (c.to == outputId) sources.push_back (c.from);
        if (sources.empty()) { connect (inputId, id); connect (id, outputId); return; }
        for (int s : sources)
        {
            disconnect ({ s, outputId });
            connect (s, id);
        }
        connect (id, outputId);
    }

    bool reaches (int from, int to) const
    {
        std::vector<int> stack { from }, seen;
        while (! stack.empty())
        {
            const int at = stack.back();
            stack.pop_back();
            if (at == to) return true;
            if (std::find (seen.begin(), seen.end(), at) != seen.end()) continue;
            seen.push_back (at);
            for (const auto& c : cables)
                if (c.from == at) stack.push_back (c.to);
        }
        return false;
    }

    // A starting point: a simple rig with the effects switched off.
    void makeDefault()
    {
        clear();
        struct Spot { const char* key; float x, y; bool on; };
        static const Spot spots[] = {
            { "compressor", 240, 40, false }, { "od_mid", 520, 50, false }, { "amp", 790, 90, true },
            { "cab", 1330, 70, true },        { "delay", 240, 540, false }, { "reverb", 590, 540, false } };
        int previous = inputId;
        for (const auto& s : spots)
        {
            const int id = add (s.key, s.x, s.y);
            find (id)->block->set ("on", s.on ? 1.0f : 0.0f);
            connect (previous, id);
            previous = id;
        }
        connect (previous, outputId);
    }

    juce::ValueTree save() const
    {
        juce::ValueTree tree ("board");
        tree.setProperty ("version", 1, nullptr);
        for (const auto& n : nodes)
        {
            juce::ValueTree node ("node");
            node.setProperty ("id", n.id, nullptr);
            node.setProperty ("type", n.block->info.key, nullptr);
            node.setProperty ("x", n.x, nullptr);
            node.setProperty ("y", n.y, nullptr);
            if (n.block->getFile() != juce::File())
                node.setProperty ("file", n.block->getFile().getFullPathName(), nullptr);
            for (size_t i = 0; i < n.block->info.params.size(); ++i)
                node.setProperty (juce::String ("p_") + n.block->info.params[i].id, (double) n.block->at ((int) i), nullptr);
            tree.appendChild (node, nullptr);
        }
        for (const auto& c : cables)
        {
            juce::ValueTree cable ("cable");
            cable.setProperty ("from", c.from, nullptr);
            cable.setProperty ("to", c.to, nullptr);
            tree.appendChild (cable, nullptr);
        }
        for (const auto& m : midi)
        {
            juce::ValueTree map ("midi");
            map.setProperty ("source", m.source.pack(), nullptr);
            map.setProperty ("node", m.node, nullptr);
            map.setProperty ("param", m.param, nullptr);
            map.setProperty ("follow", m.follow, nullptr);
            map.setProperty ("heel", m.heel, nullptr);
            map.setProperty ("toe", m.toe, nullptr);
            tree.appendChild (map, nullptr);
        }
        return tree;
    }

    // Blocks come back unprepared, with their file paths set.
    bool restore (const juce::ValueTree& tree)
    {
        if (! tree.hasType ("board")) return false;
        clear();
        std::vector<int> retired;       // pedals this version no longer has
        for (const auto node : tree)
        {
            if (! node.hasType ("node")) continue;
            const auto* type = findType (node["type"].toString());
            const int id = node["id"];
            if (type == nullptr && id > outputId) retired.push_back (id);
            if (type == nullptr || id <= 0 || nodes.size() >= 64) continue;
            const juce::String key (type->key);
            Node* target = key == "input" ? find (inputId) : key == "output" ? find (outputId) : nullptr;
            if (target == nullptr)
            {
                if (find (id) != nullptr) continue;
                nodes.push_back ({ id, makeBlock (*type), 0, 0 });
                target = &nodes.back();
                nextId = std::max (nextId, id + 1);
            }
            target->x = (float) node["x"];
            target->y = (float) node["y"];
            for (const auto& p : type->params)
            {
                const auto property = juce::String ("p_") + p.id;
                if (node.hasProperty (property)) target->block->set (p.id, (float) node[property]);
            }
            const auto path = node["file"].toString();
            if (type->file != FileKind::none && juce::File::isAbsolutePath (path))
                target->block->rememberFile (juce::File (path));
        }
        std::vector<Cable> wanted;
        for (const auto cable : tree)
            if (cable.hasType ("cable"))
                wanted.push_back ({ cable["from"], cable["to"] });
        // join across retired pedals, so an old preset still passes sound
        for (int gone : retired)
        {
            std::vector<int> sources, targets;
            for (const auto& c : wanted)
            {
                if (c.to == gone) sources.push_back (c.from);
                if (c.from == gone) targets.push_back (c.to);
            }
            wanted.erase (std::remove_if (wanted.begin(), wanted.end(),
                                          [gone] (const Cable& c) { return c.from == gone || c.to == gone; }), wanted.end());
            for (int s : sources)
                for (int target : targets)
                    wanted.push_back ({ s, target });
        }
        for (const auto& c : wanted) connect (c.from, c.to);
        for (const auto map : tree)
            if (map.hasType ("midi"))
                assign ({ MidiSource::unpack ((int) map["source"]), (int) map["node"], map["param"].toString(),
                          (bool) map["follow"], juce::jlimit (0.0f, 1.0f, (float) map["heel"]),
                          juce::jlimit (0.0f, 1.0f, (float) map["toe"]) });
        return true;
    }

private:
    int nextId = 3;
};

// ---------------------------------------------------------------------------

// Built off the audio thread, then run on it.
class Plan
{
public:
    Plan (const Board& board, int maxBlock) : block (maxBlock)
    {
        // only what can be heard: nodes with a route to the output
        std::vector<const Node*> pending;
        for (const auto& n : board.nodes)
            if (n.id == Board::inputId || board.reaches (n.id, Board::outputId))
                pending.push_back (&n);

        std::vector<int> ids, outLatency;
        const auto indexOf = [&ids] (int id)
        {
            const auto it = std::find (ids.begin(), ids.end(), id);
            return it == ids.end() ? -1 : (int) (it - ids.begin());
        };

        while (! pending.empty())
        {
            const Node* next = nullptr;
            for (const auto* n : pending)
            {
                const bool waiting = std::any_of (board.cables.begin(), board.cables.end(), [&] (const Cable& c)
                {
                    return c.to == n->id && indexOf (c.from) < 0
                        && std::any_of (pending.begin(), pending.end(), [&c] (const Node* p) { return p->id == c.from; });
                });
                if (! waiting) { next = n; break; }
            }
            if (next == nullptr) break;     // cannot happen without a loop
            pending.erase (std::find (pending.begin(), pending.end(), next));

            Step step;
            step.block = next->block;
            step.isInput = next->id == Board::inputId;
            if (step.isInput) input = next->block;

            int latest = 0;
            for (const auto& c : board.cables)
                if (c.to == next->id && indexOf (c.from) >= 0)
                    latest = std::max (latest, outLatency[(size_t) indexOf (c.from)]);
            for (const auto& c : board.cables)
                if (c.to == next->id && indexOf (c.from) >= 0)
                {
                    Source source;
                    source.step = indexOf (c.from);
                    // hold back the earlier paths so they line up with the latest
                    for (auto& d : source.delay) d.prepare (latest - outLatency[(size_t) source.step]);
                    step.sources.push_back (std::move (source));
                }

            step.buffer.setSize (2, block);
            ids.push_back (next->id);
            outLatency.push_back (latest + next->block->latency());
            if (next->id == Board::outputId) { outputStep = (int) steps.size(); latency = outLatency.back(); }
            steps.push_back (std::move (step));
        }
    }

    int totalLatency() const    { return latency; }
    // which interface input the guitar is on: 0 first, 1 second, 2 both
    int inputSource() const     { return input != nullptr ? (int) input->at (0) : 0; }

    // n must not exceed the block size given at construction
    void process (const float* inL, const float* inR, float* outL, float* outR, int n, double bpm = 0)
    {
        for (auto& step : steps)
        {
            step.block->setTempo (bpm);
            float* l = step.buffer.getWritePointer (0);
            float* r = step.buffer.getWritePointer (1);
            if (step.isInput)
            {
                juce::FloatVectorOperations::copy (l, inL, n);
                juce::FloatVectorOperations::copy (r, inR, n);
            }
            else
            {
                juce::FloatVectorOperations::clear (l, n);
                juce::FloatVectorOperations::clear (r, n);
                for (auto& source : step.sources)
                {
                    const float* sl = steps[(size_t) source.step].buffer.getReadPointer (0);
                    const float* sr = steps[(size_t) source.step].buffer.getReadPointer (1);
                    for (int i = 0; i < n; ++i)
                    {
                        l[i] += source.delay[0].process (sl[i]);
                        r[i] += source.delay[1].process (sr[i]);
                    }
                }
            }
            step.block->process (l, r, n);
        }
        if (outputStep >= 0)
        {
            juce::FloatVectorOperations::copy (outL, steps[(size_t) outputStep].buffer.getReadPointer (0), n);
            juce::FloatVectorOperations::copy (outR, steps[(size_t) outputStep].buffer.getReadPointer (1), n);
        }
        else
        {
            juce::FloatVectorOperations::clear (outL, n);
            juce::FloatVectorOperations::clear (outR, n);
        }
    }

private:
    struct Source
    {
        int step = 0;
        fx::FixedDelay delay[2];
    };

    struct Step
    {
        std::shared_ptr<Block> block;
        std::vector<Source> sources;
        juce::AudioBuffer<float> buffer;
        bool isInput = false;
    };

    std::vector<Step> steps;
    std::shared_ptr<Block> input;
    int block = 512, outputStep = -1, latency = 0;
};
} // namespace rack
