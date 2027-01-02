#pragma once
#include <juce_data_structures/juce_data_structures.h>
#include <vector>

/** Songs in the order they are played, each with a preset and, if wanted, one of its scenes. */
struct Song
{
    juce::String title;
    juce::String preset; // below the data folder, or a full path
    int scene = -1;
};

struct Setlist
{
    juce::String name;
    std::vector<Song> songs;
};

/** All of the player's lists, and the one that is being played, if any. */
struct Setlists
{
    std::vector<Setlist> lists;
    int active = -1, position = -1; // position: the song last chosen from the active one

    const Setlist* current() const { return juce::isPositiveAndBelow (active, (int) lists.size()) ? &lists[(size_t) active] : nullptr; }

    bool load (const juce::File&);
    bool save (const juce::File&) const;

    static juce::String pathFor (const juce::File& preset, const juce::File& root) { return preset.isAChildOf (root) ? preset.getRelativePathFrom (root).replaceCharacter ('\\', '/') : preset.getFullPathName(); }
    static juce::File fileFor (const Song& s, const juce::File& root) { return s.preset.isEmpty() ? juce::File() : juce::File::isAbsolutePath (s.preset) ? juce::File (s.preset) : root.getChildFile (s.preset); }
};
