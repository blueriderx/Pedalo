#include "Tone3000.h"
#include "Language.h"
#include <juce_cryptography/juce_cryptography.h>
#include <random>
#if JUCE_WINDOWS
 #define WIN32_LEAN_AND_MEAN
 #define NOMINMAX
 #include <windows.h>
 #include <wincrypt.h>
#else
 #include <sys/stat.h>
#endif

namespace
{
const juce::String site ("https://www.tone3000.com");
const juce::String api = site + "/api/v1/";
constexpr const char* const listNames[] { "trending", "latest", "favorited", "downloaded", "created" };
constexpr int largestModel = 100 * 1024 * 1024;

juce::String randomText() // random() is a function of POSIX
{
    std::random_device device; // the system's generator for secrets
    juce::String s;
    for (int i = 0; i < 8; ++i)
        s << juce::String::toHexString ((juce::int64) device()).paddedLeft ('0', 8);
    return s;
}

juce::String urlBase64 (const juce::MemoryBlock& b)
{
    return juce::Base64::toBase64 (b.getData(), b.getSize()).replaceCharacters ("+/", "-_").removeCharacters ("=");
}

juce::String encoded (const juce::String& s) { return juce::URL::addEscapeChars (s, true); }

/** The sign-in, so that only this user of this computer can read it (Windows), or at least only this user's programs. */
juce::String hide (const juce::String& secret)
{
    if (secret.isEmpty())
        return {};
   #if JUCE_WINDOWS
    DATA_BLOB in { (DWORD) secret.getNumBytesAsUTF8(), (BYTE*) secret.toRawUTF8() }, out {};
    if (! CryptProtectData (&in, L"Pedalo", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
        return {};
    const auto text = juce::Base64::toBase64 (out.pbData, out.cbData);
    LocalFree (out.pbData);
    return text;
   #else
    return juce::Base64::toBase64 (secret);
   #endif
}

juce::String reveal (const juce::String& hidden)
{
    juce::MemoryOutputStream bytes;
    if (hidden.isEmpty() || ! juce::Base64::convertFromBase64 (bytes, hidden))
        return {};
   #if JUCE_WINDOWS
    DATA_BLOB in { (DWORD) bytes.getDataSize(), (BYTE*) bytes.getData() }, out {};
    if (! CryptUnprotectData (&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
        return {};
    const auto text = juce::String::fromUTF8 ((const char*) out.pbData, (int) out.cbData);
    LocalFree (out.pbData);
    return text;
   #else
    return bytes.toUTF8();
   #endif
}

juce::String legalName (const juce::String& s, const juce::String& otherwise)
{
    const auto n = juce::File::createLegalFileName (s).replaceCharacters ("\r\n\t", "   ").substring (0, 90).trim().trimCharactersAtEnd (". ").trimCharactersAtStart (". ");
    return n.isNotEmpty() ? n : otherwise;
}
}

//==============================================================================
/** Waits on this computer for the browser to come back. */
struct Tone3000::Waiter : juce::Thread
{
    explicit Waiter (Tone3000& o) : Thread ("TONE3000 sign-in"), owner (&o), state (randomText()), verifier (randomText()) {}
    ~Waiter() override { stopThread (4000); }

    bool listen()
    {
        if (! server.createListener (0, "127.0.0.1"))
            return false;
        redirect = "http://127.0.0.1:" + juce::String (server.getBoundPort()) + "/callback";
        return startThread();
    }

    juce::String address (const juce::String& key) const
    {
        const auto v = verifier.toRawUTF8();
        const auto challenge = urlBase64 (juce::SHA256 (v, verifier.getNumBytesAsUTF8()).getRawData());
        return api + "oauth/authorize?response_type=code&code_challenge_method=S256&prompt=select_tone&menubar=true&preview=true&client_id=" + encoded (key)
               + "&redirect_uri=" + encoded (redirect) + "&code_challenge=" + challenge + "&state=" + state;
    }

    void run() override
    {
        const auto until = juce::Time::getMillisecondCounter() + 30 * 60 * 1000; // there is a lot to listen to
        while (! threadShouldExit() && juce::Time::getMillisecondCounter() < until)
        {
            if (server.waitUntilReady (true, 200) != 1)
                continue;
            const std::unique_ptr<juce::StreamingSocket> caller (server.waitForNextConnection());
            if (caller == nullptr)
                continue;
            // The first line is all that matters
            juce::MemoryBlock got;
            char part[1024];
            while (got.getSize() < 8192 && ! threadShouldExit() && ! got.toString().contains ("\n") && caller->waitUntilReady (true, 2000) == 1)
            {
                const auto n = caller->read (part, sizeof (part), false);
                if (n <= 0)
                    break;
                got.append (part, (size_t) n);
            }
            const auto line = got.toString().upToFirstOccurrenceOf ("\n", false, false).trim();
            const auto path = line.fromFirstOccurrenceOf ("GET ", false, false).upToFirstOccurrenceOf (" ", false, false);
            const juce::URL url ("http://127.0.0.1" + path);
            const auto value = [&url] (const char* n) { const auto i = url.getParameterNames().indexOf (n); return i >= 0 ? url.getParameterValues()[i] : juce::String(); };
            // Anyone on this computer can knock here; only the page that we opened knows the state
            if (! path.startsWith ("/callback?") || value ("state") != state)
            {
                reply (*caller, "404 Not Found", "Not found");
                continue;
            }
            Answer a;
            a.code = value ("code");
            a.error = value ("error");
            if (const auto id = value ("tone_id"); id.isNotEmpty() && id.containsOnly ("0123456789"))
                a.tone = id.getLargeIntValue();
            reply (*caller, "200 OK", a.error.isNotEmpty() ? tr (u8"로그인하지 않았습니다. 이 창을 닫고 Pedalo로 돌아가세요.", u8"You are not signed in. Close this page and go back to Pedalo.")
                                                           : tr (u8"Pedalo로 돌아가세요. 이 창은 닫아도 됩니다.", u8"Go back to Pedalo. You can close this page."));
            juce::MessageManager::callAsync ([o = owner, me = this, a]
            {
                if (o != nullptr && o->waiter.get() == me)
                {
                    const auto done = std::move (o->waiter);
                    o->came (a, done->verifier, done->redirect);
                }
            });
            return;
        }
        juce::MessageManager::callAsync ([o = owner, me = this] { if (o != nullptr && o->waiter.get() == me) o->stopWaiting(); });
    }

    static void reply (juce::StreamingSocket& to, const juce::String& status, const juce::String& words)
    {
        const auto page = "<!doctype html><meta charset=\"utf-8\"><title>Pedalo</title><body style=\"background:#11181d;color:#e8ecef;font:18px sans-serif;text-align:center;padding-top:20vh\">" + words;
        const auto all = "HTTP/1.1 " + status + "\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nConnection: close\r\nContent-Length: "
                         + juce::String (page.getNumBytesAsUTF8()) + "\r\n\r\n" + page;
        to.write (all.toRawUTF8(), (int) all.getNumBytesAsUTF8());
    }

    const juce::WeakReference<Tone3000> owner;
    const juce::String state, verifier;
    juce::String redirect;
    juce::StreamingSocket server;
};

//==============================================================================
Tone3000::Tone3000 (juce::File f) : folder (std::move (f))
{
    send = [this] (const Request& r)
    {
        Response answer;
        juce::String headers ("User-Agent: Pedalo\r\nAccept: */*\r\n");
        if (r.form.isNotEmpty())
            headers << "Content-Type: application/x-www-form-urlencoded\r\n";
        if (r.bearer.isNotEmpty())
            headers << "Authorization: Bearer " << r.bearer << "\r\n";
        juce::StringPairArray back;
        const auto post = r.form.isNotEmpty();
        const auto url = post ? juce::URL (r.url).withPOSTData (r.form) : juce::URL (r.url);
        const auto in = url.createInputStream (juce::URL::InputStreamOptions (post ? juce::URL::ParameterHandling::inPostData : juce::URL::ParameterHandling::inAddress)
                                                   .withExtraHeaders (headers)
                                                   .withConnectionTimeoutMs (10000)
                                                   .withNumRedirectsToFollow (0) // ask() decides who gets the sign-in
                                                   .withStatusCode (&answer.status)
                                                   .withResponseHeaders (&back));
        if (in == nullptr)
            return answer;
        for (auto& k : back.getAllKeys())
            if (k.equalsIgnoreCase ("location"))
                answer.location = back[k];
        juce::HeapBlock<char> part (65536);
        while (! closing && (int) answer.data.getSize() <= r.most)
        {
            const auto n = in->read (part, 65536);
            if (n <= 0)
                break;
            answer.data.append (part, (size_t) n);
        }
        if (closing || (int) answer.data.getSize() > r.most)
            return Response {};
        return answer;
    };
    openBrowser = [] (const juce::String& url) { juce::URL::createWithoutParsing (url).launchInDefaultBrowser(); };
    if (const auto xml = juce::parseXML (folder.getChildFile ("tone3000.xml")); xml != nullptr && xml->hasTagName ("TONE3000"))
    {
        publishable = xml->getStringAttribute ("key");
        refresh = reveal (xml->getStringAttribute ("session"));
        name = refresh.isNotEmpty() ? xml->getStringAttribute ("user") : juce::String();
    }
}

Tone3000::~Tone3000()
{
    closing = true;
    waiter.reset();
    worker.removeAllJobs (true, 15000);
    pictures.removeAllJobs (true, 15000);
}

void Tone3000::save() const
{
    const auto file = folder.getChildFile ("tone3000.xml");
    if (folder == juce::File())
        return;
    juce::XmlElement xml ("TONE3000");
    {
        const juce::ScopedLock sl (lock);
        xml.setAttribute ("key", publishable);
        xml.setAttribute ("session", hide (refresh));
        xml.setAttribute ("user", name);
    }
   #if ! JUCE_WINDOWS
    file.create();
    ::chmod (file.getFullPathName().toRawUTF8(), S_IRUSR | S_IWUSR);
    file.replaceWithText (xml.toString());
    ::chmod (file.getFullPathName().toRawUTF8(), S_IRUSR | S_IWUSR);
   #else
    xml.writeTo (file);
   #endif
}

juce::String Tone3000::key() const { const juce::ScopedLock sl (lock); return publishable; }
bool Tone3000::isSignedIn() const { const juce::ScopedLock sl (lock); return refresh.isNotEmpty(); }
juce::String Tone3000::user() const { const juce::ScopedLock sl (lock); return name; }

juce::String Tone3000::setKey (const juce::String& text)
{
    const auto k = text.trim();
    if (k.startsWithIgnoreCase ("t3k_cs_"))
        return tr (u8"비밀 키(t3k_cs_…)입니다. 앱에는 넣지 마세요. 공개 키(t3k_pub_…)를 넣어야 합니다.", u8"This is the secret key (t3k_cs_…), which doesn't belong in an app. Please use the publishable key (t3k_pub_…).");
    if (k.isNotEmpty() && (! k.startsWith ("t3k_pub_") || k.length() < 12 || k.length() > 200 || ! k.containsOnly ("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-")))
        return tr (u8"공개 키는 t3k_pub_ 로 시작합니다.", u8"A publishable key starts with t3k_pub_.");
    if (k != key())
    {
        stopWaiting();
        forget();
        {
            const juce::ScopedLock sl (lock);
            publishable = k;
        }
        save();
    }
    if (onChange != nullptr)
        onChange();
    return {};
}

void Tone3000::forget()
{
    const juce::ScopedLock sl (lock);
    refresh.clear();
    token.clear();
    name.clear();
    validUntil = 0;
    ++generation;
}

void Tone3000::signOut()
{
    stopWaiting();
    forget();
    save();
    if (onChange != nullptr)
        onChange();
}

//==============================================================================
void Tone3000::browse()
{
    const auto k = key();
    if (k.isEmpty())
        return;
    waiter.reset();
    auto w = std::make_unique<Waiter> (*this);
    if (! w->listen())
    {
        if (onError != nullptr)
            onError (tr (u8"브라우저의 응답을 받을 준비를 하지 못했습니다.", u8"Couldn't get ready for the browser to come back."));
        return;
    }
    openBrowser (w->address (k));
    waiter = std::move (w);
    if (onChange != nullptr)
        onChange();
}

void Tone3000::stopWaiting()
{
    if (waiter == nullptr)
        return;
    waiter.reset();
    if (onChange != nullptr)
        onChange();
}

void Tone3000::came (const Answer& a, const juce::String& verifier, const juce::String& redirect)
{
    if (onChange != nullptr)
        onChange();
    if (a.code.isEmpty())
    {
        if (a.error.isNotEmpty() && onError != nullptr)
            onError (tr (u8"TONE3000에 로그인하지 않았습니다.", u8"You haven't signed in to TONE3000."));
        return;
    }
    run ([this, a, verifier, redirect]
    {
        const auto r = send ({ api + "oauth/token", "grant_type=authorization_code&code=" + encoded (a.code) + "&code_verifier=" + verifier
                                                       + "&redirect_uri=" + encoded (redirect) + "&client_id=" + encoded (key()), {} });
        if (! takeTokens (r))
            return fail (tr (u8"TONE3000 로그인에 실패했습니다. 키를 확인하고 다시 해 주세요.", u8"Signing in to TONE3000 failed. Please check the key and try again."));
        if (const auto me = ask ({ api + "user" }); me.status == 200)
        {
            const auto who = juce::JSON::parse (me.data.toString())["username"].toString();
            {
                const juce::ScopedLock sl (lock);
                name = who;
            }
            save();
        }
        tell ([] (Tone3000& t) { if (t.onChange != nullptr) t.onChange(); });
        if (a.tone <= 0)
            return;
        if (const auto x = ask ({ api + "tones/" + juce::String (a.tone) }); explain (x))
            if (const auto tone = parseTone (juce::JSON::parse (x.data.toString())))
                tell ([tone = *tone] (Tone3000& t) { if (t.onPicked != nullptr) t.onPicked (tone); });
    });
}

//==============================================================================
void Tone3000::run (std::function<void()> f)
{
    int now = 0;
    {
        const juce::ScopedLock sl (lock);
        now = generation;
    }
    worker.addJob ([this, f = std::move (f), now]
    {
        {
            const juce::ScopedLock sl (lock);
            if (closing || now != generation)
                return;
        }
        f();
    });
}

void Tone3000::tell (std::function<void (Tone3000&)> f)
{
    juce::MessageManager::callAsync ([weak = juce::WeakReference<Tone3000> (this), f = std::move (f)] { if (weak != nullptr) f (*weak); });
}

void Tone3000::fail (const juce::String& why)
{
    if (! closing)
        tell ([why] (Tone3000& t) { if (t.onError != nullptr) t.onError (why); });
}

bool Tone3000::takeTokens (const Response& r)
{
    const auto x = juce::JSON::parse (r.data.toString());
    const auto t = x["access_token"].toString(), again = x["refresh_token"].toString();
    if (r.status != 200 || t.isEmpty() || (t + again).containsAnyOf ("\r\n"))
        return false;
    {
        const juce::ScopedLock sl (lock);
        token = t;
        if (again.isNotEmpty())
            refresh = again;
        validUntil = juce::Time::currentTimeMillis() + juce::jmax (30, (int) x["expires_in"] - 60) * (juce::int64) 1000;
    }
    save();
    return true;
}

juce::String Tone3000::access()
{
    juce::String old;
    {
        const juce::ScopedLock sl (lock);
        if (token.isNotEmpty() && juce::Time::currentTimeMillis() < validUntil)
            return token;
        old = refresh;
    }
    if (old.isEmpty())
        return {};
    const auto r = send ({ api + "oauth/token", "grant_type=refresh_token&refresh_token=" + encoded (old) + "&client_id=" + encoded (key()), {} });
    if (takeTokens (r))
    {
        const juce::ScopedLock sl (lock);
        return token;
    }
    if (r.status == 400 || r.status == 401) // it has run out; anything else may work later
    {
        forget();
        save();
        tell ([] (Tone3000& t) { if (t.onChange != nullptr) t.onChange(); });
    }
    return {};
}

Tone3000::Response Tone3000::ask (Request r, bool signedIn)
{
    for (int tries = 0; tries < 2; ++tries)
    {
        auto now = r;
        Response answer;
        for (int hops = 0; hops < 5; ++hops)
        {
            if (! now.url.startsWithIgnoreCase ("https://"))
                return {};
            now.bearer = signedIn && isTheirs (now.url) ? access() : juce::String();
            answer = send (now);
            if (answer.status < 300 || answer.status > 399 || answer.location.isEmpty())
                break;
            now.url = answer.location.startsWithChar ('/') ? site + answer.location : answer.location;
        }
        if (answer.status != 401 || ! signedIn)
            return answer;
        const juce::ScopedLock sl (lock);
        token.clear(); // once more with a fresh one
    }
    return { 401, {}, {} };
}

bool Tone3000::explain (const Response& r)
{
    if (r.status == 200)
        return true;
    fail (r.status == 0     ? tr (u8"TONE3000에 연결할 수 없습니다. 인터넷 연결을 확인해 주세요.", u8"Couldn't reach TONE3000. Please check the internet connection.")
          : r.status == 401 ? tr (u8"TONE3000에 다시 로그인해 주세요.", u8"Please sign in to TONE3000 again.")
          : r.status == 403 || r.status == 404 ? tr (u8"이 톤은 열 수 없습니다. 비공개이거나 지워졌을 수 있습니다.", u8"This tone can't be opened. It may be private or deleted.")
          : r.status == 429 ? tr (u8"요청이 너무 많습니다. 1분쯤 뒤에 다시 해 주세요.", u8"Too many requests. Please try again in a minute.")
                            : tr (u8"TONE3000이 오류를 보냈습니다 (%1).", u8"TONE3000 answered with an error (%1).").replace ("%1", juce::String (r.status)));
    return false;
}

void Tone3000::load (List list)
{
    run ([this, list]
    {
        const auto open = list == List::trending || list == List::latest;
        const auto r = ask ({ api + "tones/" + listNames[(int) list] + (open ? "" : "?page_size=100") }, isSignedIn());
        if (explain (r))
            tell ([list, tones = parseTones (juce::JSON::parse (r.data.toString())["data"])] (Tone3000& t) { if (t.onList != nullptr) t.onList (list, tones); });
    });
}

void Tone3000::loadModels (const Tone& tone)
{
    run ([this, tone]
    {
        std::vector<Model> models;
        for (auto* architecture : { "2", "1" }) // A2 first; older tones have only A1
        {
            const auto r = ask ({ api + "models?page_size=300&tone_id=" + juce::String (tone.id) + "&architecture=" + architecture });
            if (! explain (r))
                return;
            const auto answer = juce::JSON::parse (r.data.toString()); // the array lives in it
            if (const auto* all = answer["data"].getArray())
                for (auto& x : *all)
                    if (const Model m { (juce::int64) x["id"], x["name"].toString().trim(), x["model_url"].toString() }; m.id > 0 && isTheirs (m.url))
                        models.push_back (m);
            if (! models.empty() || ! tone.isCapture())
                break;
        }
        tell ([id = tone.id, models] (Tone3000& t) { if (t.onModels != nullptr) t.onModels (id, models); });
    });
}

void Tone3000::download (const Tone& tone, const Model& model)
{
    if (! tone.isUsable() || ! isTheirs (model.url))
        return;
    run ([this, tone, model]
    {
        const auto r = ask ({ model.url, {}, {}, largestModel });
        if (! explain (r))
            return;
        const auto* bytes = static_cast<const char*> (r.data.getData());
        const auto looksRight = tone.isCapture() ? r.data.getSize() > 2 && juce::JSON::parse (r.data.toString()).isObject()
                                                 : r.data.getSize() > 44 && (std::memcmp (bytes, "RIFF", 4) == 0 || std::memcmp (bytes, "RF64", 4) == 0);
        if (! looksRight)
            return fail (tr (u8"받은 파일이 NAM이나 WAV가 아닙니다.", u8"What came isn't a NAM or WAV file."));
        const auto place = folder.getChildFile ("TONE3000").getChildFile (legalName (tone.title, "Tone") + " (" + juce::String (tone.id) + ")");
        const juce::String ending (tone.isCapture() ? ".nam" : ".wav");
        auto file = place.getChildFile (legalName (model.name.endsWithIgnoreCase (ending) ? model.name.dropLastCharacters (ending.length()) : model.name, "Model") + ending);
        const auto isSame = [&r] (const juce::File& f) { juce::MemoryBlock old; return f.getSize() == (juce::int64) r.data.getSize() && f.loadFileAsData (old) && old == r.data; };
        if (file.existsAsFile() && ! isSame (file)) // another model of this name
            file = place.getChildFile (file.getFileNameWithoutExtension() + " (" + juce::String (model.id) + ")" + ending);
        // Whose work it is, and on what terms, stays with it
        const auto credits = tone.title + "\n" + tone.creator + "\n" + tone.licence + "\n" + tone.url + "\n";
        if (! place.createDirectory() || ! (isSame (file) || file.replaceWithData (r.data.getData(), r.data.getSize())) || ! place.getChildFile ("Credits.txt").replaceWithText (credits, false, false, "\n"))
            return fail (tr (u8"파일을 쓸 수 없습니다. 디스크 공간과 권한을 확인해 주세요.", u8"Couldn't write the file. Please check the free disk space and permissions."));
        tell ([tone, file] (Tone3000& t) { if (t.onFile != nullptr) t.onFile (tone, file); });
    });
}

void Tone3000::loadPicture (const juce::String& url)
{
    if (! isTheirs (url))
        return;
    pictures.addJob ([this, url]
    {
        if (closing)
            return;
        const auto r = send ({ url, {}, {}, 12 * 1024 * 1024 });
        if (r.status == 200)
            tell ([url, data = r.data] (Tone3000& t) { if (t.onPicture != nullptr) t.onPicture (url, data); });
    });
}

//==============================================================================
bool Tone3000::isTheirs (const juce::String& url)
{
    if (! url.startsWithIgnoreCase ("https://") || url.containsAnyOf ("\r\n\\ "))
        return false;
    const auto host = url.substring (8).initialSectionNotContaining ("/?#").toLowerCase(); // with user:password@ or a port it doesn't match
    return host == "tone3000.com" || (host.endsWith (".tone3000.com") && host.containsOnly ("abcdefghijklmnopqrstuvwxyz0123456789.-"));
}

juce::String Tone3000::Tone::gearName() const
{
    for (auto& [id, words] : { std::pair { "amp", tr (u8"앰프", u8"Amp") }, { "amp-cab", tr (u8"앰프 + 캐비닛", u8"Amp + cab") }, { "pedal", tr (u8"페달", u8"Pedal") },
                               { "outboard", tr (u8"아웃보드", u8"Outboard") }, { "cab", tr (u8"캐비닛", u8"Cabinet") }, { "space", tr (u8"공간", u8"Space") }, { "experimental", tr (u8"실험", u8"Experimental") } })
        if (gear == id)
            return words;
    return gear;
}

std::optional<Tone3000::Tone> Tone3000::parseTone (const juce::var& x)
{
    Tone t;
    t.id = (juce::int64) x["id"];
    t.title = x["title"].toString().trim().substring (0, 200);
    if (t.id <= 0 || t.title.isEmpty())
        return {};
    const auto link = [] (const juce::var& v) { const auto s = v.toString(); return ! v.isVoid() && isTheirs (s) ? s : juce::String(); };
    t.gear = x["gear"].toString();
    t.format = x["format"].toString();
    t.licence = x["license"].toString();
    t.description = x["description"].isVoid() ? juce::String() : x["description"].toString().trim().substring (0, 4000);
    t.url = link (x["url"]);
    if (const auto* pictures = x["images"].getArray(); pictures != nullptr && ! pictures->isEmpty())
        t.image = link (pictures->getFirst());
    const auto& who = x["user"];
    t.creator = who["display_name"].isVoid() || who["display_name"].toString().isEmpty() ? "@" + who["username"].toString() : who["display_name"].toString() + " (@" + who["username"].toString() + ")";
    t.avatar = link (who["avatar_url"]);
    return t;
}

std::vector<Tone3000::Tone> Tone3000::parseTones (const juce::var& list)
{
    std::vector<Tone> all;
    if (const auto* a = list.getArray())
        for (auto& x : *a)
            if (const auto t = parseTone (x); t && t->isUsable()) // what Pedalo can't play isn't offered
                all.push_back (*t);
    return all;
}
