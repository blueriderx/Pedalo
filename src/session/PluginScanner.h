#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <functional>
#include <mutex>

/** Finds VST3 plug-ins, and on macOS Audio Units as well. Each file is opened in a child process, so one that crashes or hangs
    is reported and skipped instead of taking the app down. */
class PluginScanner : private juce::Timer
{
public:
    static constexpr const char* childFlag = "--scan-plugin";

    /** `executable` must call runChild() when it sees childFlag. */
    PluginScanner (juce::KnownPluginList&, juce::File executable);
    ~PluginScanner() override;

    struct Failure { juce::String path, reason; };

    /** Skips files that are unchanged since the last scan, and known-bad ones, unless `rescanAll`. */
    void start (bool rescanAll);
    /** The same in `ownFolders` only: what came with the app or was downloaded from it. */
    void startOwn();
    juce::FileSearchPath ownFolders;
    void startFiles (const juce::StringArray& files);
    void cancel();
    bool isScanning() const { return pool != nullptr; }
    int numDone() const { return done; }
    int numTotal() const { return total; }

    int timeoutMs = 60000;
    std::function<void()> onProgress;
    std::function<void (juce::Array<Failure>)> onFinished;

    /** The child side: writes the plug-ins found in `plugin` to `output`. Returns the exit code. */
    static int runChild (const juce::String& plugin, const juce::File& output);

private:
    struct Result { juce::String path, error; juce::OwnedArray<juce::PluginDescription> types; };
    void timerCallback() override;
    void scanOne (const juce::String& path);
    void startIn (bool everywhere, bool rescanAll);

    juce::KnownPluginList& list;
    const juce::File executable;
    std::unique_ptr<juce::ThreadPool> pool;
    std::atomic<bool> cancelled { false };
    std::mutex mutex;
    std::vector<std::unique_ptr<Result>> results;
    juce::Array<Failure> failures;
    int done = 0, total = 0;
};
