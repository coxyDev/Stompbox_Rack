// TONE3000 "select" flow (OAuth with PKCE): the user browses TONE3000 (inside
// the plugin window, or in their web browser), picks a tone, and it comes back
// to a one-off local address. Only the files the user then chooses are
// downloaded. The access token stays in memory.
#pragma once
#include <juce_cryptography/juce_cryptography.h>
#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace tone3000
{
struct Model
{
    juce::String id, name, url, size, architecture;
};

struct Tone
{
    juce::String id, title, creator, gear, format, license, pageUrl;
    std::vector<Model> models;
};

enum class Want { amp, cab, space };

class Client final : private juce::Thread, public juce::ChangeBroadcaster
{
public:
    enum class State { idle, browsing, choosing, downloading, done, failed };

    Client() : juce::Thread ("TONE3000") {}
    ~Client() override  { cancel(); }

    // Tests point these somewhere local.
    juce::String origin = "https://www.tone3000.com";
    // Set to open the sign-in page yourself; otherwise the window shows signInAddress().
    std::function<void (const juce::URL&)> openBrowser;
    juce::File library = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                             .getChildFile ("Stompbox Rack").getChildFile ("Library");

    static bool looksLikePublishableKey (const juce::String& key)
    {
        return key.startsWith ("t3k_pub_") && key.length() > 12 && ! key.containsAnyOf (" \t\r\n&?#");
    }

    // ---- called from the message thread ---------------------------------

    // Starts the sign-in. 'target' is an id the caller uses to know who asked.
    void browse (const juce::String& publishableKey, Want want, int target)
    {
        cancel();
        key = publishableKey;
        wanted = want;
        targetId = target;
        { const juce::ScopedLock l (lock); address.clear(); }
        job = Job::browse;
        set (State::browsing);
        startThread();
    }

    // Downloads one model of the picked tone.
    void download (int modelIndex)
    {
        stop();
        {
            const juce::ScopedLock l (lock);
            if (modelIndex < 0 || modelIndex >= (int) picked.models.size()) return;
            chosen = picked.models[(size_t) modelIndex];
        }
        job = Job::download;
        set (State::downloading);
        startThread();
    }

    void cancel()
    {
        stop();
        token.clear();
        set (State::idle);
    }

    State state() const                 { const juce::ScopedLock l (lock); return current; }
    juce::String error() const          { const juce::ScopedLock l (lock); return message; }
    Tone tone() const                   { const juce::ScopedLock l (lock); return picked; }
    juce::File downloaded() const       { const juce::ScopedLock l (lock); return result; }
    int target() const                  { return targetId; }
    // the page to show while browsing; empty until the local port is ready
    juce::String signInAddress() const  { const juce::ScopedLock l (lock); return address; }

    // Who made a downloaded file, from the note saved beside it.
    static juce::String creditFor (const juce::File& file)
    {
        const auto note = juce::JSON::parse (file.getSiblingFile (file.getFileName() + ".credit.json"));
        const auto creator = note.getProperty ("creator", {}).toString();
        if (creator.isEmpty()) return {};
        return "TONE3000  by " + creator;
    }

private:
    enum class Job { browse, download };

    void set (State s, const juce::String& why = {})
    {
        { const juce::ScopedLock l (lock); current = s; message = why; }
        sendChangeMessage();
    }

    void fail (const juce::String& why)
    {
        if (! threadShouldExit()) set (State::failed, why);
    }

    void stop()
    {
        signalThreadShouldExit();
        stopThread (20000);
    }

    void run() override
    {
        if (job == Job::browse) runBrowse();
        else runDownload();
    }

    static juce::String base64Url (const juce::MemoryBlock& data)
    {
        return juce::Base64::toBase64 (data.getData(), data.getSize())
                 .replaceCharacter ('+', '-').replaceCharacter ('/', '_')
                 .upToFirstOccurrenceOf ("=", false, false);
    }

    static juce::String randomText (int bytes)
    {
        // verifier and state must be unguessable: mix the system UUIDs
        juce::MemoryBlock seed;
        for (int i = 0; i < 4; ++i)
        {
            const juce::Uuid id;
            seed.append (id.getRawData(), 16);
        }
        const auto digest = juce::SHA256 (seed).getRawData();
        return base64Url (juce::MemoryBlock (digest.getData(), (size_t) bytes));
    }

    void runBrowse()
    {
        juce::StreamingSocket listener;
        if (! listener.createListener (0, "127.0.0.1"))
            return fail ("Could not open a local port for the sign-in");

        const auto redirect = "http://127.0.0.1:" + juce::String (listener.getBoundPort()) + "/callback";
        const auto verifier = randomText (32);
        const auto stateText = randomText (16);
        const auto digest = juce::SHA256 (verifier.toRawUTF8(), verifier.getNumBytesAsUTF8()).getRawData();

        const char* gears = wanted == Want::amp ? "amp_amp-cab_pedal" : wanted == Want::cab ? "cab" : "space";
        const auto page = juce::URL (origin + "/api/v1/oauth/authorize")
                              .withParameter ("client_id", key)
                              .withParameter ("redirect_uri", redirect)
                              .withParameter ("response_type", "code")
                              .withParameter ("code_challenge", base64Url (digest))
                              .withParameter ("code_challenge_method", "S256")
                              .withParameter ("state", stateText)
                              .withParameter ("prompt", "select_tone")
                              .withParameter ("gears", gears)
                              .withParameter ("format", wanted == Want::amp ? "nam" : "ir")
                              .withParameter ("menubar", "true");     // gives the page a close button
        { const juce::ScopedLock l (lock); address = page.toString (true); }
        sendChangeMessage();
        if (openBrowser) openBrowser (page);

        juce::StringPairArray reply;
        if (! waitForReply (listener, reply))
            return fail ("Timed out waiting for the browser");

        if (reply["state"] != stateText)    return fail ("The sign-in reply did not match; try again");
        if (reply["code"].isEmpty())
        {
            if (reply["canceled"] == "true") return set (State::idle);
            return fail (reply["error"].isNotEmpty() ? "TONE3000: " + reply["error"] : "No sign-in code came back");
        }

        juce::var tokens;
        juce::String why;
        const auto form = "grant_type=authorization_code&code=" + juce::URL::addEscapeChars (reply["code"], true)
                        + "&code_verifier=" + verifier
                        + "&redirect_uri=" + juce::URL::addEscapeChars (redirect, true)
                        + "&client_id=" + juce::URL::addEscapeChars (key, true);
        if (! request (juce::URL (origin + "/api/v1/oauth/token").withPOSTData (form), true, tokens, why))
            return fail ("Sign-in failed: " + why);
        token = tokens.getProperty ("access_token", {}).toString();
        if (token.isEmpty()) return fail ("Sign-in failed: no token");

        const auto toneId = reply["tone_id"];
        if (toneId.isEmpty() || ! toneId.containsOnly ("0123456789abcdefABCDEF-"))
            return fail ("No tone was picked");

        juce::var info;
        if (! request (juce::URL (origin + "/api/v1/tones/" + toneId), false, info, why))
            return fail ("Could not read the tone: " + why);

        Tone tone;
        tone.id = toneId;
        tone.title = info.getProperty ("title", "Untitled").toString();
        const auto user = info.getProperty ("user", {});
        tone.creator = user.getProperty ("display_name", {}).toString();
        if (tone.creator.isEmpty()) tone.creator = user.getProperty ("username", "unknown").toString();
        tone.gear = info.getProperty ("gear", {}).toString();
        tone.format = info.getProperty ("format", {}).toString();
        tone.license = info.getProperty ("license", {}).toString();
        tone.pageUrl = info.getProperty ("url", {}).toString();

        // the list is filtered by model architecture, so ask for each kind
        juce::StringArray wantedKinds;
        if (wanted == Want::amp) wantedKinds = { "2", "1" };
        else                     wantedKinds = { "", "1", "custom" };

        for (const auto& kind : wantedKinds)
        {
            if (threadShouldExit()) return;
            auto url = juce::URL (origin + "/api/v1/models").withParameter ("tone_id", toneId)
                                                             .withParameter ("page_size", "100");
            if (kind.isNotEmpty()) url = url.withParameter ("architecture", kind);
            juce::var list;
            if (! request (url, false, list, why))
            {
                if (tone.models.empty()) return fail ("Could not list the files: " + why);
                break;
            }
            if (const auto* items = list.getProperty ("data", {}).getArray())
                for (const auto& item : *items)
                {
                    Model m { item.getProperty ("id", {}).toString(), item.getProperty ("name", "model").toString(),
                              item.getProperty ("model_url", {}).toString(), item.getProperty ("size", {}).toString(),
                              item.getProperty ("architecture_version", {}).toString() };
                    const bool seen = std::any_of (tone.models.begin(), tone.models.end(),
                                                   [&m] (const Model& o) { return o.id == m.id; });
                    if (! seen && m.url.isNotEmpty()) tone.models.push_back (m);
                }
            if (wanted != Want::amp && ! tone.models.empty()) break;
        }
        if (tone.models.empty()) return fail ("That tone has no files this can load");

        { const juce::ScopedLock l (lock); picked = tone; }
        set (State::choosing);
    }

    // Waits for the browser to call back on the local port.
    bool waitForReply (juce::StreamingSocket& listener, juce::StringPairArray& reply)
    {
        const auto giveUp = juce::Time::getMillisecondCounter() + 10 * 60 * 1000;
        while (! threadShouldExit() && juce::Time::getMillisecondCounter() < giveUp)
        {
            const int ready = listener.waitUntilReady (true, 100);
            if (ready < 0) return false;
            if (ready == 0) continue;
            std::unique_ptr<juce::StreamingSocket> connection (listener.waitForNextConnection());
            if (connection == nullptr || connection->waitUntilReady (true, 3000) != 1) continue;

            char buffer[8192] = {};
            const int got = connection->read (buffer, sizeof (buffer) - 1, false);
            if (got <= 0) continue;
            const auto line = juce::String::fromUTF8 (buffer, got).upToFirstOccurrenceOf ("\r\n", false, false);
            const auto path = line.fromFirstOccurrenceOf ("GET ", false, false).upToFirstOccurrenceOf (" ", false, false);
            const bool ours = path.startsWith ("/callback?");

            const juce::String body = ours ? "<!doctype html><meta charset=utf-8><title>Stompbox Rack</title>"
                                             "<body style=\"font-family:sans-serif;padding:3em\">"
                                             "<h2>Done</h2><p>You can close this tab and go back to Stompbox Rack.</p>"
                                           : "Not found";
            const auto response = juce::String ("HTTP/1.1 ") + (ours ? "200 OK" : "404 Not Found")
                                + "\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\nContent-Length: "
                                + juce::String ((int) body.getNumBytesAsUTF8()) + "\r\n\r\n" + body;
            connection->write (response.toRawUTF8(), (int) response.getNumBytesAsUTF8());
            if (! ours) continue;

            for (const auto& pair : juce::StringArray::fromTokens (path.fromFirstOccurrenceOf ("?", false, false), "&", ""))
                reply.set (juce::URL::removeEscapeChars (pair.upToFirstOccurrenceOf ("=", false, false)),
                           juce::URL::removeEscapeChars (pair.fromFirstOccurrenceOf ("=", false, false)));
            return true;
        }
        return false;
    }

    std::unique_ptr<juce::InputStream> open (const juce::URL& url, bool post, int& status)
    {
        juce::String headers = "Accept: application/json\r\n";
        if (post) headers << "Content-Type: application/x-www-form-urlencoded\r\n";
        if (token.isNotEmpty()) headers << "Authorization: Bearer " << token << "\r\n";
        return url.createInputStream (juce::URL::InputStreamOptions (post ? juce::URL::ParameterHandling::inPostData
                                                                          : juce::URL::ParameterHandling::inAddress)
                                          .withExtraHeaders (headers)
                                          .withConnectionTimeoutMs (15000)
                                          .withStatusCode (&status));
    }

    bool request (const juce::URL& url, bool post, juce::var& out, juce::String& why)
    {
        int status = 0;
        auto stream = open (url, post, status);
        if (stream == nullptr) { why = "no connection"; return false; }
        const auto text = stream->readEntireStreamAsString();
        if (status < 200 || status > 299)
        {
            why = status == 429 ? "too many requests, wait a minute" : "server said " + juce::String (status);
            return false;
        }
        out = juce::JSON::parse (text);
        if (! out.isObject()) { why = "unreadable reply"; return false; }
        return true;
    }

    static juce::String safeName (const juce::String& text)
    {
        auto name = juce::File::createLegalFileName (text).removeCharacters (".").trim();
        return name.isEmpty() ? "untitled" : name.substring (0, 60).trim();
    }

    void runDownload()
    {
        Tone tone;
        Model model;
        { const juce::ScopedLock l (lock); tone = picked; model = chosen; }

        // Whatever host the listing names, the token only ever goes to 'origin'.
        const auto afterScheme = model.url.fromFirstOccurrenceOf ("://", false, false);
        const auto path = afterScheme.fromFirstOccurrenceOf ("/", true, false);
        if (path.isEmpty()) return fail ("The download address was not usable");

        int status = 0;
        auto stream = open (juce::URL::createWithoutParsing (origin + path), false, status);
        if (stream == nullptr || status < 200 || status > 299)
            return fail ("Download failed (" + juce::String (status) + ")");

        juce::MemoryOutputStream data;
        constexpr juce::int64 limit = 64 * 1024 * 1024;
        while (! stream->isExhausted())
        {
            if (threadShouldExit()) return;
            if (data.writeFromInputStream (*stream, 65536) <= 0) break;
            if ((juce::int64) data.getDataSize() > limit) return fail ("That file is too large");
        }

        // name the file by what it actually is
        const auto* bytes = static_cast<const char*> (data.getData());
        const auto size = data.getDataSize();
        const char* extension = nullptr;
        if (size > 4 && std::memcmp (bytes, "RIFF", 4) == 0)        extension = ".wav";
        else if (size > 4 && std::memcmp (bytes, "fLaC", 4) == 0)   extension = ".flac";
        else if (size > 4 && std::memcmp (bytes, "FORM", 4) == 0)   extension = ".aif";
        else if (size > 2 && bytes[0] == '{')                       extension = ".nam";
        if (extension == nullptr || (wanted == Want::amp) != (juce::String (extension) == ".nam"))
            return fail ("The download was not a file this pedal can load");

        const auto folder = library.getChildFile (safeName (tone.title));
        if (! folder.createDirectory()) return fail ("Could not create " + folder.getFullPathName());
        const auto file = folder.getChildFile (safeName (model.name) + " " + safeName (model.id) + extension);
        if (! file.replaceWithData (bytes, size)) return fail ("Could not save the file");

        auto* credit = new juce::DynamicObject();
        credit->setProperty ("source", "TONE3000");
        credit->setProperty ("title", tone.title);
        credit->setProperty ("creator", tone.creator);
        credit->setProperty ("license", tone.license);
        credit->setProperty ("page", tone.pageUrl);
        file.getSiblingFile (file.getFileName() + ".credit.json")
            .replaceWithText (juce::JSON::toString (juce::var (credit)));

        { const juce::ScopedLock l (lock); result = file; }
        set (State::done);
    }

    juce::CriticalSection lock;
    State current = State::idle;
    juce::String message, key, token, address;
    Tone picked;
    Model chosen;
    juce::File result;
    Job job = Job::browse;
    Want wanted = Want::amp;
    int targetId = 0;
};
} // namespace tone3000
