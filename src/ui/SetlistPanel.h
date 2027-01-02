#pragma once
#include "session/Setlist.h"
#include "Style.h"

/** Edits the setlists, and chooses the one to play. */
class SetlistPanel : public juce::Component
{
public:
    /** `presets` are offered for the songs, by these names; `here` is the preset in use and its scene. */
    SetlistPanel (Setlists&, juce::File root, juce::Array<juce::File> presets, std::function<std::pair<juce::File, int>()> here);
    ~SetlistPanel() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    std::function<void()> onChange;
    std::function<void (int song)> onPlay;

    void addList();
    void addSong();

private:
    struct Row;
    void rebuild();
    void changed (bool structure);
    Setlist* shown() { return juce::isPositiveAndBelow (index, (int) lists.lists.size()) ? &lists.lists[(size_t) index] : nullptr; }

    Setlists& lists;
    const juce::File root;
    const juce::Array<juce::File> presets;
    const std::function<std::pair<juce::File, int>()> here;
    int index = 0;
    juce::ComboBox listBox;
    juce::TextButton newList, deleteList, addButton;
    juce::ToggleButton play;
    juce::TextEditor name;
    juce::Viewport viewport;
    juce::Component content;
    juce::OwnedArray<Row> rows;
};
