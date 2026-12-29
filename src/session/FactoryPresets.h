#pragma once
#include <juce_data_structures/juce_data_structures.h>

/** The presets that come with the app, made of built-in blocks only. They are written to a folder of
    their own at every start: the player's presets are never touched. */
namespace factory
{
juce::StringArray presetNames();
juce::ValueTree preset (int index);
void writePresets (const juce::File& folder);
}
