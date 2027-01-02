#pragma once
#include "session/Session.h"
#include "Style.h"

/** Which parameters of a plug-in get a knob on its card. */
class KnobPicker : public juce::Component,
                   private juce::ListBoxModel,
                   private juce::ChangeListener
{
public:
    KnobPicker (Session&, int uid);
    ~KnobPicker() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void setFilter (const juce::String&);
    int numListed() const { return listed.size(); }
    void toggle (int row);

private:
    int getNumRows() override { return listed.size(); }
    void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override { toggle (row); }
    void returnKeyPressed (int row) override { toggle (row); }
    juce::String getNameForRow (int row) override { return juce::isPositiveAndBelow (row, listed.size()) ? names[listed[row]] : juce::String(); }
    void changeListenerCallback (juce::ChangeBroadcaster*) override { list.repaint(); repaint(); }
    std::shared_ptr<PluginBlock> block() const { return std::dynamic_pointer_cast<PluginBlock> (session.find (uid)); } // it is replaced by a reload

    Session& session;
    const int uid;
    juce::StringArray ids, names; // of all parameters
    juce::Array<int> listed;
    juce::TextEditor search;
    juce::ListBox list;
};
