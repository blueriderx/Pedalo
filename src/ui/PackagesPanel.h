#pragma once
#include "session/Packages.h"
#include "Style.h"

/** Free plug-ins: those that came along, those to download, and pages of makers who want to hand out theirs themselves. */
class PackagesPanel : public juce::Component,
                      private juce::Timer
{
public:
    explicit PackagesPanel (Packages&);
    void paint (juce::Graphics&) override;
    void resized() override;
    std::function<void (const juce::String& id)> onInstall, onRemove;
    void refresh(); // something was installed or removed

private:
    struct Row;
    void timerCallback() override;
    Packages& packages;
    juce::Viewport viewport;
    juce::Component content;
    juce::OwnedArray<juce::Component> items;
    juce::Array<Row*> rows;
};
