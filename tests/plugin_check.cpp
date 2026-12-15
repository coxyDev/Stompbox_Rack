// Exercises the board, the processor, the TONE3000 flow (against a stand-in
// server on this machine) and the interface. Exits non-zero on failure.
//   PluginCheck <output folder> <NAM example_models folder>
#include "../plugin/Processor.h"
#include "../src/ui/Editor.h"

#include <cstdio>
#include <thread>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

static int failures = 0;

static void check (bool ok, const char* what, double value = 0)
{
    std::printf ("%s  %-60s %10.4f\n", ok ? "ok  " : "FAIL", what, value);
    std::fflush (stdout);
    if (! ok) ++failures;
}

static std::unique_ptr<RackProcessor> makeRack (double sr, int block)
{
    std::unique_ptr<RackProcessor> p (static_cast<RackProcessor*> (createPluginFilter()));
    p->setPlayConfigDetails (2, 2, sr, block);
    p->prepareToPlay (sr, block);
    return p;
}

static int nodeOfType (RackProcessor& p, const char* key)
{
    for (auto& n : p.board.nodes)
        if (juce::String (n.block->info.key) == key) return n.id;
    return 0;
}

static rack::Block& blockOf (RackProcessor& p, const char* key)
{
    return *p.board.find (nodeOfType (p, key))->block;
}

// Runs a sine through; returns the peak of the last half and notes bad samples.
static float run (RackProcessor& p, double sr, int blocks, int blockSize, bool& finite, float amp = 0.3f)
{
    juce::AudioBuffer<float> buffer (2, blockSize);
    juce::MidiBuffer midi;
    float peak = 0.0f;
    juce::int64 t = 0;
    for (int b = 0; b < blocks; ++b)
    {
        for (int i = 0; i < blockSize; ++i, ++t)
        {
            const float s = amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * (double) t / sr);
            buffer.setSample (0, i, s);
            buffer.setSample (1, i, s);
        }
        p.processBlock (buffer, midi);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < blockSize; ++i)
            {
                const float s = buffer.getSample (c, i);
                if (! std::isfinite (s)) finite = false;
                if (b >= blocks / 2) peak = juce::jmax (peak, std::abs (s));
            }
    }
    return peak;
}

static void testRouting()
{
    rack::Board b;
    const int a = b.add ("delay", 0, 0), c = b.add ("reverb", 0, 0);
    check (b.connect (1, a) && b.connect (a, c) && b.connect (c, 2), "cables: a simple chain connects");
    check (! b.connect (c, a), "cables: a loop is refused");
    check (! b.connect (a, c), "cables: a duplicate is refused");
    check (! b.connect (2, a) && ! b.connect (a, 1), "cables: the jacks only go one way");
    b.remove (a);
    check (b.cables.size() == 2 && b.reaches (1, 2), "removing a pedal joins its neighbours", (double) b.cables.size());
    const int g = b.add ("gate", 0, 0);
    check (b.insert (g, { 1, c }) && b.reaches (1, g) && b.reaches (g, c), "a pedal splices into a cable");
    b.unplug (g);
    b.append (g);
    check (b.reaches (c, g) && b.reaches (g, 2), "a pedal appends before the output");

    // two parallel paths, one delayed by a drive: both must arrive together
    auto p = makeRack (48000.0, 256);
    p->edit ([] (rack::Board& board)
    {
        board.clear();
        const int f = board.add ("od_mid", 300, 0);
        board.find (f)->block->set ("on", 0);
        board.connect (1, f);
        board.connect (f, 2);
        board.connect (1, 2);
    });
    juce::AudioBuffer<float> buffer (2, 256);
    juce::MidiBuffer midi;
    for (int i = 0; i < 20; ++i) { buffer.clear(); p->processBlock (buffer, midi); }
    buffer.clear();
    buffer.setSample (0, 10, 0.25f);
    p->processBlock (buffer, midi);
    check (p->getLatencySamples() == 32, "parallel paths: reported latency", p->getLatencySamples());
    check (std::abs (buffer.getSample (0, 42) - 0.5f) < 1.0e-4f && std::abs (buffer.getSample (0, 10)) < 1.0e-6f,
           "parallel paths: both copies land on the same sample", buffer.getSample (0, 42));
}

static void testAmp (const juce::File& models)
{
    const char* names[] = { "wavenet.nam", "wavenet_a1_standard.nam", "A2.nam", "lstm.nam", "slimmable_container.nam" };
    for (const double sr : { 44100.0, 48000.0, 96000.0 })
    {
        auto p = makeRack (sr, 128);
        bool finite = true;
        const float clean = run (*p, sr, 60, 128, finite);
        check (std::abs (clean - 0.3f) < 0.01f, "starter board with effects off passes the signal", clean);
        for (const auto* name : names)
        {
            const auto error = p->loadFile (nodeOfType (*p, "amp"), models.getChildFile (name));
            if (error.isNotEmpty()) std::printf ("      %s: %s\n", name, error.toRawUTF8());
            const float out = run (*p, sr, 200, 128, finite);
            check (error.isEmpty() && finite && out > 1.0e-4f && out < 20.0f,
                   (juce::String (name) + " at " + juce::String (sr, 0) + " Hz").toRawUTF8(), out);
        }
        check (sr == 48000.0 ? p->getLatencySamples() == 32 : p->getLatencySamples() > 32,
               "latency includes resampling only off 48 kHz", p->getLatencySamples());

        const int latency = p->getLatencySamples();
        blockOf (*p, "amp").set ("on", 0);
        const float bypassed = run (*p, sr, 100, 128, finite);
        check (std::abs (bypassed - 0.3f) < 0.01f && p->getLatencySamples() == latency,
               "bypassed amp passes the signal at the same latency", bypassed);
    }

    auto p = makeRack (48000.0, 512);
    const auto junk = juce::File::createTempFile (".nam");
    junk.replaceWithText ("{ this is not a model");
    check (p->loadFile (nodeOfType (*p, "amp"), junk).isNotEmpty(), "a broken model file is reported, not loaded");
    junk.deleteFile();
}

static void writeImpulse (const juce::File& file, int length, float decay)
{
    juce::AudioBuffer<float> ir (2, length);
    juce::Random random (1);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < length; ++i)
            ir.setSample (c, i, (random.nextFloat() * 2.0f - 1.0f) * std::exp (-(float) i / decay));
    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer (
        wav.createWriterFor (new juce::FileOutputStream (file), 48000.0, 2, 24, {}, 0));
    writer->writeFromAudioSampleBuffer (ir, 0, length);
}

static void testImpulsesAndState (const juce::File& out, const juce::File& models)
{
    const auto cabFile = out.getChildFile ("test-cab.wav"), roomFile = out.getChildFile ("test-room.wav");
    writeImpulse (cabFile, 2000, 120.0f);
    writeImpulse (roomFile, 96000, 20000.0f);

    auto p = makeRack (48000.0, 256);
    bool finite = true;
    check (p->loadFile (nodeOfType (*p, "cab"), cabFile).isEmpty(), "cab impulse loads");
    check (p->loadFile (nodeOfType (*p, "reverb"), roomFile).isEmpty(), "reverb impulse loads");
    check (p->loadFile (nodeOfType (*p, "amp"), models.getChildFile ("wavenet.nam")).isEmpty(), "amp model loads");
    for (const char* key : { "compressor", "od_mid", "delay", "reverb" })
        blockOf (*p, key).set ("on", 1);
    check (blockOf (*p, "reverb").get ("mode") == 3.0f, "loading an impulse selects it");
    const float all = run (*p, 48000.0, 400, 256, finite);
    check (finite && all > 1.0e-3f && all < 20.0f, "the whole rig with models and impulses runs", all);
    check (std::isfinite (run (*p, 48000.0, 4, 4096, finite)) && finite, "blocks larger than announced are fine");

    // state: restore into a second instance and compare
    juce::MemoryBlock saved;
    p->getStateInformation (saved);
    auto second = makeRack (48000.0, 256);
    second->setStateInformation (saved.getData(), (int) saved.getSize());
    check (second->board.save().isEquivalentTo (p->board.save()), "a saved session restores exactly");
    check (blockOf (*second, "amp").isLoaded() && blockOf (*second, "cab").isLoaded(), "restored files are loaded");

    // restore before prepare, which some hosts do
    std::unique_ptr<RackProcessor> third (static_cast<RackProcessor*> (createPluginFilter()));
    third->setStateInformation (saved.getData(), (int) saved.getSize());
    third->setPlayConfigDetails (2, 2, 48000.0, 256);
    third->prepareToPlay (48000.0, 256);
    check (blockOf (*third, "amp").isLoaded(), "restore before prepare loads the files");

    cabFile.deleteFile();
    auto fourth = makeRack (48000.0, 256);
    fourth->setStateInformation (saved.getData(), (int) saved.getSize());
    check (! blockOf (*fourth, "cab").isLoaded() && blockOf (*fourth, "cab").getFile() == cabFile,
           "a missing file is kept by name and skipped");
    run (*fourth, 48000.0, 20, 256, finite);

    // a preset from before the fuzz was retired
    const auto old = juce::parseXML ("<board version='1'><node id='1' type='input'/><node id='2' type='output'/>"
                                     "<node id='3' type='fuzz'/><cable from='1' to='3'/><cable from='3' to='2'/></board>");
    auto fifth = makeRack (48000.0, 256);
    check (old != nullptr && fifth->applyPreset (*old) && fifth->board.nodes.size() == 2 && fifth->board.reaches (1, 2),
           "a preset with a retired pedal keeps its signal path");

    const char junk[] = "not a preset";
    fourth->setStateInformation (junk, sizeof (junk));
    check (fourth->board.nodes.size() > 2, "nonsense state is ignored");
}

static void testLiveEditing()
{
    auto p = makeRack (48000.0, 64);
    std::atomic<bool> stop { false }, finite { true };
    std::thread audio ([&]
    {
        bool ok = true;
        while (! stop) run (*p, 48000.0, 20, 64, ok);
        finite = ok;
    });
    std::vector<const char*> keys;
    for (const auto& type : rack::types())
        if (juce::String (type.key) != "input" && juce::String (type.key) != "output") keys.push_back (type.key);
    juce::Random random (3);
    for (int i = 0; i < 150; ++i)
    {
        p->edit ([&] (rack::Board& b)
        {
            if (random.nextFloat() < 0.6f && b.nodes.size() < 16)
                b.append (b.add (keys[(size_t) random.nextInt ((int) keys.size())], 0, 0));
            else if (b.nodes.size() > 2)
                b.remove (b.nodes[(size_t) (2 + random.nextInt ((int) b.nodes.size() - 2))].id);
        });
    }
    stop = true;
    audio.join();
    check (finite, "150 board edits while audio runs");
}

// ---- TONE3000 against a stand-in server -----------------------------------

class StandIn final : public juce::Thread
{
public:
    explicit StandIn (juce::File model) : juce::Thread ("stand-in"), nam (std::move (model))
    {
        listener.createListener (0, "127.0.0.1");
        startThread();
    }
    ~StandIn() override     { stopThread (3000); }

    juce::String origin() const     { return "http://127.0.0.1:" + juce::String (listener.getBoundPort()); }
    juce::String challenge;
    std::atomic<int> pageWidth { 0 }, pageHeight { 0 };
    std::atomic<bool> holdPage { false }, pageShown { false }, pkceMatched { false }, tokenAsked { false }, unauthorisedRequest { false };

private:
    void run() override
    {
        while (! threadShouldExit())
        {
            if (listener.waitUntilReady (true, 50) != 1) continue;
            std::unique_ptr<juce::StreamingSocket> c (listener.waitForNextConnection());
            if (c == nullptr) continue;
            juce::MemoryOutputStream in;
            char buffer[4096];
            while (c->waitUntilReady (true, 500) == 1)
            {
                const int n = c->read (buffer, sizeof (buffer), false);
                if (n <= 0) break;
                in.write (buffer, (size_t) n);
                const auto text = in.toString();
                const int end = text.indexOf ("\r\n\r\n");
                if (end < 0) continue;
                const int length = text.fromFirstOccurrenceOf ("Content-Length:", false, true).getIntValue();
                if (text.length() - end - 4 >= length) break;
            }
            answer (*c, in.toString());
        }
    }

    void answer (juce::StreamingSocket& c, const juce::String& request)
    {
        const auto path = request.fromFirstOccurrenceOf (" ", false, false).upToFirstOccurrenceOf (" ", false, false);
        juce::MemoryBlock body;
        const auto json = [&body] (const juce::String& s) { body.replaceAll (s.toRawUTF8(), s.getNumBytesAsUTF8()); };

        if (path.startsWith ("/api/v1/oauth/authorize"))
        {
            const auto value = [&path] (const char* name)
            {
                return juce::URL::removeEscapeChars (path.fromFirstOccurrenceOf (juce::String (name) + "=", false, false)
                                                         .upToFirstOccurrenceOf ("&", false, false));
            };
            challenge = value ("code_challenge");
            pageShown = true;
            if (holdPage)
            {
                // stays put, and reports the size it was given
                const juce::String html ("<!doctype html><body style='margin:0;background:#246'><script>"
                                         "fetch('/size?w='+innerWidth+'&h='+innerHeight)</script>");
                const auto reply = "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nConnection: close\r\nContent-Length: "
                                 + juce::String (html.length()) + "\r\n\r\n" + html;
                c.write (reply.toRawUTF8(), (int) reply.getNumBytesAsUTF8());
                return;
            }
            const auto moved = "HTTP/1.1 302 Found\r\nLocation: " + value ("redirect_uri") + "?code=abc&tone_id=42&state="
                             + value ("state") + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
            c.write (moved.toRawUTF8(), (int) moved.getNumBytesAsUTF8());
            return;
        }
        else if (path.startsWith ("/size?w="))
        {
            pageWidth = path.fromFirstOccurrenceOf ("w=", false, false).getIntValue();
            pageHeight = path.fromFirstOccurrenceOf ("h=", false, false).getIntValue();
        }
        else if (path.startsWith ("/api/v1/oauth/token"))
        {
            tokenAsked = true;
            const auto verifier = request.fromFirstOccurrenceOf ("code_verifier=", false, false).upToFirstOccurrenceOf ("&", false, false);
            const auto digest = juce::SHA256 (verifier.toRawUTF8(), verifier.getNumBytesAsUTF8()).getRawData();
            const auto expected = juce::Base64::toBase64 (digest.getData(), digest.getSize())
                                      .replaceCharacter ('+', '-').replaceCharacter ('/', '_').upToFirstOccurrenceOf ("=", false, false);
            pkceMatched = expected == challenge && verifier.length() >= 43;
            json (R"({"access_token":"test-token","refresh_token":"r","token_type":"bearer","expires_in":3600})");
        }
        else if (! request.contains ("Authorization: Bearer test-token"))
        {
            unauthorisedRequest = true;
            json ("{}");
        }
        else if (path.startsWith ("/api/v1/tones/42"))
            json (R"({"id":42,"title":"Test Amp: Lead/Clean","gear":"amp","format":"nam","license":"cc-by",)"
                  R"("user":{"display_name":"A Creator"},"url":"https://www.tone3000.com/tones/test"})");
        else if (path.startsWith ("/api/v1/models"))
            // a foreign host on purpose: the token must not follow it
            json (path.contains ("architecture=2")
                      ? R"({"data":[{"id":7,"name":"Channel 1","size":"standard","architecture_version":"2","model_url":"https://files.example.invalid/api/v1/files/7.nam"}]})"
                      : R"({"data":[]})");
        else if (path.startsWith ("/api/v1/files/7.nam"))
            nam.loadFileAsData (body);
        else
            json ("{}");

        const auto head = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "
                        + juce::String ((int) body.getSize()) + "\r\n\r\n";
        c.write (head.toRawUTF8(), (int) head.getNumBytesAsUTF8());
        c.write (body.getData(), (int) body.getSize());
    }

    juce::StreamingSocket listener;
    juce::File nam;
};

static bool waitFor (std::function<bool()> done, int ms = 15000)
{
    for (int i = 0; i < ms / 20; ++i)
    {
        juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        if (done()) return true;
    }
    return false;
}

static void snapshot (juce::Component& c, const juce::File& file)
{
    const auto image = c.createComponentSnapshot (c.getLocalBounds());
    file.deleteFile();
    juce::FileOutputStream stream (file);
    check (juce::PNGImageFormat().writeImageToStream (image, stream), ("snapshot " + file.getFileName()).toRawUTF8());
}

static void testTone3000 (const juce::File& out, const juce::File& models)
{
    check (tone3000::Client::looksLikePublishableKey ("t3k_pub_0123456789")
               && ! tone3000::Client::looksLikePublishableKey ("t3k_cs_0123456789")
               && ! tone3000::Client::looksLikePublishableKey ("t3k_pub_01234&x=1"),
           "only publishable keys are accepted");

    StandIn server (models.getChildFile ("wavenet.nam"));
    auto p = makeRack (48000.0, 256);
    p->tone3000.origin = server.origin();
    p->tone3000.library = out.getChildFile ("library");
    p->tone3000.library.deleteRecursively();
    p->settingsFile = out.getChildFile ("settings.json");

    std::thread browser;
    juce::String redirect;
    p->tone3000.openBrowser = [&] (const juce::URL& url)
    {
        juce::StringPairArray q;
        for (int i = 0; i < url.getParameterNames().size(); ++i)
            q.set (url.getParameterNames()[i], url.getParameterValues()[i]);
        server.challenge = q["code_challenge"];
        redirect = q["redirect_uri"];
        const bool asked = q["prompt"] == "select_tone" && q["code_challenge_method"] == "S256"
                        && q["client_id"] == "t3k_pub_0123456789" && redirect.startsWith ("http://127.0.0.1:");
        check (asked, "sign-in address asks for the select flow with PKCE");
        const auto state = q["state"];
        browser = std::thread ([to = redirect, state]
        {
            // a stray request first: it must be turned away without ending the wait
            juce::URL (to.upToLastOccurrenceOf ("/", false, false) + "/favicon.ico").readEntireTextStream();
            juce::URL::createWithoutParsing (to + "?code=abc&tone_id=42&state=" + state).readEntireTextStream();
        });
    };

    const int amp = nodeOfType (*p, "amp");
    p->tone3000.browse ("t3k_pub_0123456789", tone3000::Want::amp, amp);
    const bool chose = waitFor ([&] { return p->tone3000.state() != tone3000::Client::State::browsing; });
    if (browser.joinable()) browser.join();
    check (chose && p->tone3000.state() == tone3000::Client::State::choosing, "the picked tone comes back");
    if (p->tone3000.error().isNotEmpty()) std::printf ("      %s\n", p->tone3000.error().toRawUTF8());
    check (server.pkceMatched.load(), "the code verifier matches the challenge");
    const auto tone = p->tone3000.tone();
    check (tone.models.size() == 1 && tone.creator == "A Creator", "its files are listed", (double) tone.models.size());

    std::unique_ptr<juce::AudioProcessorEditor> editor (p->createEditor());
    editor->setSize (1320, 840);
    waitFor ([] { return false; }, 200);
    snapshot (*editor, out.getChildFile ("choose.png"));
    editor.reset();

    p->tone3000.download (0);
    const bool loaded = waitFor ([&] { return blockOf (*p, "amp").isLoaded(); });
    check (loaded, "the chosen file downloads and loads into the amp");
    const auto file = blockOf (*p, "amp").getFile();
    check (file.isAChildOf (p->tone3000.library) && file.hasFileExtension ("nam"), "it is saved in the library");
    check (tone3000::Client::creditFor (file).contains ("A Creator"), "the creator is recorded with it");
    check (! server.unauthorisedRequest.load(), "the token went only to the TONE3000 address");

    // a reply with the wrong state is rejected
    server.tokenAsked = false;
    p->tone3000.openBrowser = [&] (const juce::URL& url)
    {
        const auto to = url.getParameterValues()[url.getParameterNames().indexOf ("redirect_uri")];
        browser = std::thread ([to] { juce::URL::createWithoutParsing (to + "?code=abc&tone_id=42&state=wrong").readEntireTextStream(); });
    };
    p->tone3000.browse ("t3k_pub_0123456789", tone3000::Want::amp, amp);
    waitFor ([&] { return p->tone3000.state() != tone3000::Client::State::browsing; });
    if (browser.joinable()) browser.join();
    check (p->tone3000.state() == tone3000::Client::State::failed && ! server.tokenAsked.load(),
           "a forged reply is refused");

    // cancelling while waiting for the browser must not hang
    p->tone3000.openBrowser = [] (const juce::URL&) {};
    p->tone3000.browse ("t3k_pub_0123456789", tone3000::Want::space, amp);
    const auto before = juce::Time::getMillisecondCounter();
    p->tone3000.cancel();
    check (juce::Time::getMillisecondCounter() - before < 2000, "cancel returns at once");
    check (p->saveKey ("t3k_pub_0123456789") && p->loadKey() == "t3k_pub_0123456789", "the key is remembered");
}

// The real built-in browser, in a window parked off screen, against the stand-in.
static void testBuiltInBrowser (const juce::File& out, const juce::File& models)
{
    if (! ui::WebPage::available())
    {
        std::printf ("      WebView2 runtime not found: built-in browser not tested\n");
        return;
    }
    StandIn server (models.getChildFile ("wavenet.nam"));
    auto p = makeRack (48000.0, 256);
    p->tone3000.origin = server.origin();
    p->tone3000.library = out.getChildFile ("library");
    p->webDataFolder = out.getChildFile ("browser-data");

    std::unique_ptr<juce::AudioProcessorEditor> editor (p->createEditor());
    editor->setSize (1320, 840);
    editor->setTopLeftPosition (-4000, -4000);
    editor->addToDesktop (0);
    editor->setVisible (true);

    p->tone3000.browse ("t3k_pub_0123456789", tone3000::Want::amp, nodeOfType (*p, "amp"));
    const bool back = waitFor ([&] { return p->tone3000.state() != tone3000::Client::State::browsing; }, 45000);
    check (server.pageShown.load(), "the built-in browser opens the sign-in page");
    check (back && p->tone3000.state() == tone3000::Client::State::choosing && server.pkceMatched.load(),
           "its reply brings the picked tone back");
    if (p->tone3000.error().isNotEmpty()) std::printf ("      %s\n", p->tone3000.error().toRawUTF8());

    // a page that stays: is it drawn at the size of the space given to it?
    server.holdPage = true;
    p->tone3000.browse ("t3k_pub_0123456789", tone3000::Want::amp, nodeOfType (*p, "amp"));
    waitFor ([&] { return server.pageWidth.load() > 0; }, 30000);
    check (std::abs (server.pageWidth - 1240) <= 4, "the page fills the card: width", server.pageWidth);
    check (std::abs (server.pageHeight - 736) <= 4, "the page fills the card: height", server.pageHeight);
    snapshot (*editor, out.getChildFile ("browser.png"));
    editor->setSize (900, 600);
    server.pageWidth = 0;
    waitFor ([] { return false; }, 500);
    p->tone3000.cancel();
    editor->setSize (1320, 840);

    // cancelling with the page on screen, several times over, must be safe
    for (int i = 0; i < 4; ++i)
    {
        p->tone3000.browse ("t3k_pub_0123456789", tone3000::Want::amp, nodeOfType (*p, "amp"));
        waitFor ([] { return false; }, i * 120);
        p->tone3000.cancel();
        waitFor ([] { return false; }, 60);
    }
    p->tone3000.browse ("t3k_pub_0123456789", tone3000::Want::amp, nodeOfType (*p, "amp"));
    waitFor ([] { return false; }, 100);
    editor.reset();                     // window closed while the browser is starting
    waitFor ([] { return false; }, 1500);
    p->tone3000.cancel();
    check (true, "the browser survives cancel and close while starting");
}

// ---- tempo ----------------------------------------------------------------

struct FixedTempo final : public juce::AudioPlayHead
{
    double bpm = 120.0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setBpm (bpm);
        return info;
    }
};

// Where the first repeat of a click lands, in samples.
static int firstEcho (RackProcessor& p, int blocks)
{
    juce::AudioBuffer<float> buffer (2, 256);
    juce::MidiBuffer midi;
    for (int i = 0; i < 200; ++i) { buffer.clear(); p.processBlock (buffer, midi); }
    int where = -1;
    float best = 0.0f;
    for (int b = 0; b < blocks; ++b)
    {
        buffer.clear();
        if (b == 0) { buffer.setSample (0, 0, 0.5f); buffer.setSample (1, 0, 0.5f); }
        p.processBlock (buffer, midi);
        for (int i = 0; i < 256; ++i)
        {
            const int at = b * 256 + i;
            if (at > 2000 && std::abs (buffer.getSample (0, i)) > best) { best = std::abs (buffer.getSample (0, i)); where = at; }
        }
    }
    return where;
}

static void testTempo()
{
    check (rack::DelayBlock::noteMs (120, 3) == 500.0f && rack::DelayBlock::noteMs (120, 4) == 375.0f,
           "quarter and dotted eighth at 120 BPM");
    check (rack::DelayBlock::noteMs (60, 0) == 2000.0f, "a note too long for the tape is halved");

    auto p = makeRack (48000.0, 256);
    p->edit ([] (rack::Board& board)
    {
        board.clear();
        const int d = board.add ("delay", 300, 0);
        auto& delay = *board.find (d)->block;
        delay.set ("sync", 1);
        delay.set ("division", 4);          // dotted eighth
        delay.set ("flutter", 0);
        delay.set ("feedback", 0);
        delay.set ("bpm", 100);
        board.connect (1, d);
        board.connect (d, 2);
    });
    const int own = firstEcho (*p, 300);
    check (std::abs (own - 21600) < 100, "without a DAW it uses the pedal's own tempo", own);

    FixedTempo host;
    host.bpm = 150.0;
    p->setPlayHead (&host);
    p->reset();
    const int followed = firstEcho (*p, 300);
    check (std::abs (followed - 14400) < 100, "with a DAW it follows the DAW tempo", followed);
    check (static_cast<rack::DelayBlock&> (blockOf (*p, "delay")).followsHost(), "the pedal knows the tempo is the DAW's");
    p->setPlayHead (nullptr);
}

// ---- delays, reverbs and modulation ------------------------------------------

static const char* const newPedals[] = { "delay_twin", "delay_ember", "delay_star", "reverb_cloud", "mod_chorus",
                                         "mod_flanger", "mod_phaser", "mod_vibe", "mod_trem", "mod_double" };

static void testNewPedals (const juce::File& out)
{
    for (const auto* key : newPedals)
    {
        auto p = makeRack (48000.0, 256);
        p->edit ([key] (rack::Board& board)
        {
            board.clear();
            const int id = board.add (key, 300, 0);
            board.connect (1, id);
            board.connect (id, 2);
        });
        bool finite = true;
        const float peak = run (*p, 48000.0, 400, 256, finite);
        check (finite && peak > 0.05f && peak < 2.0f, (juce::String (key) + ": sounds in the plugin").toRawUTF8(), peak);

        // settings survive saving and loading the session
        auto& block = blockOf (*p, key);
        const auto& param = block.info.params[1];
        block.set (param.id, param.max);
        juce::MemoryBlock state;
        p->getStateInformation (state);
        auto q = makeRack (48000.0, 256);
        q->setStateInformation (state.getData(), (int) state.getSize());
        check (nodeOfType (*q, key) != 0 && blockOf (*q, key).get (param.id) == param.max,
               (juce::String (key) + ": is saved with the session").toRawUTF8());
    }

    // a modulation follows the DAW tempo too
    auto p = makeRack (48000.0, 256);
    p->edit ([] (rack::Board& board)
    {
        board.clear();
        const int id = board.add ("mod_trem", 300, 0);
        board.find (id)->block->set ("sync", 1);
        board.find (id)->block->set ("division", 5);        // one sweep per beat
        board.connect (1, id);
        board.connect (id, 2);
    });
    FixedTempo host;
    host.bpm = 90.0;
    p->setPlayHead (&host);
    bool finite = true;
    run (*p, 48000.0, 10, 256, finite);
    const auto& trem = static_cast<rack::SweepBlock&> (blockOf (*p, "mod_trem"));
    check (std::abs (trem.rateHz() - 1.5f) < 1.0e-4f, "synced tremolo follows the DAW tempo (Hz)", trem.rateHz());
    p->setPlayHead (nullptr);

    // a picture of every new pedal, to check the layouts
    p->edit ([] (rack::Board& board)
    {
        board.clear();
        const char* keys[] = { "delay", "delay_twin", "delay_ember", "delay_star", "reverb_cloud",
                               "mod_chorus", "mod_flanger", "mod_phaser", "mod_vibe", "mod_trem", "mod_double" };
        for (int i = 0; i < 11; ++i)
        {
            const int id = board.add (keys[i], 200.0f + 300.0f * (float) (i % 6), 30.0f + 520.0f * (float) (i / 6));
            if (i == 1) board.find (id)->block->set ("sync", 1);
        }
        board.find (rack::Board::outputId)->x = 1700;
        board.find (rack::Board::outputId)->y = 700;
    });
    std::unique_ptr<juce::AudioProcessorEditor> editor (p->createEditor());
    editor->setSize (1600, 940);
    auto* view = dynamic_cast<ui::BoardView*> (editor->getChildComponent (0));
    if (view != nullptr) view->fit();
    waitFor ([] { return false; }, 200);
    snapshot (*editor, out.getChildFile ("new-pedals.png"));
}

// ---- MIDI ------------------------------------------------------------------

// One block of silence carrying these messages, then the message thread's share.
static void send (RackProcessor& p, std::initializer_list<juce::MidiMessage> messages, int blocksFirst = 0)
{
    juce::AudioBuffer<float> buffer (2, 256);
    juce::MidiBuffer midi;
    for (int i = 0; i < blocksFirst; ++i) { buffer.clear(); p.processBlock (buffer, midi); }
    for (const auto& m : messages) midi.addEvent (m, 0);
    buffer.clear();
    p.processBlock (buffer, midi);
    p.handleMidiRequests();
}

static juce::MidiMessage cc (int number, int value)   { return juce::MidiMessage::controllerEvent (1, number, value); }

static void testMidi (const juce::File& out)
{
    const auto folder = out.getChildFile ("midi");
    folder.deleteRecursively();
    folder.createDirectory();

    auto p = makeRack (48000.0, 256);
    p->settingsFile = folder.getChildFile ("settings.json");
    p->tone3000.library = folder.getChildFile ("Models");
    p->loadSettings();
    p->presetFolder().createDirectory();
    check (p->acceptsMidi(), "the plugin takes MIDI");

    p->edit ([] (rack::Board& board)
    {
        board.clear();
        const int d = board.add ("delay_twin", 300, 0);
        const int c = board.add ("mod_chorus", 600, 0);
        board.connect (1, d);
        board.connect (d, c);
        board.connect (c, 2);
    });
    const int delay = nodeOfType (*p, "delay_twin"), chorus = nodeOfType (*p, "mod_chorus");
    auto& twin = blockOf (*p, "delay_twin");

    // learn a footswitch by its press, then use it
    p->learnPedal (delay, "on");
    check (p->isLearning(), "learning waits for the controller");
    send (*p, { cc (20, 127) });
    check (! p->isLearning() && p->board.mapping (delay, "on") != nullptr, "learning assigns the switch");
    check (twin.get ("on") == 1.0f, "learning itself changes nothing");
    send (*p, { cc (20, 0) });
    check (twin.get ("on") == 1.0f, "letting go of a momentary switch changes nothing");
    send (*p, { cc (20, 127) });
    check (twin.get ("on") == 0.0f, "a press turns the pedal off");
    send (*p, { cc (20, 0) });
    send (*p, { cc (20, 127) });
    check (twin.get ("on") == 1.0f, "the next press turns it on again");

    p->edit ([delay] (rack::Board& b) { b.mapping (delay, "on")->follow = true; });
    send (*p, { cc (20, 0) });
    check (twin.get ("on") == 0.0f, "a latching switch can be followed");
    send (*p, { cc (20, 127) });
    check (twin.get ("on") == 1.0f, "and followed back");

    // an expression pedal on a knob
    p->learnPedal (delay, "mix");
    send (*p, { juce::MidiMessage::noteOn (1, 40, 1.0f) });
    check (p->isLearning(), "a knob waits for a CC, not a note");
    send (*p, { cc (11, 10) });
    send (*p, { cc (11, 127) });
    check (std::abs (twin.get ("mix") - 1.0f) < 0.001f, "heel to toe reaches the top", twin.get ("mix"));
    send (*p, { cc (11, 0) });
    check (twin.get ("mix") == 0.0f, "and the bottom", twin.get ("mix"));
    p->edit ([delay] (rack::Board& b) { auto* m = b.mapping (delay, "mix"); m->heel = 0.6f; m->toe = 0.2f; });
    send (*p, { cc (11, 0) });
    const float heel = twin.get ("mix");
    send (*p, { cc (11, 127) });
    check (std::abs (heel - 0.6f) < 0.001f && std::abs (twin.get ("mix") - 0.2f) < 0.001f, "a limited range, reversed", heel);

    p->learnPedal (delay, "side");
    send (*p, { cc (12, 0) });
    send (*p, { cc (12, 127) });
    check (twin.get ("side") == 4.0f, "a CC steps through a list of choices", twin.get ("side"));

    // a note can work a switch, and one switch can work two pedals
    p->learnPedal (chorus, "on");
    send (*p, { cc (20, 127) });
    const float a = twin.get ("on"), b = blockOf (*p, "mod_chorus").get ("on");
    send (*p, { cc (20, 127) });
    check (twin.get ("on") != a || blockOf (*p, "mod_chorus").get ("on") != b, "one switch can work two pedals");

    // saved with the preset, dropped with the pedal
    const auto first = p->presetFolder().getChildFile ("1 verse.stompboard");
    check (p->savePreset (first), "preset saved");
    p->edit ([chorus] (rack::Board& board) { board.remove (chorus); });
    check (p->board.mapping (chorus, "on") == nullptr && p->board.midi.size() == 3, "removing a pedal drops its assignments");
    check (p->loadPreset (first) && p->board.midi.size() == 4, "a preset brings its assignments back", (double) p->board.midi.size());

    p->edit ([] (rack::Board& board) { board.clear(); board.connect (1, 2); board.add ("gate", 0, 0); });
    const auto second = p->presetFolder().getChildFile ("2 chorus.stompboard");
    p->savePreset (second);

    // presets from the floor
    send (*p, { juce::MidiMessage::programChange (1, 0) });
    check (p->currentPreset == first && nodeOfType (*p, "delay_twin") != 0, "program 1 loads the first preset");
    send (*p, { juce::MidiMessage::programChange (1, 1) });
    check (p->currentPreset == second && nodeOfType (*p, "delay_twin") == 0, "program 2 loads the second");
    send (*p, { juce::MidiMessage::programChange (1, 9) });
    check (p->currentPreset == second, "a program with no preset is ignored");

    p->learnGlobal (rack::MidiAction::nextPreset);
    send (*p, { cc (30, 127) });
    p->learnGlobal (rack::MidiAction::mute);
    send (*p, { juce::MidiMessage::noteOn (1, 36, 1.0f) });
    send (*p, { cc (30, 127) });
    check (p->currentPreset == first, "next preset wraps round");
    send (*p, { juce::MidiMessage::noteOn (1, 36, 1.0f) });
    check (p->isMuted(), "a note mutes");
    bool finite = true;
    check (run (*p, 48000.0, 20, 256, finite) == 0.0f, "muted is silent");
    send (*p, { juce::MidiMessage::noteOff (1, 36) });
    send (*p, { juce::MidiMessage::noteOn (1, 36, 1.0f) });
    check (run (*p, 48000.0, 20, 256, finite) > 0.05f && ! p->isMuted(), "and unmutes");

    // tap tempo: taps half a second apart are 120 BPM
    p->learnGlobal (rack::MidiAction::tapTempo);
    send (*p, { cc (31, 127) });
    for (int i = 0; i < 4; ++i) send (*p, { cc (31, 127) }, 93);      // 94 blocks = 0.501 s
    check (std::abs (p->tappedTempo() - 119.68) < 0.5, "tapping sets the tempo", p->tappedTempo());
    check (blockOf (*p, "delay_twin").get ("sync") == 1.0f
               && std::abs (blockOf (*p, "delay_twin").get ("bpm") - (float) p->tappedTempo()) < 0.01f,
           "the delay follows the tapped tempo");
    check (blockOf (*p, "mod_chorus").get ("sync") == 0.0f, "a chorus keeps its own speed unless synced");

    // the rig's footswitches outlive the app
    auto again = makeRack (48000.0, 256);
    again->settingsFile = p->settingsFile;
    again->loadSettings();
    check (again->actionSource (rack::MidiAction::nextPreset).number == 30, "rig footswitches are remembered");
    again->saveKey ("t3k_pub_test");
    again->loadSettings();
    check (again->actionSource (rack::MidiAction::nextPreset).number == 30 && again->loadKey() == "t3k_pub_test",
           "saving the TONE3000 key keeps them");

    // the screen follows, and shows what is assigned
    std::unique_ptr<juce::AudioProcessorEditor> editor (p->createEditor());
    editor->setSize (1320, 840);
    p->learnPedal (nodeOfType (*p, "delay_twin"), "feedback");
    waitFor ([] { return false; }, 300);
    snapshot (*editor, out.getChildFile ("midi-learn.png"));
    p->cancelLearn();
}

// ---- tuner and graphic EQ --------------------------------------------------

static void testTunerAndEq (const juce::File& out)
{
    const auto folder = out.getChildFile ("tuner");
    folder.deleteRecursively();
    folder.createDirectory();

    auto p = makeRack (48000.0, 256);
    p->settingsFile = folder.getChildFile ("settings.json");
    p->loadSettings();
    p->edit ([] (rack::Board& board)
    {
        board.clear();
        const int eq = board.add ("eq_graphic", 420, 60);
        board.connect (1, eq);
        board.connect (eq, 2);
    });
    auto& eq = blockOf (*p, "eq_graphic");

    bool finite = true;
    const float flat = run (*p, 48000.0, 200, 256, finite);
    eq.set ("b250", 12.0f);                 // the test tone is 220 Hz
    const float lifted = run (*p, 48000.0, 200, 256, finite);
    check (finite && lifted > flat * 2.5f, "the EQ pedal lifts what its slider covers", lifted / flat);
    eq.set ("b250", -12.0f);
    eq.set ("level", 3.0f);
    const auto file = folder.getChildFile ("eq.stompboard");
    p->savePreset (file);
    eq.set ("b250", 0.0f);
    p->loadPreset (file);
    check (blockOf (*p, "eq_graphic").get ("b250") == -12.0f && blockOf (*p, "eq_graphic").get ("level") == 3.0f,
           "its sliders are saved with the preset");

    std::unique_ptr<juce::AudioProcessorEditor> editor (p->createEditor());
    editor->setSize (1320, 840);
    for (const auto& band : { std::pair<const char*, float> { "b31", -6.0f }, { "b62", 2.0f }, { "b125", 4.0f }, { "b500", -4.0f },
                              { "b1k", 3.0f }, { "b2k", 6.0f }, { "b4k", 8.0f }, { "b8k", 3.0f }, { "b16k", -9.0f } })
        blockOf (*p, "eq_graphic").set (band.first, band.second);
    p->sendChangeMessage();
    waitFor ([] { return false; }, 300);
    snapshot (*editor, out.getChildFile ("eq.png"));

    // the tuner, opened from the floor, with an A string that is a little sharp
    p->learnGlobal (rack::MidiAction::tuner);
    send (*p, { cc (40, 127) });
    check (! p->isTunerOpen(), "assigning the tuner switch does not open it");
    send (*p, { cc (40, 127) });
    check (p->isTunerOpen(), "the footswitch opens the tuner");

    const double played = 110.0 * std::pow (2.0, 9.0 / 1200.0);
    juce::AudioBuffer<float> buffer (2, 256);
    juce::MidiBuffer midi;
    float loudest = 0.0f;
    juce::int64 t = 0;
    for (int b = 0; b < 120; ++b)
    {
        for (int i = 0; i < 256; ++i, ++t)
        {
            float v = 0.0f;
            for (int h = 1; h <= 3; ++h)
                v += 0.1f / (float) h * (float) std::sin (2.0 * juce::MathConstants<double>::pi * played * h * (double) t / 48000.0);
            buffer.setSample (0, i, v);
            buffer.setSample (1, i, 0.0f);      // the guitar is on input 1 only
        }
        p->processBlock (buffer, midi);
        if (b > 10) loudest = juce::jmax (loudest, buffer.getMagnitude (0, 256));
    }
    check (loudest == 0.0f, "the rig is muted while tuning", loudest);

    ui::TunerView view (*p);
    view.setSize (1320, 784);
    view.setVisible (true);
    view.listen();
    check (view.noteName() == "A" && view.octave() == 2, "the tuner names the note", view.octave());
    check (std::abs (view.cents() - 9.0) < 0.5, "and how far out it is", view.cents());

    waitFor ([] { return false; }, 300);
    snapshot (*editor, out.getChildFile ("tuner.png"));
    p->setTuningSilent (false);
    check (run (*p, 48000.0, 20, 256, finite) > 0.01f, "sound can be left on while tuning");
    p->setTuningSilent (true);
    send (*p, { cc (40, 127) });
    check (! p->isTunerOpen() && run (*p, 48000.0, 20, 256, finite) > 0.01f, "pressing again closes it and the sound returns");

    p->setTunerOpen (true);
    editor.reset();
    check (! p->isTunerOpen(), "closing the window cannot leave the rig muted");

    p->setTunerA4 (442.0);
    auto again = makeRack (48000.0, 256);
    again->settingsFile = p->settingsFile;
    again->loadSettings();
    check (again->tunerA4() == 442.0 && again->isTuningSilent(), "tuner settings are remembered", again->tunerA4());
}

// ASIO only has to be offered here; no driver is opened.
static void testAsio()
{
    juce::AudioDeviceManager manager;
    juce::OwnedArray<juce::AudioIODeviceType> types;
    manager.createAudioDeviceTypes (types);
    for (auto* type : types)
        if (type->getTypeName() == "ASIO")
        {
            type->scanForDevices();
            const auto names = type->getDeviceNames();
            for (const auto& name : names) std::printf ("      ASIO driver: %s\n", name.toRawUTF8());
            check (true, "ASIO is built in", names.size());
            return;
        }
    check (false, "ASIO is built in");
}

// ---- interface ------------------------------------------------------------

static juce::MouseEvent mouse (juce::Component& target, juce::Point<int> at, juce::Point<int> down, bool dragged)
{
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(), at.toFloat(),
             juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier),
             juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
             juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX,
             juce::MouseInputSource::defaultTiltY, &target, &target, now, down.toFloat(), now, 1, dragged };
}

static void drag (ui::Pedal& pedal, juce::Point<int> from, juce::Point<int> by)
{
    pedal.mouseDown (mouse (pedal, from, from, false));
    const auto origin = pedal.getPosition();
    pedal.mouseDrag (mouse (pedal, from + by, from, true));
    // the pedal may have moved under the pointer, so give the release in its new coordinates
    const auto moved = pedal.getPosition() - origin;
    pedal.mouseUp (mouse (pedal, from + by - moved, from - moved, true));
}

static ui::Pedal* findPedal (juce::Component& root, const juce::String& key)
{
    if (auto* p = dynamic_cast<ui::Pedal*> (&root))
        if (p->key == key) return p;
    for (auto* child : root.getChildren())
        if (auto* found = findPedal (*child, key)) return found;
    return nullptr;
}

static void testInterface (const juce::File& out, const juce::File& models)
{
    auto p = makeRack (48000.0, 256);
    p->loadFile (nodeOfType (*p, "amp"), models.getChildFile ("wavenet.nam"));
    for (const char* key : { "od_mid", "delay" }) blockOf (*p, key).set ("on", 1);

    std::unique_ptr<juce::AudioProcessorEditor> editor (p->createEditor());
    editor->setSize (1320, 840);
    static_cast<ui::RackEditor*> (editor.get())->resized();
    snapshot (*editor, out.getChildFile ("editor.png"));

    auto* fuzz = findPedal (*editor, "od_mid");
    check (fuzz != nullptr, "the drive pedal is on screen");
    if (fuzz == nullptr) return;
    const int id = fuzz->id;
    const float x = p->board.find (id)->x, y = p->board.find (id)->y;
    drag (*fuzz, { fuzz->getWidth() / 2, fuzz->getHeight() / 2 + 40 }, { 90, 130 });
    check (p->board.find (id)->x == x + 90 && p->board.find (id)->y == y + 130, "dragging a pedal moves it on the board",
           p->board.find (id)->x - x);

    // patch fuzz straight to the output by dragging from its jack
    auto* output = findPedal (*editor, "output");
    const rack::Cable wanted { id, rack::Board::outputId };
    const auto before = p->board.cables.size();
    const auto target = output->getBounds().getCentre() - fuzz->getPosition();
    fuzz->mouseDown (mouse (*fuzz, fuzz->outputJack(), fuzz->outputJack(), false));
    fuzz->mouseDrag (mouse (*fuzz, target, fuzz->outputJack(), true));
    fuzz->mouseUp (mouse (*fuzz, target, fuzz->outputJack(), true));
    check (p->board.cables.size() == before + 1
               && std::find (p->board.cables.begin(), p->board.cables.end(), wanted) != p->board.cables.end(),
           "dragging from a jack adds a cable");

    // the footswitch and a knob reach the audio side
    for (auto* child : fuzz->getChildren())
        if (auto* s = dynamic_cast<ui::Footswitch*> (child))
        {
            s->setToggleState (false, juce::dontSendNotification);
            s->onClick();
        }
    check (p->board.find (id)->block->get ("on") == 0.0f, "the footswitch bypasses the pedal");

    auto* view = dynamic_cast<ui::BoardView*> (editor->getChildComponent (0));
    check (view != nullptr, "the board view is there");
    if (view != nullptr)
    {
        const auto count = p->board.nodes.size();
        view->addAtEnd ("gate");
        check (p->board.nodes.size() == count + 1 && p->board.reaches (nodeOfType (*p, "gate"), rack::Board::outputId),
               "adding from the toolbar patches the pedal in");
        view->fit();
        snapshot (*editor, out.getChildFile ("editor-edited.png"));
    }
    editor->setSize (900, 600);
    snapshot (*editor, out.getChildFile ("editor-small.png"));

    p->edit ([] (rack::Board& board)
    {
        board.clear();
        const char* keys[] = { "od_clear", "od_blues", "od_gilded", "od_mid", "od_open", "od_day",
                               "boost_clean", "boost_treble", "boost_solo", "delay" };
        int previous = rack::Board::inputId;
        for (int i = 0; i < 10; ++i)
        {
            const int id = board.add (keys[i], 210.0f + 250.0f * (float) (i % 5), 40.0f + 540.0f * (float) (i / 5));
            board.connect (previous, id);
            previous = id;
        }
        board.connect (previous, rack::Board::outputId);
        board.find (rack::Board::outputId)->x = 1500;
        board.find (rack::Board::outputId)->y = 690;
        board.find (previous)->block->set ("sync", 1);
    });
    editor->setSize (1500, 1000);
    if (view != nullptr) { view->refresh(); view->fit(); }
    waitFor ([] { return false; }, 200);
    snapshot (*editor, out.getChildFile ("drives.png"));
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto cwd = juce::File::getCurrentWorkingDirectory();
    const auto out = cwd.getChildFile (argc > 1 ? argv[1] : "check");
    const auto models = cwd.getChildFile (argc > 2 ? argv[2] : "third_party/NeuralAmpModelerCore/example_models");
    out.createDirectory();

    testRouting();
    testAmp (models);
    testImpulsesAndState (out, models);
    testLiveEditing();
    testTone3000 (out, models);
    testTempo();
    testNewPedals (out);
    testMidi (out);
    testAsio();
    testTunerAndEq (out);
    testBuiltInBrowser (out, models);
    testInterface (out, models);

    std::printf ("\n%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
