#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "engine/Blocks.h"
#include "engine/Amps.h"
#include "engine/Pedals.h"
#include "engine/Modulation.h"
#include "engine/Drives.h"
#include "engine/Tone.h"
#include "engine/Pitch.h"
#include "engine/Engine.h"
#include "engine/PluginBlock.h"

/** The user's rig: owns the list of blocks, loads files and plug-ins without blocking the UI,
    and turns everything into presets. Message thread only. Broadcasts when blocks change. */
class Session : public juce::ChangeBroadcaster,
                private juce::Timer
{
public:
    BlockPtr makeBlock (BlockType) const; // new, and in no chain yet

    explicit Session (Engine&);
    ~Session() override;

    const Engine::Blocks& blocks() const { return chain; }
    BlockPtr find (int uid) const;
    int indexOf (int uid) const;

    // The index is a position in blocks(). In a lane, it only decides the order within that lane.
    int add (BlockType, int index = -1, Lane = Lane::main);
    /** Where players put a pedal of this kind: drives in front of the amp, delay and reverb at the end. An index for add(). */
    int usualPlace (BlockType, Lane = Lane::main) const;
    int addPlugin (const juce::PluginDescription&, int index = -1, Lane = Lane::main);
    int addFile (const juce::File&, int index = -1, Lane = Lane::main); // .nam or IR; returns 0 if it's neither
    void remove (int uid);
    void move (int uid, int newIndex, Lane = Lane::main); // newIndex: position among the *other* blocks
    bool canStep (int uid, int direction) const;
    void step (int uid, int direction); // one place left or right, in and out of a lane as well
    void setBypassed (int uid, bool);

    /** Splits the path in two: the last amp and its cabinet become lane A, lane B starts out empty. */
    int split();
    /** Back to one path. Keeps the blocks of one lane, or for Lane::main all of them, one after the other. */
    void unsplit (Lane keep);
    std::shared_ptr<MixBlock> mixer() const;

    /** Loads in the background. Whatever was playing keeps playing until it's ready, and if it fails. */
    void loadFile (int uid, const juce::File&);
    /** The files of its kind in the folder of a NAM or IR block's file, in order. */
    static juce::Array<juce::File> filesBeside (const Block&);
    /** Next/previous file in the same folder, wrapping round. */
    void stepFile (int uid, int direction);
    /** Puts another plug-in in the place of this one. The old one keeps playing until it's ready, and if it fails. */
    void changePlugin (int uid, const juce::PluginDescription&);
    /** Which of its parameters a plug-in has on its card. */
    void setShown (int uid, std::vector<PluginBlock::Shown>);

    // ---- Scenes: switches and knobs of the whole chain under one button, up to Block::numScenes in a preset
    bool hasScene (int index) const;
    void storeScene (int index); // the sound as it is now
    void recallScene (int index);
    void clearScene (int index);
    int currentScene() const { return scene; } // the last one stored or recalled; -1 if none
    bool isSceneChanged() const;               // does the current one sound different by now?

    // ---- Undo (History.cpp): of blocks, files, knobs, switches, scenes and automatic levels, since the preset was loaded
    bool canUndo() const { return ! holdSteps && (position > 0 || unsettled); }
    bool canRedo() const { return ! holdSteps && ! unsettled && position + 1 < steps.size(); }
    juce::String undo(); // what was undone, in a few words; empty if nothing was
    juce::String redo();
    /** The chain as it is now is a step, if it has changed. */
    void markStep();
    void forgetSteps(); // and lets go of the blocks that only they still hold
    bool holdSteps = false; // while levels are being measured
    static constexpr size_t maxSteps = 50;

    /** Rebuilds a block that failed. */
    void reload (int uid);

    /** NAM models that come with a smaller version of themselves use that one. Switches those in the chain. */
    void setLightNam (bool);
    bool isNamLight() const { return lightNam; }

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
    BlockPtr makePluginPlaceholder (const juce::PluginDescription&, juce::MemoryBlock state) const;
    void instantiate (int uid, std::optional<juce::PluginDescription> other = {});
    void instantiateNow (int uid, const std::optional<juce::PluginDescription>& other);
    void replace (int uid, BlockPtr);
    void insert (BlockPtr, int index);
    void tidy();
    void alignLanes();
    int laneLatency (Lane) const;
    void changed (bool structure);
    void timerCallback() override;

    /** A block and how it was set. The block is the real one, which waits here when it isn't in the chain. */
    struct Kept
    {
        BlockPtr block;
        juce::File file;
        juce::String error;
        Lane lane;
        decltype (Block::scenes) scenes;
        float trim;
        BlockScene settings;
        std::vector<PluginBlock::Shown> shown;
    };
    struct Step
    {
        std::vector<Kept> blocks;
        float level = 0;
        int scene = -1;
    };
    Step takeStep() const;
    static juce::String difference (const Step& from, const Step& to);
    static bool onlyPluginsTurned (const Step& from, Step to);
    void restore (const Step&);
    void watchSteps();
    std::vector<Step> steps;
    size_t position = 0;     // the one that plays
    Step latest;             // as last seen
    int sameSince = 0, quiet = 0, ticks = 0;
    bool unsettled = false;  // changed, but not a step yet
    bool rounding = false;   // just restored: plug-ins may still be taking in their values

    Engine::Blocks chain;
    std::map<int, int> requests; // uid -> newest load request, so stale results are dropped
    int nextRequest = 0;
    std::pair<int, juce::File> stepping;
    bool lightNam = false;
    int scene = -1;
    bool switching = false; // a preset is loading: keep the old sound until all of it is ready
    juce::ThreadPool loader { juce::ThreadPoolOptions {}.withNumberOfThreads (2) };

    JUCE_DECLARE_WEAK_REFERENCEABLE (Session)
};
