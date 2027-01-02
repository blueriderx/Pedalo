#pragma once
#include "BlockCard.h"

/** The row of buttons above the chain, one for each kind of block. It scrolls sideways where there is no room for all. */
class BlockShelf : public juce::Component
{
public:
    static constexpr int height = 34; // of a row
    BlockShelf();
    void setKinds (const juce::StringArray& names);
    /** Two rows where one is too narrow for all of them. On a phone there is one, to be swiped. */
    int heightFor (int width, int rowHeight, bool oneRow) const;
    std::function<void (int kind, juce::Component& button)> onChoice;
    void resized() override;

private:
    std::vector<int> widths (int padding) const;
    int rows = 1; // as they are laid out
    juce::Viewport viewport;
    juce::Component row;
    juce::OwnedArray<juce::TextButton> buttons;
};

/** The built-in blocks with their pictures: of one kind, or by kind with tabs at the side. */
class BlockPicker : public juce::Component,
                    private juce::Timer
{
public:
    struct Entry
    {
        juce::String name;
        BlockType type;
        int model = -1; // of an amp or a cabinet
        bool enabled = true;
        std::function<void()> add;
    };
    struct Group
    {
        juce::String name;
        std::vector<Entry> entries;
        std::function<juce::PopupMenu()> menu; // instead of entries: plug-ins, which have no pictures
    };

    BlockPicker (Session&, BlockCard::Listener&, std::vector<Group>);
    ~BlockPicker() override;

    std::function<void()> onDone; // something was chosen
    void choose (int group);
    juce::Point<int> sizeFor (juce::Rectangle<int> available) const;

    void resized() override;
    void paint (juce::Graphics&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    struct Tile;
    void timerCallback() override; // draws the pictures one after the other, so that it opens at once
    bool isNarrow() const { return getWidth() < 560; }

    Session& session;
    BlockCard::Listener& listener;
    std::vector<Group> groups;
    juce::OwnedArray<juce::TextButton> tabs;
    juce::ComboBox tabBox; // on phones
    juce::Viewport viewport;
    juce::Component grid;
    juce::OwnedArray<Tile> tiles;
    int shown = -1;
};
