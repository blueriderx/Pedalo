#pragma once
#include <juce_events/juce_events.h>
#include <functional>

/** Free plug-ins by others (Windows). Some come with the installer, as their licences allow; the rest are downloaded
    from their makers' own release pages when the player asks for it. What may be downloaded, with its size and SHA-256,
    is fixed in assets/plugins/packages.json; an archive that differs is thrown away. */
class Packages
{
public:
    struct Package
    {
        juce::String id, name, version, licence, project, source, url, sha256, korean, english;
        juce::int64 size = 0;
        bool bundled = false, firmware = false; // firmware: silent without a file the player has to provide
        juce::StringArray folders;              // "X" for X.vst3
    };
    struct Link { juce::String name, url, korean, english; };

    /** `comesWithApp` is the installer's folder, `own` is for downloads. */
    Packages (juce::File comesWithApp, juce::File own);
    ~Packages();

    const std::vector<Package>& all() const { return packages; }
    const std::vector<Link>& links() const { return pages; }
    static bool isSupported(); // there are only Windows builds in the list
    juce::FileSearchPath searchPath() const;

    enum class Place { none, withApp, downloaded };
    Place placeOf (const Package&) const;

    // Message thread; one at a time.
    void install (const juce::String& id);
    void cancel() { cancelled = true; }
    juce::String installing() const { return busy; } // its id
    float progress() const { return done; }
    /** A downloaded one. False if it is in use. */
    bool remove (const juce::String& id);
    std::function<void (const juce::String& id, const juce::String& error)> onInstalled; // no error and not there: cancelled

    static std::vector<Package> parse (const juce::String& json, std::vector<Link>&);
    std::vector<Package> packages;
    std::function<std::unique_ptr<juce::InputStream> (const juce::String& url, int& status)> open; // replaced by the tests

private:
    struct Job;
    juce::String fetch (const Package&);
    juce::String unpack (const juce::File& zip, const Package&);
    const Package* find (const juce::String& id) const;

    const juce::File comesWithApp, own;
    std::vector<Link> pages;
    std::unique_ptr<Job> job;
    juce::String busy;
    std::atomic<float> done { 0 };
    std::atomic<bool> cancelled { false };
    JUCE_DECLARE_WEAK_REFERENCEABLE (Packages)
};
