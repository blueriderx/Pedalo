#pragma once
#include "PracticeParts.h"
#include "session/Tone3000.h"

/** TONE3000: the player's key, what is popular there and what they have kept, and the way to its own catalogue in the browser. */
class Tone3000Panel : public juce::Component,
                      private juce::ListBoxModel
{
public:
    /** forBlock: the files go into a block that is there, and not to a new one. */
    Tone3000Panel (Tone3000&, bool forBlock);
    ~Tone3000Panel() override;

    std::function<void (const juce::File&)> onFile;
    void setForBlock (bool);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Picture;
    int getNumRows() override { return (int) tones.size(); }
    void paintListBoxItem (int, juce::Graphics&, int, int, bool) override {}
    juce::Component* refreshComponentForRow (int, bool, juce::Component*) override;
    juce::String getNameForRow (int row) override { return juce::isPositiveAndBelow (row, (int) tones.size()) ? tones[(size_t) row].title : juce::String(); }
    void selectedRowsChanged (int row) override;
    void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override;

    void sync();               // after the key, the sign-in or the chosen tone changed
    void show (Tone3000::List);
    void choose (const Tone3000::Tone&);
    const juce::Image* picture (const juce::String& url); // asks for it if it isn't there

    Tone3000& source;
    bool forBlock, editing = false, loading = false;
    std::optional<Tone3000::List> list;
    std::vector<Tone3000::Tone> tones;
    std::optional<Tone3000::Tone> chosen;
    std::vector<Tone3000::Model> models;
    std::map<juce::String, juce::Image> images; // an empty one is on its way, or can't be read

    juce::TextEditor key;
    juce::TextButton saveKey, getKey, cancelKey, browse, account, load, page;
    juce::OwnedArray<juce::TextButton> tabs;
    juce::ListBox rows { {}, this };
    juce::ComboBox model;
    juce::TextEditor about;
    parts::Note intro { 14.5f, style::text }, status { 13.5f }, title { 17, style::text, true }, facts { 13.5f };
    juce::Rectangle<int> card, image;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Tone3000Panel)
};
