#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "session/MidiController.h"
#include "Style.h"

/** The footswitch window: ports, options, and who listens to which switch. */
class MidiPanel : public juce::Component,
                  private juce::ChangeListener,
                  private juce::Timer
{
public:
    MidiPanel (MidiController&, Session&);
    ~MidiPanel() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Row;
    void changeListenerCallback (juce::ChangeBroadcaster*) override { rebuild(); }
    void timerCallback() override;
    void rebuild();
    void chooseKnob (juce::Component& button);

    MidiController& midi;
    Session& session;
    juce::Viewport viewport;
    juce::Component content;
    juce::OwnedArray<juce::Component> items;
    juce::String shownMessage;
};
