// TONE3000 against a stand-in for its server: signing in, what goes where, and what is written. No network.
#include "Harness.h"
#include "ui/Tone3000Panel.h"
#include <juce_cryptography/juce_cryptography.h>
#include "Platform.h" // after JUCE: windows.h has macros like "small"

namespace
{
bool pumpUntil (std::function<bool()> done, int timeoutMs = 5000)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
    while (! done())
    {
        dispatchPendingMessages();
        if (juce::Time::getMillisecondCounter() > end)
            return false;
        juce::Thread::sleep (2);
    }
    return true;
}

juce::String parameter (const juce::String& url, const juce::String& name)
{
    const juce::URL u (url);
    const auto i = u.getParameterNames().indexOf (name);
    return i >= 0 ? u.getParameterValues()[i] : juce::String();
}

/** As the browser does it. */
juce::String knock (int port, const juce::String& path)
{
    juce::StreamingSocket s;
    if (! s.connect ("127.0.0.1", port, 2000))
        return {};
    const auto ask = "GET " + path + " HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n";
    s.write (ask.toRawUTF8(), (int) ask.getNumBytesAsUTF8());
    juce::MemoryBlock got;
    char part[512];
    while (s.waitUntilReady (true, 3000) == 1)
    {
        const auto n = s.read (part, sizeof (part), false);
        if (n <= 0)
            break;
        got.append (part, (size_t) n);
    }
    return got.toString();
}

const char* const tone = R"({"id":42,"title":"Twin: \"clean\" / ..\\..","description":"Two mics","images":["https://assets.tone3000.com/a.jpg"],"license":"cc-by","format":"nam","gear":"amp-cab","url":"https://www.tone3000.com/tones/twin-42","user":{"username":"kim","display_name":null,"avatar_url":null}})";

/** Answers as tone3000.com/api says, and keeps what it was asked. */
struct Server
{
    juce::CriticalSection lock;
    std::vector<Tone3000::Request> asked;
    juce::String challenge, token = "first";
    int refreshes = 0;
    bool refuseRefresh = false, offline = false;
    juce::MemoryBlock file { "{\"version\":\"0.7\"}", 17 };

    Tone3000::Response answer (const Tone3000::Request& r)
    {
        const juce::ScopedLock sl (lock);
        asked.push_back (r);
        const auto say = [] (int status, const juce::String& text) { return Tone3000::Response { status, { text.toRawUTF8(), text.getNumBytesAsUTF8() }, {} }; };
        if (offline)
            return {};
        if (r.url.endsWith ("/oauth/token"))
        {
            const auto field = [&r] (const juce::String& n) { return juce::URL::removeEscapeChars (("&" + r.form).fromFirstOccurrenceOf ("&" + n + "=", false, false).upToFirstOccurrenceOf ("&", false, false)); };
            if (field ("client_id") != "t3k_pub_abcdef123")
                return say (400, "{\"error\":\"invalid_client\"}");
            if (field ("grant_type") == "authorization_code")
            {
                const auto v = field ("code_verifier");
                const auto raw = juce::SHA256 (v.toRawUTF8(), v.getNumBytesAsUTF8()).getRawData();
                const auto is = juce::Base64::toBase64 (raw.getData(), raw.getSize()).replaceCharacters ("+/", "-_").removeCharacters ("=");
                if (field ("code") != "the+code" || is != challenge || ! field ("redirect_uri").startsWith ("http://127.0.0.1:"))
                    return say (400, "{\"error\":\"invalid_grant\"}");
                return say (200, "{\"access_token\":\"first\",\"refresh_token\":\"again-1\",\"expires_in\":3600}");
            }
            ++refreshes;
            if (refuseRefresh || ! field ("refresh_token").startsWith ("again-"))
                return say (400, "{\"error\":\"invalid_grant\"}");
            token = "fresh" + juce::String (refreshes);
            return say (200, "{\"access_token\":\"" + token + "\",\"refresh_token\":\"again-2\",\"expires_in\":3600}");
        }
        if (r.url.contains ("storage.example.com"))
            return { 200, file, {} };
        if (r.url.contains ("assets."))
        {
            juce::Image picture (juce::Image::RGB, 800, 500, true);
            {
                juce::Graphics g (picture);
                g.fillAll (juce::Colours::darkorange);
            } // drawn when it goes
            juce::MemoryOutputStream png;
            juce::PNGImageFormat().writeImageToStream (picture, png);
            return { 200, png.getMemoryBlock(), {} };
        }
        if (r.url.endsWith ("/trending"))
            return say (200, juce::String ("{\"data\":[") + tone + ",{\"id\":43,\"title\":\"x\",\"format\":\"proteus\"},{\"id\":0,\"title\":\"y\",\"format\":\"nam\"},7]}");
        if (r.bearer != token)
            return say (401, {});
        if (r.url.endsWith ("/user"))
            return say (200, "{\"username\":\"player\"}");
        if (r.url.endsWith ("/tones/42"))
            return say (200, tone);
        if (r.url.contains ("/models?"))
            return parameter (r.url, "architecture") == "2" ? say (200, "{\"data\":[]}")
                                                             : say (200, "{\"data\":[{\"id\":7,\"name\":\"Gain 5\",\"model_url\":\"https://www.tone3000.com/api/v1/models/7/file\"},{\"id\":8,\"name\":\"bad\",\"model_url\":\"https://evil.example.com/8\"}]}");
        if (r.url.endsWith ("/models/7/file"))
            return { 302, {}, "https://storage.example.com/7?signature=x" };
        return say (200, "{\"data\":[]}");
    }
    int count() { const juce::ScopedLock sl (lock); return (int) asked.size(); }
};
}

void testTone3000 (const juce::File& snapshots)
{
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (juce::String (u8"Pedalo 톤 ") + juce::Uuid().toString());
    folder.createDirectory();

    for (auto* url : { "https://www.tone3000.com/x", "https://tone3000.com", "https://assets.tone3000.com/a.jpg?b" })
        check (Tone3000::isTheirs (url), juce::String ("TONE3000: theirs is ") + url);
    for (auto* url : { "http://www.tone3000.com/x", "https://tone3000.com.evil.com/", "https://eviltone3000.com/", "https://a@www.tone3000.com/", "https://evil.com/?x=.tone3000.com", "https://evil.com#.tone3000.com", "file:///c:/x", "" })
        check (! Tone3000::isTheirs (url), juce::String ("TONE3000: not theirs is ") + url);

    Server server;
    juce::String opened, error;
    std::optional<Tone3000::Tone> picked;
    std::vector<Tone3000::Tone> listed;
    std::vector<Tone3000::Model> models;
    juce::File file;
    auto answers = 0;
    const auto listen = [&] (Tone3000& t)
    {
        t.send = [&server] (const Tone3000::Request& r) { return server.answer (r); };
        t.openBrowser = [&opened] (const juce::String& url) { opened = url; };
        t.onError = [&] (const juce::String& e) { error = e; ++answers; };
        t.onPicked = [&] (const Tone3000::Tone& x) { picked = x; ++answers; };
        t.onList = [&] (Tone3000::List, const std::vector<Tone3000::Tone>& all) { listed = all; ++answers; };
        t.onModels = [&] (juce::int64, const std::vector<Tone3000::Model>& all) { models = all; ++answers; };
        t.onFile = [&] (const Tone3000::Tone&, const juce::File& f) { file = f; ++answers; };
    };
    const auto wait = [&] (const std::function<void()>& ask) { const auto before = answers; error.clear(); ask(); return pumpUntil ([&] { return answers > before; }); };
    {
        Tone3000 t (folder);
        listen (t);
        check (t.setKey ("t3k_cs_abcdef123456").isNotEmpty() && t.key().isEmpty() && ! folder.getChildFile ("tone3000.xml").loadFileAsString().contains ("t3k_cs"), "TONE3000: the secret key is refused, and not kept");
        check (t.setKey ("hello").isNotEmpty() && t.setKey ("t3k_pub_abc def\"ghi").isNotEmpty() && t.key().isEmpty(), "TONE3000: what isn't a key is refused");
        t.browse();
        check (opened.isEmpty() && ! t.isWaiting(), "TONE3000: nothing opens without a key");
        check (t.setKey (" t3k_pub_abcdef123\n").isEmpty() && t.key() == "t3k_pub_abcdef123", "TONE3000: a publishable key is taken");
        check (wait ([&] { t.load (Tone3000::List::trending); }) && listed.size() == 1 && listed[0].id == 42 && listed[0].creator == "@kim" && listed[0].url.isNotEmpty() && server.asked.back().bearer.isEmpty(), "TONE3000: what is popular, without signing in and without formats that can't be played");

        // Signing in
        t.browse();
        const auto port = juce::URL (parameter (opened, "redirect_uri")).getPort();
        check (t.isWaiting() && opened.startsWith ("https://www.tone3000.com/api/v1/oauth/authorize?") && parameter (opened, "client_id") == "t3k_pub_abcdef123" && parameter (opened, "prompt") == "select_tone"
                   && parameter (opened, "code_challenge_method") == "S256" && parameter (opened, "state").length() == 64 && port > 0, "TONE3000: the browser is sent to their page");
        server.challenge = parameter (opened, "code_challenge");
        const auto asked = server.count();
        check (knock (port, "/favicon.ico").contains ("404") && knock (port, "/callback?code=evil&state=guess&tone_id=1").contains ("404") && knock (port, "/callback?code=evil").contains ("404") && t.isWaiting() && server.count() == asked, "TONE3000: others who knock are turned away");
        juce::String page;
        check (wait ([&] { page = knock (port, "/callback?code=the%2Bcode&tone_id=42&state=" + parameter (opened, "state")); }) && page.contains ("200 OK") && ! page.contains ("the+code"), "TONE3000: the browser comes back");
        check (picked && picked->id == 42 && t.isSignedIn() && t.user() == "player" && ! t.isWaiting() && error.isEmpty(), "TONE3000: signed in, with the tone that was chosen");
        const auto kept = folder.getChildFile ("tone3000.xml").loadFileAsString();
        check (kept.contains ("t3k_pub_abcdef123") && ! kept.contains ("again-1") && ! kept.contains ("first"), "TONE3000: the sign-in isn't kept in plain text");

        // Files
        check (wait ([&] { t.loadModels (*picked); }) && models.size() == 1 && models[0].id == 7, "TONE3000: older models where there are no newer ones, and only from their address");
        if (models.empty())
            return;
        check (wait ([&] { t.download (*picked, models[0]); }) && file.existsAsFile() && file.getFileName() == "Gain 5.nam" && file.getParentDirectory().getParentDirectory() == folder.getChildFile ("TONE3000") && file.loadFileAsString() == "{\"version\":\"0.7\"}", "TONE3000: a file is downloaded to " + file.getRelativePathFrom (folder));
        auto leaked = false;
        for (auto& r : server.asked)
            leaked = leaked || (! Tone3000::isTheirs (r.url) && r.bearer.isNotEmpty()) || r.url.contains ("evil");
        check (! leaked && server.asked.back().url.contains ("storage.example.com"), "TONE3000: the sign-in goes nowhere else, also after a redirect");
        check (file.getSiblingFile ("Credits.txt").loadFileAsString().contains ("@kim\ncc-by\nhttps://www.tone3000.com/tones/twin-42"), "TONE3000: creator and licence stay with the file");
        const auto before = file;
        wait ([&] { t.download (*picked, models[0]); });
        check (file == before, "TONE3000: the same file again is no second one");
        server.file = { "<html>", 6 };
        check (wait ([&] { t.download (*picked, models[0]); }) && error.isNotEmpty() && before.loadFileAsString().contains ("0.7"), "TONE3000: what isn't a model isn't kept");

        // A token that has run out
        server.token = "other";
        check (wait ([&] { t.load (Tone3000::List::favorited); }) && error.isEmpty() && server.refreshes == 1, "TONE3000: a token that has run out is renewed");
        server.offline = true;
        check (wait ([&] { t.load (Tone3000::List::favorited); }) && error.isNotEmpty() && t.isSignedIn(), "TONE3000: without a connection it says so, and stays signed in");
        server.offline = false;
    }
    {
        Tone3000 t (folder);
        listen (t);
        check (t.key() == "t3k_pub_abcdef123" && t.isSignedIn() && t.user() == "player", "TONE3000: key and sign-in are there the next time");
        check (wait ([&] { t.load (Tone3000::List::created); }) && error.isEmpty() && server.refreshes == 2, "TONE3000: ... and work");
        server.token = "other";
        server.refuseRefresh = true;
        check (wait ([&] { t.load (Tone3000::List::created); }) && error.isNotEmpty() && ! t.isSignedIn(), "TONE3000: a sign-in that is over is forgotten");
        check (! Tone3000 (folder).isSignedIn(), "TONE3000: ... for good");
        t.browse();
        t.setKey ({});
        check (t.key().isEmpty() && ! t.isWaiting(), "TONE3000: the key can be removed");
    }

    // The window
    const auto language = language::choice();
    for (auto korean : { true, false })
    {
        language::choose (korean ? language::Choice::korean : language::Choice::english);
        server.refuseRefresh = false;
        server.token = "first";
        Tone3000 t (folder);
        t.setKey ({});
        t.send = [&server] (const Tone3000::Request& r) { return server.answer (r); };
        t.openBrowser = [&opened] (const juce::String& url) { opened = url; };
        Tone3000Panel panel (t, false);
        const auto button = [&panel] (const juce::String& name) -> juce::Button*
        {
            for (auto* c : panel.getChildren())
                if (auto* b = dynamic_cast<juce::Button*> (c); b != nullptr && b->isVisible() && b->getButtonText() == name)
                    return b;
            return nullptr;
        };
        const auto fits = [&panel]
        {
            juce::String bad;
            for (auto* c : panel.getChildren())
                if (c->isVisible())
                {
                    if (! panel.getLocalBounds().contains (c->getBounds()) || c->getBounds().isEmpty())
                        bad << c->getTitle() << c->getBounds().toString() << "; ";
                    for (auto* d : panel.getChildren())
                        if (c < d && d->isVisible() && c->getBounds().intersects (d->getBounds()))
                            bad << c->getTitle() << "/" << d->getTitle() << " overlap; ";
                    if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && juce::GlyphArrangement::getStringWidthInt (panel.getLookAndFeel().getTextButtonFont (*b, b->getHeight()), b->getButtonText()) > b->getWidth() - 12)
                        bad << b->getButtonText() << " is cut off; ";
                }
            return bad;
        };
        const auto shot = [&] (const juce::String& name)
        {
            if (snapshots == juce::File())
                return;
            const auto f = snapshots.getChildFile ("tone3000-" + name + (korean ? "-ko" : "-en") + ".png");
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (panel.createComponentSnapshot (panel.getLocalBounds()), out);
        };
        juce::TextEditor* key = nullptr;
        for (auto* c : panel.getChildren())
            if (auto* e = dynamic_cast<juce::TextEditor*> (c); e != nullptr && e->isVisible())
                key = e;
        const auto save = korean ? juce::String (u8"저장") : juce::String ("Save");
        check (key != nullptr && button (save) != nullptr && fits().isEmpty(), "TONE3000 window: asks for a key " + fits());
        shot ("key");
        key->setText ("t3k_cs_secret123456");
        button (save)->onClick();
        check (t.key().isEmpty() && key->isVisible(), "TONE3000 window: not for the secret one");
        key->setText ("t3k_pub_abcdef123");
        button (save)->onClick();
        juce::ListBox* rows = nullptr;
        for (auto* c : panel.getChildren())
            if (auto* l = dynamic_cast<juce::ListBox*> (c))
                rows = l;
        check (pumpUntil ([&] { return rows->getListBoxModel()->getNumRows() == 1; }) && rows->isVisible(), "TONE3000 window: then it shows what is popular");
        rows->selectRow (0);
        pumpUntil ([] { return false; }, 60);
        const auto add = korean ? juce::String (u8"체인에 추가") : juce::String ("Add to the chain");
        check (button (add) != nullptr && ! button (add)->isEnabled() && fits().isEmpty(), "TONE3000 window: downloading needs a sign-in " + fits());
        button (korean ? juce::String (u8"TONE3000 둘러보기") : juce::String ("Browse TONE3000"))->onClick();
        check (fits().isEmpty() && t.isWaiting(), "TONE3000 window: waits for the browser " + fits());
        server.challenge = parameter (opened, "code_challenge");
        knock (juce::URL (parameter (opened, "redirect_uri")).getPort(), "/callback?code=the%2Bcode&tone_id=42&state=" + parameter (opened, "state"));
        check (pumpUntil ([&] { return button (add) != nullptr && button (add)->isEnabled(); }), "TONE3000 window: the tone that was chosen there can be added");
        server.file = { "{\"version\":\"0.7\"}", 17 };
        juce::File got;
        panel.onFile = [&got] (const juce::File& f) { got = f; };
        button (add)->onClick();
        check (pumpUntil ([&] { return got != juce::File(); }) && got.hasFileExtension ("nam") && fits().isEmpty(), "TONE3000 window: ... and is " + fits());
        shot ("tone");
    }
    language::choose (language);
    folder.deleteRecursively();
}
