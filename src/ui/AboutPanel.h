#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "Style.h"
#include "session/Updater.h"

/** Version, language and licence, the privacy policy, and the licences of what we're built from. */
class AboutPanel : public juce::Component,
                   private juce::Timer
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
    /** Adds the row about new versions; the updater has to outlive this. */
    void showUpdates (Updater&, bool automatic, std::function<void (bool)> onAutomatic, std::function<void()> onUpdate);
    /** Adds the buttons for a copy of settings and presets. */
    void showBackup (std::function<void()> save, std::function<void()> restore);
    void paint (juce::Graphics&) override;
    void resized() override;

    /** The text of a page as it is displayed. */
    static juce::String textFor (Page);

private:
    void retranslate();
    void timerCallback() override;

    Updater* updater = nullptr;
    juce::ToggleButton automatic;
    juce::TextButton checkNow, saveBackup, restoreBackup;
    bool hasBackup = false;
    juce::Label updateState;
    std::function<void()> update;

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
