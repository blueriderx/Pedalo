#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Block.h"

/** Hosts one VST3 effect. Without an instance (missing or failed plug-in) it passes audio
    through, and keeps the saved state so that re-saving a preset loses nothing. */
class PluginBlock : public Block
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

protected:
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;

private:
    std::unique_ptr<juce::AudioPluginInstance> instance;
    juce::MemoryBlock state;
    juce::AudioBuffer<float> scratch;
    juce::MidiBuffer midi;
    int numIns = 2, numOuts = 2;
};
