#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "Style.h"

/** Version and licence, the privacy policy, and the licences of what we're built from. */
class AboutPanel : public juce::Component
{
public:
    enum Page { about, privacy, licence, notices, numPages };

    AboutPanel();
    void show (Page);
    void paint (juce::Graphics&) override;
    void resized() override;

    /** The text of a page as it is displayed. */
    static juce::String textFor (Page);

private:
    juce::OwnedArray<juce::TextButton> tabs;
    juce::TextEditor body;
    juce::HyperlinkButton source;
    juce::Image icon;
    Page page = about;
};
