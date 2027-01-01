#pragma once
#include <juce_events/juce_events.h>
#include <functional>
#include <optional>

/** Finds a newer release on GitHub, downloads its installer, checks it and starts it. Installed Windows copies only.

    Nothing is taken on trust but GitHub itself over HTTPS: the file has to be the one this app expects (name, address),
    with the size and SHA-256 that GitHub states, and is checked again right before it is started.
    Everything public is for the message thread; the network has a thread of its own. Destroying the object cancels. */
class Updater
{
public:
    struct Release
    {
        juce::String version, url, sha256; // "0.3.3", lower-case hex
        juce::int64 size = 0;
        juce::String fileName() const { return "Pedalo-" + version + "-Setup.exe"; }
        juce::String page() const { return juce::String (repository) + "/releases/tag/v" + version; }
    };
    static constexpr const char* repository = "https://github.com/blueriderx/Pedalo";
    static constexpr const char* latestUrl = "https://api.github.com/repos/blueriderx/Pedalo/releases/latest";

    /** `folder` is for the installer alone: it is emptied at every start. */
    Updater (juce::File folder, juce::String currentVersion);
    ~Updater();

    /** Was this copy put here by our installer? Others (builds, other systems) have nothing to update. */
    static bool isInstalledCopy();

    enum class State { idle, checking, downloading, ready };
    State state() const { return current; }
    float progress() const { return done; }                                 // 0..1 of the download
    const std::optional<Release>& available() const { return release; }     // newer than this copy
    /** What the last check or download came to, for the player; empty if it went well. */
    const juce::String& error() const { return lastError; }
    bool hasChecked() const { return checked; }                             // at least one check got an answer

    void check();    // unless busy
    void download(); // then ready, if all went well
    void cancel() { cancelled = true; }
    /** When ready: starts the installer, which replaces the app and opens it again. The caller then quits. */
    bool install();

    /** The release in GitHub's answer, if it is newer than `than` and has a proper installer. Nothing for "up to date"; `valid` tells that from nonsense. */
    static std::optional<Release> parse (const juce::String& json, const juce::String& than, bool& valid);
    static bool isNewer (const juce::String& version, const juce::String& than);

    /** Replaced by the tests. */
    std::function<std::unique_ptr<juce::InputStream> (const juce::String& url, int& status)> open;
    std::function<bool (const juce::File& installer, const juce::String& arguments)> launch;

private:
    struct Job;
    void start (State, std::function<void()>);
    juce::String fetch (const Release&);
    juce::File fileFor (const Release& r) const { return folder.getChildFile (r.fileName()); }
    static bool isIntact (const juce::File&, const Release&);

    const juce::File folder;
    const juce::String currentVersion;
    std::unique_ptr<Job> job;
    State current = State::idle;
    std::optional<Release> release;
    juce::String lastError;
    bool checked = false;
    std::atomic<float> done { 0 };
    std::atomic<bool> cancelled { false };
    JUCE_DECLARE_WEAK_REFERENCEABLE (Updater)
};
