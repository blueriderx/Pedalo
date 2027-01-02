#pragma once
#include <juce_core/juce_core.h>
#include <vector>

/** The songs opened lately, and the parts of each that were marked to be practised. */
class SongBook
{
public:
    explicit SongBook (juce::File whereToKeepIt); // may be no file (tests)

    struct Part { juce::String name; double from = 0, to = 0; };
    struct Entry { juce::StringArray files; std::vector<Part> parts; }; // one file, or the tracks of one song
    static constexpr int mostSongs = 20, mostParts = 12;

    const std::vector<Entry>& songs() const { return entries; } // newest first
    void opened (const juce::Array<juce::File>&);
    const Entry* find (const juce::Array<juce::File>&) const;
    void addPart (const juce::Array<juce::File>&, Part);
    void removePart (const juce::Array<juce::File>&, int index);

private:
    void save() const;
    Entry* findEntry (const juce::Array<juce::File>&);
    std::vector<Entry> entries;
    const juce::File file;
};
