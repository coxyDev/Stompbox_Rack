// Owns the board and runs it. Edits happen on the message thread: a new Plan is
// built off to one side, then swapped in between audio blocks.
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>

#include "../src/dsp/Tuner.h"
#include "../src/engine/Board.h"
#include "../src/net/Tone3000.h"

class RackProcessor final : public juce::AudioProcessor,
                            public juce::ChangeBroadcaster,      // the board changed
                            private juce::ChangeListener,
                            private juce::AsyncUpdater           // MIDI work for the message thread
{
public:
    RackProcessor()
        : AudioProcessor (BusesProperties()
              .withInput ("Input", juce::AudioChannelSet::stereo(), true)
              .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
    {
        board.makeDefault();
        tone3000.addChangeListener (this);
        loadSettings();
    }

    ~RackProcessor() override
    {
        cancelPendingUpdate();
        tone3000.removeChangeListener (this);
        tone3000.cancel();
    }

    tone3000::Client tone3000;
    juce::File settingsFile = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                                  .getChildFile ("Stompbox Rack").getChildFile ("settings.json");
    // the built-in browser keeps its cookies here
    juce::File webDataFolder = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                                   .getChildFile ("Stompbox Rack").getChildFile ("Browser");

    std::atomic<float> inputPeak { 0.0f }, outputPeak { 0.0f };

    // ---- board editing (message thread) ----------------------------------

    // Hold this while reading the board.
    juce::CriticalSection boardLock;
    rack::Board board;

    // Runs 'change' on the board, then makes the audio follow it.
    template <typename Fn>
    void edit (Fn&& change)
    {
        {
            const juce::ScopedLock l (boardLock);
            change (board);
            rebuild();
        }
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
        sendChangeMessage();
    }

    // Returns an empty string on success.
    juce::String loadFile (int nodeId, const juce::File& file)
    {
        std::shared_ptr<rack::Block> block;
        {
            const juce::ScopedLock l (boardLock);
            if (auto* node = board.find (nodeId)) block = node->block;
        }
        if (block == nullptr) return "That pedal is no longer on the board";

        const auto error = block->load (file);
        if (error.isEmpty())
        {
            // picking an impulse for the reverb also selects it
            if (juce::String (block->info.key) == "reverb") block->set ("mode", 3.0f);
            edit ([] (rack::Board&) {});        // latency may have changed
        }
        return error;
    }

    juce::String loadKey() const
    {
        return juce::JSON::parse (settingsFile).getProperty ("tone3000Key", {}).toString();
    }

    bool saveKey (const juce::String& key)     { return saveSetting ("tone3000Key", key); }

    // Writes one setting and keeps the rest.
    bool saveSetting (const juce::Identifier& name, const juce::var& value)
    {
        auto settings = juce::JSON::parse (settingsFile);
        if (settings.getDynamicObject() == nullptr) settings = juce::var (new juce::DynamicObject());
        settings.getDynamicObject()->setProperty (name, value);
        return settingsFile.getParentDirectory().createDirectory().wasOk()
            && settingsFile.replaceWithText (juce::JSON::toString (settings));
    }

    void loadSettings()
    {
        const auto settings = juce::JSON::parse (settingsFile);
        for (int i = 0; i < rack::midiActions; ++i)
            actions[(size_t) i] = (int) settings.getProperty (actionKey (i), 0);
        programPresets = (bool) settings.getProperty ("midiProgramPresets", true);
        silentTuning = (bool) settings.getProperty ("tunerSilent", true);
        referencePitch = juce::jlimit (420.0, 460.0, (double) settings.getProperty ("tunerA4", 440.0));
    }

    // ---- tuner -------------------------------------------------------------

    fx::SampleTap tunerTap;             // the guitar, before any pedal

    bool isTunerOpen() const            { return tunerOpen; }
    void setTunerOpen (bool open)       { tunerOpen = open; }

    bool isTuningSilent() const         { return silentTuning; }
    void setTuningSilent (bool silent)
    {
        silentTuning = silent;
        saveSetting ("tunerSilent", silent);
    }

    double tunerA4() const              { return referencePitch; }
    void setTunerA4 (double hz)
    {
        referencePitch = juce::jlimit (420.0, 460.0, hz);
        saveSetting ("tunerA4", referencePitch);
    }

    // ---- MIDI control (message thread) -------------------------------------

    // The next message from the controller is assigned to this knob or switch.
    void learnPedal (int nodeId, const juce::String& param)
    {
        const juce::ScopedLock l (boardLock);
        auto* node = board.find (nodeId);
        if (node == nullptr) return;
        const int index = node->block->info.indexOf (param.toRawUTF8());
        if (index < 0) return;
        const auto& p = node->block->info.params[(size_t) index];
        learnNode = nodeId;
        learnParam = param;
        learnAction = -1;
        learnName = juce::String (node->block->info.title) + " " + (param == "on" ? "on / off" : p.name);
        // a sweeping knob only makes sense with a CC
        learnCcOnly = p.kind != rack::Kind::toggle;
        learned = 0;
        learning = true;
    }

    void learnGlobal (rack::MidiAction action)
    {
        learnAction = (int) action;
        learnName = rack::actionName (action);
        learnCcOnly = false;
        learned = 0;
        learning = true;
    }

    void cancelLearn()                  { learning = false; learned = 0; }
    bool isLearning() const             { return learning; }
    juce::String learningName() const   { return learnName; }

    rack::MidiSource actionSource (rack::MidiAction a) const    { return rack::MidiSource::unpack (actions[(size_t) a]); }

    void forgetAction (rack::MidiAction a)
    {
        actions[(size_t) a] = 0;
        saveSetting (actionKey ((int) a), 0);
    }

    bool programChangesLoadPresets() const  { return programPresets; }

    void setProgramChangesLoadPresets (bool on)
    {
        programPresets = on;
        saveSetting ("midiProgramPresets", on);
    }

    // Sets every synced-capable pedal to this tempo; delays also start following it.
    void setTappedTempo (double bpm)
    {
        if (bpm <= 0) return;
        {
            const juce::ScopedLock l (boardLock);
            for (auto& node : board.nodes)
                if (dynamic_cast<rack::TempoBlock*> (node.block.get()) != nullptr)
                {
                    node.block->set ("bpm", (float) bpm);
                    if (juce::String (node.block->info.key).startsWith ("delay")) node.block->set ("sync", 1.0f);
                }
        }
        tempoTapped = bpm;
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
        sendChangeMessage();
    }

    void tapNow()   { setTappedTempo (screenTaps.tap (juce::Time::getMillisecondCounterHiRes() * 0.001)); }
    double tappedTempo() const          { return tempoTapped; }

    bool isMuted() const                { return muted; }
    void setMuted (bool m)              { muted = m; }

    // Counts knob and switch moves made by MIDI, so the screen can follow.
    int midiMoveCount() const           { return midiMoves; }

    // Does the message thread's share of what MIDI asked for.
    void handleMidiRequests()
    {
        cancelPendingUpdate();
        handleAsyncUpdate();
    }

    // ---- presets ----------------------------------------------------------

    std::unique_ptr<juce::XmlElement> createPreset()
    {
        const juce::ScopedLock l (boardLock);
        return board.save().createXml();
    }

    bool applyPreset (const juce::XmlElement& xml)
    {
        rack::Board next;
        if (! next.restore (juce::ValueTree::fromXml (xml))) return false;
        cancelLearn();
        edit ([&next] (rack::Board& b) { b = std::move (next); });
        return true;
    }

    // The preset on the board, if it came from a file. Set on the message thread.
    juce::File currentPreset;

    juce::File presetFolder() const     { return tone3000.library.getSiblingFile ("Presets"); }

    // In name order: this is the order program changes and next / previous use.
    juce::Array<juce::File> presetFiles() const
    {
        auto files = presetFolder().findChildFiles (juce::File::findFiles, false, "*.stompboard");
        std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
                   { return a.getFileName().compareNatural (b.getFileName()) < 0; });
        return files;
    }

    bool loadPreset (const juce::File& file)
    {
        const auto xml = juce::parseXML (file);
        if (xml == nullptr) return false;
        const auto previous = currentPreset;
        currentPreset = file;       // the screen reads this when the board changes
        if (applyPreset (*xml)) return true;
        currentPreset = previous;
        return false;
    }

    bool savePreset (const juce::File& file)
    {
        const auto xml = createPreset();
        if (xml == nullptr || ! xml->writeTo (file)) return false;
        currentPreset = file;
        sendChangeMessage();
        return true;
    }

    void stepPreset (int by)
    {
        const auto files = presetFiles();
        if (files.isEmpty() || by == 0) return;
        const int at = files.indexOf (currentPreset);
        const int next = at < 0 ? (by > 0 ? 0 : files.size() - 1) : juce::negativeAwareModulo (at + by, files.size());
        loadPreset (files[next]);
    }

    void getStateInformation (juce::MemoryBlock& dest) override
    {
        if (auto xml = createPreset())
        {
            if (currentPreset != juce::File()) xml->setAttribute ("presetFile", currentPreset.getFullPathName());
            copyXmlToBinary (*xml, dest);
        }
    }

    void setStateInformation (const void* data, int size) override
    {
        if (auto xml = getXmlFromBinary (data, size))
        {
            const auto path = xml->getStringAttribute ("presetFile");
            currentPreset = juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
            applyPreset (*xml);
        }
    }

    // ---- audio ------------------------------------------------------------

    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
        const bool monoOrStereo = (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo())
                               && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
        return monoOrStereo && out.size() >= in.size();
    }

    void prepareToPlay (double sampleRate, int samplesPerBlock) override
    {
        const juce::ScopedLock l (boardLock);
        sr = sampleRate;
        maxBlock = juce::jmax (16, samplesPerBlock);
        work.setSize (4, maxBlock);
        {
            const juce::ScopedLock p (planLock);
            plan.reset();
            prepared.clear();
        }
        rebuild();
    }

    void releaseResources() override {}

    void reset() override
    {
        const juce::ScopedLock l (boardLock);
        const juce::ScopedLock p (planLock);
        for (auto& node : board.nodes) node.block->reset();
    }

    using juce::AudioProcessor::processBlock;

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        juce::ScopedNoDenormals noDenormals;
        const int inputs = getTotalNumInputChannels(), outputs = getTotalNumOutputChannels();
        const juce::ScopedLock p (planLock);
        for (const auto event : midi)
            if (event.numBytes <= 3)        // no system exclusive: copying it would allocate
                handleMidi (event.getMessage(), event.samplePosition);
        samplesRun += buffer.getNumSamples();
        if (plan == nullptr || inputs == 0 || outputs == 0) { buffer.clear(); return; }

        double bpm = 0;                 // stays 0 in the standalone app
        if (auto* head = getPlayHead())
            if (const auto position = head->getPosition())
                if (const auto tempo = position->getBpm()) bpm = *tempo;

        for (int start = 0; start < buffer.getNumSamples(); start += maxBlock)
        {
            const int n = juce::jmin (maxBlock, buffer.getNumSamples() - start);
            float* inL = work.getWritePointer (0);
            float* inR = work.getWritePointer (1);
            float* outL = work.getWritePointer (2);
            float* outR = work.getWritePointer (3);
            juce::FloatVectorOperations::copy (inL, buffer.getReadPointer (0, start), n);
            juce::FloatVectorOperations::copy (inR, buffer.getReadPointer (inputs > 1 ? 1 : 0, start), n);
            meter (inputPeak, inL, inR, n);
            const int source = plan->inputSource();
            tunerTap.write (source == 1 ? inR : inL, source == 0 ? inL : inR, n);

            plan->process (inL, inR, outL, outR, n, bpm);
            meter (outputPeak, outL, outR, n);

            if (outputs > 1)
            {
                buffer.copyFrom (0, start, outL, n);
                buffer.copyFrom (1, start, outR, n);
            }
            else
            {
                auto* o = buffer.getWritePointer (0, start);
                for (int i = 0; i < n; ++i) o[i] = 0.5f * (outL[i] + outR[i]);
            }
        }

        // fade into and out of mute, so it does not click
        const float gain = muted || (tunerOpen && silentTuning) ? 0.0f : 1.0f;
        if (gain != 1.0f || muteGain != 1.0f)
            buffer.applyGainRamp (0, buffer.getNumSamples(), muteGain, gain);
        muteGain = gain;
    }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                         { return true; }
    const juce::String getName() const override             { return "Stompbox Rack"; }
    bool acceptsMidi() const override                       { return true; }
    bool producesMidi() const override                      { return false; }
    double getTailLengthSeconds() const override            { return 15.0; }
    int getNumPrograms() override                           { return 1; }
    int getCurrentProgram() override                        { return 0; }
    void setCurrentProgram (int) override                   {}
    const juce::String getProgramName (int) override        { return {}; }
    void changeProgramName (int, const juce::String&) override {}

private:
    static void meter (std::atomic<float>& peak, const float* l, const float* r, int n)
    {
        float p = peak.load (std::memory_order_relaxed) * 0.93f;
        for (int i = 0; i < n; ++i) p = juce::jmax (p, std::abs (l[i]), std::abs (r[i]));
        peak.store (p, std::memory_order_relaxed);
    }

    // Call with boardLock held.
    void rebuild()
    {
        if (sr <= 0) return;

        // new pedals are prepared before the audio thread can see them
        std::vector<std::weak_ptr<rack::Block>> ready;
        for (auto& node : board.nodes)
        {
            const bool done = std::any_of (prepared.begin(), prepared.end(), [&node] (const auto& w)
                                           { return w.lock() == node.block; });
            if (! done) node.block->prepare (sr, maxBlock);
            ready.push_back (node.block);
        }
        prepared = std::move (ready);

        auto next = std::make_unique<rack::Plan> (board, maxBlock);
        auto wired = resolveMidi();
        const int latency = next->totalLatency();
        {
            const juce::ScopedLock p (planLock);
            std::swap (plan, next);
            std::swap (targets, wired);
        }
        setLatencySamples (latency);
    }

    // A mapping, resolved so the audio thread needs no lookups.
    struct Target
    {
        rack::MidiSource source;
        std::shared_ptr<rack::Block> block;
        juce::NormalisableRange<double> range;
        int index = 0;
        bool isSwitch = false, follow = false;
        float heel = 0.0f, toe = 1.0f;
    };

    // Call with boardLock held.
    std::vector<Target> resolveMidi()
    {
        std::vector<Target> wired;
        for (const auto& m : board.midi)
        {
            auto* node = board.find (m.node);
            if (node == nullptr) continue;
            const int index = node->block->info.indexOf (m.param.toRawUTF8());
            if (index < 0) continue;
            const auto& p = node->block->info.params[(size_t) index];
            wired.push_back ({ m.source, node->block, rack::rangeOf (p), index,
                               p.kind == rack::Kind::toggle, m.follow, m.heel, m.toe });
            if (p.kind == rack::Kind::choice) wired.back().range.interval = 1.0;
        }
        return wired;
    }

    // Audio thread, with planLock held.
    void handleMidi (const juce::MidiMessage& message, int position)
    {
        int value = 0;
        const auto source = rack::MidiSource::read (message, value);
        if (! source.valid()) return;

        if (learning)
        {
            // releases are ignored, so a footswitch is learned by its press
            const bool usable = learnCcOnly ? source.type == rack::MidiSource::cc
                                            : source.type == rack::MidiSource::cc || value > 0;
            if (usable)
            {
                learned = source.pack();
                learning = false;
                triggerAsyncUpdate();
                return;
            }
        }

        bool used = false;
        for (const auto& t : targets)
        {
            if (! (t.source == source)) continue;
            used = true;
            auto& raw = t.block->raw (t.index);
            if (t.isSwitch)
            {
                if (t.follow)           raw = value >= 64 ? 1.0f : 0.0f;
                else if (value >= 64)   raw = raw.load() > 0.5f ? 0.0f : 1.0f;
                else                    continue;
            }
            else
            {
                const float travel = t.heel + (t.toe - t.heel) * (float) value / 127.0f;
                raw = (float) t.range.snapToLegalValue (t.range.convertFrom0to1 (juce::jlimit (0.0f, 1.0f, travel)));
            }
            ++midiMoves;
            triggerAsyncUpdate();
        }

        const int packed = source.pack();
        for (int i = 0; i < rack::midiActions; ++i)
        {
            if (actions[(size_t) i] != packed) continue;
            used = true;
            if (value < 64) continue;
            switch ((rack::MidiAction) i)
            {
                case rack::MidiAction::tapTempo:
                    if (const double bpm = midiTaps.tap ((double) (samplesRun + position) / juce::jmax (1.0, sr)); bpm > 0)
                        wantedTempo = bpm;
                    break;
                case rack::MidiAction::previousPreset:  --wantedStep; break;
                case rack::MidiAction::nextPreset:      ++wantedStep; break;
                case rack::MidiAction::mute:            muted = ! muted.load(); break;
                case rack::MidiAction::tuner:           tunerOpen = ! tunerOpen.load(); break;
            }
            triggerAsyncUpdate();
        }

        if (! used && source.type == rack::MidiSource::program && programPresets)
        {
            wantedProgram = source.number;
            triggerAsyncUpdate();
        }
    }

    void handleAsyncUpdate() override
    {
        if (const auto source = rack::MidiSource::unpack (learned.exchange (0)); source.valid())
        {
            if (learnAction >= 0)
            {
                actions[(size_t) learnAction] = source.pack();
                saveSetting (actionKey (learnAction), source.pack());
                sendChangeMessage();
            }
            else
                edit ([this, source] (rack::Board& b) { b.assign ({ source, learnNode, learnParam }); });
        }

        if (const double bpm = wantedTempo.exchange (0.0); bpm > 0) setTappedTempo (bpm);

        const int program = wantedProgram.exchange (-1);
        const int step = wantedStep.exchange (0);
        if (program >= 0)
        {
            const auto files = presetFiles();
            if (program < files.size()) loadPreset (files[program]);
        }
        if (step != 0) stepPreset (step);

        if (midiMoves != reportedMoves)
        {
            reportedMoves = midiMoves;
            updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
        }
    }

    static juce::Identifier actionKey (int action)      { return "midiAction" + juce::String (action); }

    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        if (tone3000.state() == tone3000::Client::State::done)
        {
            loadError = loadFile (tone3000.target(), tone3000.downloaded());
            sendChangeMessage();
        }
    }

public:
    juce::String loadError;

private:
    juce::CriticalSection planLock;
    std::unique_ptr<rack::Plan> plan;
    std::vector<std::weak_ptr<rack::Block>> prepared;
    juce::AudioBuffer<float> work;
    double sr = 0;
    int maxBlock = 512;

    std::vector<Target> targets;                        // guarded by planLock
    std::array<std::atomic<int>, rack::midiActions> actions {};
    std::atomic<bool> learning { false }, learnCcOnly { false }, programPresets { true }, muted { false };
    std::atomic<int> learned { 0 }, wantedStep { 0 }, wantedProgram { -1 }, midiMoves { 0 };
    std::atomic<double> wantedTempo { 0.0 };
    std::atomic<bool> tunerOpen { false }, silentTuning { true };
    double referencePitch = 440.0;
    rack::TapTempo midiTaps, screenTaps;                // audio and message thread
    juce::int64 samplesRun = 0;
    double tempoTapped = 0;
    float muteGain = 1.0f;
    int learnNode = 0, learnAction = -1, reportedMoves = 0;
    juce::String learnParam, learnName;
};
