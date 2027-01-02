#pragma once
#include <juce_events/juce_events.h>
#include <functional>
#include <optional>

/** NAM captures and IRs from TONE3000 (tone3000.com/api), with the player's own publishable key and account.
    Browsing and signing in happen on TONE3000's pages in the web browser, which comes back to this computer
    (127.0.0.1) with the tone that was chosen. Only files that the player asks for are downloaded.
    The secret key is never taken: TONE3000 doesn't want it in apps, and nothing here needs it. */
class Tone3000
{
public:
    struct Tone
    {
        juce::int64 id = 0;
        juce::String title, gear, format, licence, description, creator, avatar, image, url;
        bool isCapture() const { return format == "nam"; }
        bool isUsable() const { return format == "nam" || format == "ir"; }
        juce::String gearName() const; // "Amp + cab"
    };
    struct Model { juce::int64 id = 0; juce::String name, url; };
    enum class List { trending, latest, favorited, downloaded, created };

    /** Keeps the key and the sign-in in `folder`, and downloads below it. */
    explicit Tone3000 (juce::File folder);
    ~Tone3000();

    juce::String key() const;
    /** What is wrong with it, or nothing. Another key signs out; an empty one removes it. */
    juce::String setKey (const juce::String&);
    bool isSignedIn() const;
    juce::String user() const;
    void signOut();

    // Message thread. The answers come there too.
    void browse(); // opens the web browser, and waits for the tone chosen there
    bool isWaiting() const { return waiter != nullptr; }
    void stopWaiting();
    void load (List);
    void loadModels (const Tone&);
    void download (const Tone&, const Model&);
    void loadPicture (const juce::String& url);

    std::function<void()> onChange;                          // key, sign-in, or waiting
    std::function<void (const juce::String&)> onError;
    std::function<void (const Tone&)> onPicked;              // in the browser
    std::function<void (List, const std::vector<Tone>&)> onList;
    std::function<void (juce::int64 tone, const std::vector<Model>&)> onModels;
    std::function<void (const Tone&, const juce::File&)> onFile;
    std::function<void (const juce::String& url, const juce::MemoryBlock&)> onPicture;

    // ---- The parts that tests replace or look at
    struct Request { juce::String url, form, bearer; int most = 4 * 1024 * 1024; }; // a form makes it a POST
    struct Response { int status = 0; juce::MemoryBlock data; juce::String location; };
    std::function<Response (const Request&)> send; // called on a thread of its own
    std::function<void (const juce::String& url)> openBrowser;

    static bool isTheirs (const juce::String& url); // https, and their domain: only there goes the sign-in
    static std::vector<Tone> parseTones (const juce::var&);
    static std::optional<Tone> parseTone (const juce::var&);

private:
    struct Waiter;
    struct Answer { juce::String code, error; juce::int64 tone = 0; };
    void came (const Answer&, const juce::String& verifier, const juce::String& redirect);
    void run (std::function<void()>);              // on the worker
    void tell (std::function<void (Tone3000&)>);   // from there to the message thread
    void fail (const juce::String&);
    bool takeTokens (const Response&);             // worker, as the ones below
    juce::String access();                         // a valid token, or empty
    Response ask (Request, bool signedIn = true);
    bool explain (const Response&);                // false, and says why, unless it went well
    void forget();
    void save() const;

    const juce::File folder;
    mutable juce::CriticalSection lock; // of the next ones
    juce::String publishable, refresh, token, name;
    juce::int64 validUntil = 0;
    int generation = 0; // another key or sign-out: what is on its way no longer counts

    std::unique_ptr<Waiter> waiter;
    std::atomic<bool> closing { false };
    juce::ThreadPool worker { juce::ThreadPoolOptions().withNumberOfThreads (1) }, pictures { juce::ThreadPoolOptions().withNumberOfThreads (2) };
    JUCE_DECLARE_WEAK_REFERENCEABLE (Tone3000)
};
