#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Block.h"

/** Hosts one VST3 effect. Without an instance (missing or failed plug-in) it passes audio
    through, and keeps the saved state so that re-saving a preset loses nothing. */
class PluginBlock : public Block,
                    private juce::AudioProcessorListener
{
public:
    PluginBlock (juce::PluginDescription, juce::MemoryBlock savedState, std::unique_ptr<juce::AudioPluginInstance> = nullptr);
    ~PluginBlock() override;

    /** Finds a channel layout we can feed. Returns false for instruments and the like. */
    static bool configureLayout (juce::AudioPluginInstance&);

    juce::String displayName() const override { return description.name; }
    int latencySamples() const override { return instance != nullptr ? instance->getLatencySamples() : 0; }
    void saveExtra (juce::ValueTree&) override;

    juce::AudioPluginInstance* getInstance() const { return instance.get(); }
    const juce::PluginDescription description;
    juce::MemoryBlock currentState() const;

    /** Parameters of the plug-in that have a knob on the card. They go by "vst:" and the plug-in's own id. */
    struct Shown { juce::String id, name; bool operator== (const Shown&) const = default; };
    std::vector<Shown> shown;
    static constexpr int maxShown = 8;
    static constexpr const char* prefix = "vst:";
    static juce::String idOf (const juce::AudioProcessorParameter&);
    juce::AudioProcessorParameter* parameter (const juce::String& id) const; // nullptr if it isn't loaded, or has no such one

    bool hasKnob (const juce::String& id) const override { return std::any_of (shown.begin(), shown.end(), [&] (auto& s) { return s.id == id; }); }
    juce::String knobName (const juce::String& id) const override;
    void turnKnob (const juce::String& id, float position) override;
    BlockScene capture() const override;
    void recall (const BlockScene&) override;
    void loadExtra (const juce::ValueTree&);

protected:
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;

private:
    // A plug-in only takes in a new value while it runs: out of standby, then, or it would be missing from what is saved
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override { wakeEngine(); }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override { wakeEngine(); }
    void wakeEngine() // only from standby: a plug-in's own meters move too, and would never let it rest
    {
        const auto* s = standingBy.load();
        if (auto* w = wakeWanted.load(); w != nullptr && s != nullptr && *s)
            w->store (true);
    }

    std::unique_ptr<juce::AudioPluginInstance> instance;
    juce::MemoryBlock state;
    juce::AudioBuffer<float> scratch;
    juce::MidiBuffer midi;
    int numIns = 2, numOuts = 2;
};
