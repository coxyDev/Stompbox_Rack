// The plugin window: toolbar, the board, and the TONE3000 / message card.
#pragma once
#include "BoardView.h"
#include "TunerView.h"
#include "WebPage.h"

namespace ui
{
// Dimmed card over the board for the TONE3000 steps and for error messages.
class Card final : public juce::Component, private juce::ListBoxModel
{
public:
    explicit Card (RackProcessor& p) : processor (p)
    {
        addChildComponent (keyBox);
        keyBox.setTextToShowWhenEmpty ("t3k_pub_...", juce::Colours::grey);
        addChildComponent (list);
        list.setModel (this);
        list.setRowHeight (34);
        addAndMakeVisible (primary);
        addAndMakeVisible (secondary);
        primary.setColour (juce::TextButton::buttonColourId, juce::Colour (0xffb0582f));
        addAndMakeVisible (link);
        link.setColour (juce::HyperlinkButton::textColourId, cream.withAlpha (0.8f));
        primary.onClick = [this] { primaryPressed(); };
        secondary.onClick = [this] { dismiss(); };
        setVisible (false);
    }

    // ask for the key, then carry on to the browser
    void askForKey (tone3000::Want want, int target)
    {
        pendingWant = want;
        pendingTarget = target;
        show (Mode::key, "Connect TONE3000",
              "Paste your publishable key (it starts with t3k_pub_). Create one on tone3000.com under "
              "Settings, API Keys. Never paste a secret key here.", "Save and browse", "Cancel");
        keyBox.setText (processor.loadKey(), false);
    }

    void message (const juce::String& title, const juce::String& text)
    {
        show (Mode::message, title, text, "", "Close");
    }

    // follow the TONE3000 client
    void update()
    {
        using State = tone3000::Client::State;
        auto& client = processor.tone3000;
        switch (client.state())
        {
            case State::browsing:
                showSignIn();
                break;
            case State::choosing:
            {
                picked = client.tone();
                show (Mode::choose, picked.title, "by " + picked.creator
                          + (picked.license.isEmpty() ? "" : "   licence: " + picked.license), "Download and load", "Cancel");
                list.updateContent();
                list.selectRow (0);
                break;
            }
            case State::downloading:
                show (Mode::busy, "Downloading", picked.title, "", "Cancel");
                break;
            case State::failed:
                show (Mode::message, "TONE3000", client.error(), "", "Close");
                break;
            case State::idle:
            case State::done:
                if (mode == Mode::busy || mode == Mode::choose || mode == Mode::web)
                {
                    page.reset();
                    setVisible (false);
                }
                break;
        }
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black.withAlpha (0.65f));
        const auto card = cardArea();
        juce::Path outline;
        outline.addRoundedRectangle (card.toFloat(), 16.0f);
        shadow (g, outline, 30, { 0, 12 }, 0.8f);
        g.setColour (juce::Colour (0xff262320));
        g.fillPath (outline);
        g.setColour (cream.withAlpha (0.25f));
        g.strokePath (outline, juce::PathStrokeType (1.2f));

        auto text = card.reduced (26, 20);
        g.setColour (cream);
        g.setFont (juce::Font (21.0f, juce::Font::bold));
        if (mode == Mode::web) text = card.reduced (16, 14);
        g.drawFittedText (title, text.removeFromTop (mode == Mode::web ? 34 : 30), juce::Justification::centredLeft, 1);
        if (mode == Mode::web) return;
        g.setFont (juce::Font (14.5f));
        g.setColour (cream.withAlpha (0.85f));
        g.drawFittedText (body, text.removeFromTop (mode == Mode::message ? 200 : 74), juce::Justification::topLeft, 10);
    }

    void resized() override
    {
        link.setVisible (mode != Mode::web);
        if (mode == Mode::web)
        {
            // the page takes the card; the buttons sit beside the title
            auto inner = cardArea().reduced (16, 14);
            auto top = inner.removeFromTop (34);
            secondary.setBounds (top.removeFromRight (100));
            top.removeFromRight (10);
            primary.setBounds (top.removeFromRight (180));
            inner.removeFromTop (10);
            if (page != nullptr) page->setBounds (inner);
            return;
        }
        auto r = cardArea().reduced (26, 20);
        auto bottom = r.removeFromBottom (20);
        link.setBounds (bottom);
        r.removeFromBottom (12);
        auto buttons = r.removeFromBottom (34);
        primary.setBounds (buttons.removeFromRight (170));
        buttons.removeFromRight (10);
        secondary.setBounds (buttons.removeFromRight (100));
        r.removeFromTop (30 + 78);
        keyBox.setBounds (r.withHeight (32));
        list.setBounds (r.withTrimmedBottom (12));
    }

private:
    enum class Mode { key, busy, choose, message, web };

    juce::Rectangle<int> cardArea() const
    {
        if (mode == Mode::web) return getLocalBounds().reduced (24, 16);
        return getLocalBounds().withSizeKeepingCentre (500, mode == Mode::choose ? 470 : 310);
    }

    void show (Mode m, const juce::String& t, const juce::String& b, const juce::String& yes, const juce::String& no)
    {
        mode = m;
        title = t;
        body = b;
        primary.setButtonText (yes);
        primary.setVisible (yes.isNotEmpty());
        secondary.setButtonText (no);
        keyBox.setVisible (m == Mode::key);
        list.setVisible (m == Mode::choose);
        if (m != Mode::web) page.reset();
        setVisible (true);
        toFront (false);
        resized();
        repaint();
    }

    // TONE3000 sign-in: inside this window if Edge WebView2 is there
    void showSignIn()
    {
        auto& client = processor.tone3000;
        const auto address = client.signInAddress();
        if (address.isEmpty())
        {
            shownAddress.clear();
            return show (Mode::busy, "TONE3000", "Connecting...", "", "Cancel");
        }
        if (address == shownAddress) return;
        shownAddress = address;

        if (client.openBrowser != nullptr) return waitForBrowser();
        if (! WebPage::available()) return openExternally();

        page = std::make_unique<WebPage> (processor.webDataFolder, address);
        page->onFailed = [this] { openExternally(); };
        page->onClose = [this] { dismiss(); };
        addAndMakeVisible (*page);
        show (Mode::web, "TONE3000", "", "Open in my browser", "Cancel");
    }

    void waitForBrowser()
    {
        show (Mode::busy, "Pick a tone in your browser",
              "TONE3000 has opened in your web browser. Choose a tone there and this window carries on.", "", "Cancel");
    }

    void openExternally()
    {
        juce::URL::createWithoutParsing (shownAddress).launchInDefaultBrowser();
        waitForBrowser();
    }

    void primaryPressed()
    {
        if (mode == Mode::web) return openExternally();
        if (mode == Mode::key)
        {
            const auto key = keyBox.getText().trim();
            if (! tone3000::Client::looksLikePublishableKey (key))
            {
                body = "That is not a publishable key. It should start with t3k_pub_ (not t3k_cs_, which is secret).";
                repaint();
                return;
            }
            if (! processor.saveKey (key)) return message ("TONE3000", "Could not save the key.");
            setVisible (false);
            processor.tone3000.browse (key, pendingWant, pendingTarget);
        }
        else if (mode == Mode::choose)
            processor.tone3000.download (list.getSelectedRow());
    }

    void dismiss()
    {
        if (mode == Mode::busy || mode == Mode::choose || mode == Mode::web
             || processor.tone3000.state() == tone3000::Client::State::failed)
            processor.tone3000.cancel();
        page.reset();
        setVisible (false);
    }

    int getNumRows() override   { return (int) picked.models.size(); }

    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= (int) picked.models.size()) return;
        const auto& m = picked.models[(size_t) row];
        if (selected)
        {
            g.setColour (juce::Colour (0xffb0582f));
            g.fillRoundedRectangle (juce::Rectangle<float> (3, 2, (float) w - 6, (float) h - 4), 6.0f);
        }
        g.setColour (juce::Colours::white);
        g.setFont (juce::Font (14.5f));
        g.drawText (m.name, 12, 0, w - 110, h, juce::Justification::centredLeft);
        g.setColour (juce::Colours::white.withAlpha (0.6f));
        g.setFont (juce::Font (12.0f));
        g.drawText (m.size + (m.architecture.isEmpty() ? "" : "  A" + m.architecture), w - 100, 0, 88, h,
                    juce::Justification::centredRight);
    }

    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override   { processor.tone3000.download (row); }

    RackProcessor& processor;
    Mode mode = Mode::message;
    juce::String title, body;
    juce::TextEditor keyBox;
    juce::ListBox list;
    juce::TextButton primary, secondary;
    juce::HyperlinkButton link { "Powered by TONE3000", juce::URL ("https://www.tone3000.com") };
    tone3000::Tone picked;
    std::unique_ptr<WebPage> page;
    juce::String shownAddress;
    tone3000::Want pendingWant = tone3000::Want::amp;
    int pendingTarget = 0;
};

class RackEditor final : public juce::AudioProcessorEditor,
                         private juce::ChangeListener,
                         private juce::Timer
{
public:
    static constexpr int toolbar = 56;

    explicit RackEditor (RackProcessor& p) : AudioProcessorEditor (p), rackProcessor (p), view (p), tuner (p), card (p)
    {
        setLookAndFeel (&style);
        addAndMakeVisible (view);
        addChildComponent (tuner);
        for (auto* b : { &addButton, &presetButton, &fitButton, &midiButton, &tapButton, &tunerButton, &previousButton, &nextButton })
            addAndMakeVisible (*b);
        addButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xffb0582f));
        addChildComponent (learnBar);
        learnBar.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff8a6a14));
        addChildComponent (card);

        midiButton.onClick = [this] { rigMidiMenu(); };
        tapButton.setTriggeredOnMouseDown (true);
        tapButton.onClick = [this] { rackProcessor.tapNow(); };
        previousButton.onClick = [this] { rackProcessor.stepPreset (-1); };
        nextButton.onClick = [this] { rackProcessor.stepPreset (1); };
        tunerButton.onClick = [this] { rackProcessor.setTunerOpen (! rackProcessor.isTunerOpen()); showTuner(); };
        learnBar.onClick = [this] { rackProcessor.cancelLearn(); learnBar.setVisible (false); };
        view.onMidiMenu = [this] (int node, int param) { controlMidiMenu (node, param); };

        addButton.onClick = [this]
        {
            BoardView::addMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (addButton),
                [safe = juce::Component::SafePointer<RackEditor> (this)] (int r)
                {
                    if (safe != nullptr && r > 0) safe->view.addAtEnd (rack::types()[(size_t) r - 1].key);
                });
        };
        presetButton.onClick = [this] { presetMenu(); };
        fitButton.onClick = [this] { view.fit(); };
        view.onFileMenu = [this] (int node, const juce::String& key) { fileMenu (node, key); };

        rackProcessor.addChangeListener (this);
        rackProcessor.tone3000.addChangeListener (this);
        setResizable (true, true);
        setResizeLimits (980, 600, 2600, 1700);
        setSize (1320, 840);
        seenMoves = rackProcessor.midiMoveCount();
        view.refresh();     // pedals made now use this window for their value bubbles
        view.fit();
        card.update();
        updatePresetLabel();
        startTimerHz (30);
    }

    ~RackEditor() override
    {
        rackProcessor.setTunerOpen (false);     // never leave the rig muted behind a closed window
        rackProcessor.removeChangeListener (this);
        rackProcessor.tone3000.removeChangeListener (this);
        setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override
    {
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2c2825), 0, 0, juce::Colour (0xff181615), 0, (float) toolbar, false));
        g.fillRect (0, 0, getWidth(), toolbar);
        g.setColour (juce::Colour (0xffb0582f));
        g.fillRect (0, toolbar - 2, getWidth(), 2);

        g.setColour (cream);
        g.setFont (juce::Font (23.0f, juce::Font::bold | juce::Font::italic).withExtraKerningFactor (0.08f));
        g.drawText ("STOMPBOX RACK", 20, 0, 260, toolbar - 2, juce::Justification::centredLeft);
        const auto space = juce::Rectangle<int> (854, 0, juce::jmax (0, getWidth() - 870), toolbar - 2);
        const auto files = rackProcessor.currentPreset;
        g.setFont (juce::Font (14.0f, juce::Font::bold));
        if (rackProcessor.isMuted())
        {
            g.setColour (juce::Colour (0xffff6a52));
            g.drawText ("MUTED", space, juce::Justification::centredRight);
        }
        else if (files != juce::File())
        {
            g.setColour (juce::Colour (0xffffb340));
            g.drawFittedText (presetLabel, space, juce::Justification::centredLeft, 1);
        }
        else if (space.getWidth() >= 400)
        {
            g.setColour (cream.withAlpha (0.5f));
            g.setFont (juce::Font (12.5f));
            g.drawText ("Drag pedals anywhere.  Drag jack to jack to patch.  Scroll to zoom.",
                        space, juce::Justification::centredRight);
        }
    }

    void resized() override
    {
        view.setBounds (0, toolbar, getWidth(), getHeight() - toolbar);
        addButton.setBounds (285, 12, 118, 32);
        presetButton.setBounds (411, 12, 90, 32);
        fitButton.setBounds (509, 12, 54, 32);
        midiButton.setBounds (571, 12, 60, 32);
        tapButton.setBounds (639, 12, 52, 32);
        tunerButton.setBounds (699, 12, 64, 32);
        previousButton.setBounds (779, 12, 30, 32);
        nextButton.setBounds (813, 12, 30, 32);
        tuner.setBounds (view.getBounds());
        learnBar.setBounds (getWidth() / 2 - 330, toolbar + 10, 660, 34);
        card.setBounds (getLocalBounds());
    }

private:
    void changeListenerCallback (juce::ChangeBroadcaster* source) override
    {
        if (source == &rackProcessor.tone3000)
            card.update();
        else
        {
            updatePresetLabel();
            view.refresh();
            if (rackProcessor.loadError.isNotEmpty())
            {
                card.message ("Could not load", rackProcessor.loadError);
                rackProcessor.loadError.clear();
            }
        }
    }

    void timerCallback() override
    {
        view.tick();
        showTuner();
        tuner.tick();
        if (const int moves = rackProcessor.midiMoveCount(); moves != seenMoves)
        {
            seenMoves = moves;
            view.syncControls();
        }

        const bool learning = rackProcessor.isLearning();
        if (learning)
        {
            juce::String text = "Move a control on your MIDI controller for " + rackProcessor.learningName()
                              + ".  Click here to cancel.";
            if (rackProcessor.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
                text = "Move a control for " + rackProcessor.learningName()
                     + " (enable the controller under Options first).  Click to cancel.";
            learnBar.setButtonText (text);
            learnBar.toFront (false);
        }
        if (learning != learnBar.isVisible()) learnBar.setVisible (learning);

        if (rackProcessor.isMuted() != shownMuted)
        {
            shownMuted = rackProcessor.isMuted();
            repaint (0, 0, getWidth(), toolbar);
        }
    }

    // the toolbar button and a footswitch both open it
    void showTuner()
    {
        const bool open = rackProcessor.isTunerOpen();
        if (open == tuner.isVisible()) return;
        tuner.setVisible (open);
        if (open) tuner.toFront (false);
        if (card.isVisible()) card.toFront (false);
    }

    void updatePresetLabel()
    {
        const auto current = rackProcessor.currentPreset;
        const int number = rackProcessor.presetFiles().indexOf (current) + 1;
        presetLabel = (number > 0 ? juce::String (number) + ".  " : juce::String()) + current.getFileNameWithoutExtension();
        repaint (0, 0, getWidth(), toolbar);
    }

    // ---- MIDI --------------------------------------------------------------

    void controlMidiMenu (int node, int param)
    {
        juce::String id, name;
        std::optional<rack::MidiMapping> current;
        bool isSwitch = false;
        float position = 0.0f;
        {
            const juce::ScopedLock l (rackProcessor.boardLock);
            auto* n = rackProcessor.board.find (node);
            if (n == nullptr || param < 0 || param >= (int) n->block->info.params.size()) return;
            const auto& p = n->block->info.params[(size_t) param];
            id = p.id;
            name = juce::String (n->block->info.title) + " " + (id == "on" ? "on / off" : p.name);
            isSwitch = p.kind == rack::Kind::toggle;
            position = (float) rack::rangeOf (p).convertTo0to1 (n->block->at (param));
            if (auto* m = rackProcessor.board.mapping (node, id)) current = *m;
        }

        juce::PopupMenu menu;
        menu.addSectionHeader (name);
        menu.addItem (1, "MIDI learn");
        if (current)
        {
            menu.addItem (2, "Forget " + current->source.describe());
            menu.addSeparator();
            if (isSwitch)
            {
                menu.addItem (3, "Flip on each press", true, ! current->follow);
                menu.addItem (4, "Follow the controller (latching switch)", true, current->follow);
            }
            else
            {
                menu.addItem (5, "Controller fully down = where the knob is now");
                menu.addItem (6, "Controller fully up = where the knob is now");
                menu.addItem (7, "Use the whole knob", current->heel != 0.0f || current->toe != 1.0f);
            }
        }
        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
            [safe = juce::Component::SafePointer<RackEditor> (this), node, id, current, position] (int r)
            {
                if (safe == nullptr || r == 0) return;
                auto& p = safe->rackProcessor;
                if (r == 1) return p.learnPedal (node, id);
                if (! current) return;
                auto m = *current;
                if (r == 3 || r == 4)   m.follow = r == 4;
                else if (r == 5)        m.heel = position;
                else if (r == 6)        m.toe = position;
                else if (r == 7)        { m.heel = 0.0f; m.toe = 1.0f; }
                p.edit ([&] (rack::Board& b) { if (r == 2) b.forget (node, id); else b.assign (m); });
            });
    }

    void rigMidiMenu()
    {
        juce::PopupMenu menu;
        menu.addSectionHeader ("Footswitches for the whole rig");
        for (int i = 0; i < rack::midiActions; ++i)
        {
            const auto action = (rack::MidiAction) i;
            const auto source = rackProcessor.actionSource (action);
            juce::PopupMenu sub;
            sub.addItem (10 + i, "MIDI learn");
            sub.addItem (20 + i, "Forget", source.valid());
            menu.addSubMenu (juce::String (rack::actionName (action))
                                 + (source.valid() ? ":  " + source.describe() : juce::String()), sub);
        }
        menu.addSeparator();
        menu.addItem (1, "Program changes load presets", true, rackProcessor.programChangesLoadPresets());
        menu.addItem (2, rackProcessor.isMuted() ? "Unmute" : "Mute");
        menu.addSeparator();
        menu.addItem (3, "Forget all pedal assignments on this board");
        menu.addSectionHeader ("Right click any knob or switch to assign it");
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (midiButton),
            [safe = juce::Component::SafePointer<RackEditor> (this)] (int r)
            {
                if (safe == nullptr || r == 0) return;
                auto& p = safe->rackProcessor;
                if (r == 1) p.setProgramChangesLoadPresets (! p.programChangesLoadPresets());
                else if (r == 2) p.setMuted (! p.isMuted());
                else if (r == 3) p.edit ([] (rack::Board& b) { b.midi.clear(); });
                else if (r >= 20) p.forgetAction ((rack::MidiAction) (r - 20));
                else p.learnGlobal ((rack::MidiAction) (r - 10));
            });
    }

    // ---- files -------------------------------------------------------------

    void fileMenu (int node, const juce::String& key)
    {
        const bool amp = key == "amp";
        juce::PopupMenu menu;
        menu.addItem (1, "Browse TONE3000...");
        menu.addItem (2, "Open a file...");

        juce::Array<juce::File> files;
        if (rackProcessor.tone3000.library.isDirectory())
            files = rackProcessor.tone3000.library.findChildFiles (juce::File::findFiles, true,
                                                                   amp ? "*.nam" : "*.wav;*.flac;*.aif;*.aiff");
        files.sort();
        juce::PopupMenu recent;
        for (int i = 0; i < juce::jmin (40, files.size()); ++i)
            recent.addItem (100 + i, files[i].getFileNameWithoutExtension());
        menu.addSubMenu ("Downloaded", recent, ! files.isEmpty());
        menu.addSeparator();
        menu.addItem (3, "Remove file");
        menu.addSeparator();
        menu.addItem (4, "TONE3000 key...");

        const auto want = amp ? tone3000::Want::amp : key == "cab" ? tone3000::Want::cab : tone3000::Want::space;
        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
            [safe = juce::Component::SafePointer<RackEditor> (this), node, amp, want, files] (int r)
            {
                if (safe == nullptr || r == 0) return;
                auto& p = safe->rackProcessor;
                if (r == 1)
                {
                    const auto apiKey = p.loadKey();
                    if (tone3000::Client::looksLikePublishableKey (apiKey)) p.tone3000.browse (apiKey, want, node);
                    else safe->card.askForKey (want, node);
                }
                else if (r == 2) safe->openFile (node, amp);
                else if (r == 3)
                {
                    p.edit ([node] (rack::Board& b) { if (auto* n = b.find (node)) n->block->unload(); });
                    safe->view.refresh();
                }
                else if (r == 4) safe->card.askForKey (want, node);
                else if (r >= 100 && r - 100 < files.size()) safe->load (node, files[r - 100]);
            });
    }

    void load (int node, const juce::File& file)
    {
        const auto error = rackProcessor.loadFile (node, file);
        view.refresh();
        if (error.isNotEmpty()) card.message ("Could not load", error);
    }

    void openFile (int node, bool amp)
    {
        const auto start = rackProcessor.tone3000.library.isDirectory()
                               ? rackProcessor.tone3000.library
                               : juce::File::getSpecialLocation (juce::File::userHomeDirectory);
        chooser = std::make_unique<juce::FileChooser> (amp ? "Open a NAM model" : "Open an impulse response",
                                                       start, amp ? "*.nam" : "*.wav;*.flac;*.aif;*.aiff");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe = juce::Component::SafePointer<RackEditor> (this), node] (const juce::FileChooser& fc)
                              {
                                  if (safe != nullptr && fc.getResult() != juce::File()) safe->load (node, fc.getResult());
                              });
    }

    // ---- presets ------------------------------------------------------------

    void presetMenu()
    {
        juce::PopupMenu menu;
        menu.addItem (1, "Save preset...");
        menu.addItem (2, "Load preset...");
        menu.addSeparator();
        menu.addItem (3, "Starter board");
        menu.addItem (4, "Empty board");
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (presetButton),
            [safe = juce::Component::SafePointer<RackEditor> (this)] (int r)
            {
                if (safe == nullptr || r == 0) return;
                if (r == 1 || r == 2) return safe->presetFile (r == 1);
                safe->rackProcessor.currentPreset = juce::File();
                safe->rackProcessor.edit ([r] (rack::Board& b)
                {
                    if (r == 3) b.makeDefault();
                    else { b.clear(); b.connect (rack::Board::inputId, rack::Board::outputId); }
                });
                safe->view.refresh();
                safe->view.fit();
            });
    }

    void presetFile (bool saving)
    {
        const auto folder = rackProcessor.presetFolder();
        folder.createDirectory();
        chooser = std::make_unique<juce::FileChooser> (saving ? "Save preset" : "Load preset", folder, "*.stompboard");
        const int flags = juce::FileBrowserComponent::canSelectFiles
                        | (saving ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting
                                  : juce::FileBrowserComponent::openMode);
        chooser->launchAsync (flags, [safe = juce::Component::SafePointer<RackEditor> (this), saving] (const juce::FileChooser& fc)
        {
            auto file = fc.getResult();
            if (safe == nullptr || file == juce::File()) return;
            if (saving)
            {
                file = file.withFileExtension ("stompboard");
                if (! safe->rackProcessor.savePreset (file)) safe->card.message ("Presets", "Could not save the preset.");
                return;
            }
            if (! safe->rackProcessor.loadPreset (file))
                return safe->card.message ("Presets", "That is not a Stompbox Rack preset.");
            safe->view.refresh();
            safe->view.fit();
        });
    }

    Style style;
    RackProcessor& rackProcessor;
    BoardView view;
    TunerView tuner;
    Card card;
    juce::TextButton addButton { "+ Add pedal" }, presetButton { "Presets" }, fitButton { "Fit" };
    juce::TextButton midiButton { "MIDI" }, tapButton { "Tap" }, previousButton { "<" }, nextButton { ">" }, tunerButton { "Tuner" }, learnBar;
    juce::String presetLabel;
    int seenMoves = 0;
    bool shownMuted = false;
    std::unique_ptr<juce::FileChooser> chooser;
};
} // namespace ui
