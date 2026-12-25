#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "engine/Blocks.h"
#include "engine/Engine.h"
#include "engine/PluginBlock.h"

/** The user's rig: owns the list of blocks, loads files and plug-ins without blocking the UI,
    and turns everything into presets. Message thread only. Broadcasts when blocks change. */
class Session : public juce::ChangeBroadcaster,
                private juce::Timer
{
public:
    explicit Session (Engine&);
    ~Session() override;

    const Engine::Blocks& blocks() const { return chain; }
    BlockPtr find (int uid) const;
    int indexOf (int uid) const;

    int add (BlockType, int index = -1);
    int addPlugin (const juce::PluginDescription&, int index = -1);
    int addFile (const juce::File&, int index = -1); // .nam or IR; returns 0 if it's neither
    void remove (int uid);
    void move (int uid, int newIndex); // newIndex: position among the *other* blocks
    void setBypassed (int uid, bool);

    /** Loads in the background. Whatever was playing keeps playing until it's ready, and if it fails. */
    void loadFile (int uid, const juce::File&);
    /** Next/previous file in the same folder, wrapping round. */
    void stepFile (int uid, int direction);
    /** Rebuilds a block that failed. */
    void reload (int uid);

    bool isLoading() const;
    int chainLatencySamples() const;

    juce::ValueTree toTree();
    bool fromTree (const juce::ValueTree&);
    bool savePreset (const juce::File&);
    bool loadPreset (const juce::File&);
    void loadDefault();

    static bool isModelFile (const juce::File& f) { return f.hasFileExtension ("nam"); }
    static bool isImpulseFile (const juce::File& f) { return f.hasFileExtension ("wav;aif;aiff;flac"); }

    Engine& engine;
    juce::AudioPluginFormatManager formats;

private:
    BlockPtr makeBlock (BlockType) const;
    BlockPtr makePluginPlaceholder (const juce::PluginDescription&, juce::MemoryBlock state) const;
    void instantiate (int uid);
    void instantiateNow (int uid);
    void replace (int uid, BlockPtr);
    void insert (BlockPtr, int index);
    void changed (bool structure);
    void timerCallback() override;

    Engine::Blocks chain;
    std::map<int, int> requests; // uid -> newest load request, so stale results are dropped
    int nextRequest = 0;
    std::pair<int, juce::File> stepping;
    bool switching = false; // a preset is loading: keep the old sound until all of it is ready
    juce::ThreadPool loader { juce::ThreadPoolOptions {}.withNumberOfThreads (2) };

    JUCE_DECLARE_WEAK_REFERENCEABLE (Session)
};
