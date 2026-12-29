#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "Style.h"

/** Version, language and licence, the privacy policy, and the licences of what we're built from. */
class AboutPanel : public juce::Component
{
public:
    enum Page { about, privacy, licence, notices,
               #if ! (JUCE_IOS || JUCE_ANDROID) // store payment rules
                support,
               #endif
                numPages };

    AboutPanel();
    void show (Page);
    std::function<void()> onLanguageChanged;
    void paint (juce::Graphics&) override;
    void resized() override;

    /** The text of a page as it is displayed. */
    static juce::String textFor (Page);

private:
    void retranslate();

    juce::OwnedArray<juce::TextButton> tabs;
    juce::TextButton languages[3];
    juce::TextEditor body;
    juce::HyperlinkButton source;
    juce::Image icon;
   #if ! (JUCE_IOS || JUCE_ANDROID)
    juce::HyperlinkButton coffee;
    juce::Image kakao, toss;
   #endif
    Page page = about;
};
