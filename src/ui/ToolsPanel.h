#pragma once
#include "engine/PitchDetector.h"
#include "PracticePanel.h"

class TunerPanel : public juce::Component
{
public:
    explicit TunerPanel (bool isSmall = false) : small (isSmall) {}
    void update (std::optional<float> hz);
    void paint (juce::Graphics&) override;

private:
    const bool small; // beside the chain: the output stays on
    PitchDetector::Note note;
    float shownCents = 0;
    bool active = false;
    int missed = 0;
};

/** The tuner and the rhythm beside the chain, each with a button to see it large. */
class SideTools : public juce::Component
{
public:
    explicit SideTools (PracticeHost&);
    ~SideTools() override;
    void refresh(); // message thread, often
    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int width = 224;
    TunerPanel tuner { true };
    std::function<void()> onLargeTuner, onLargeRhythm;

private:
    struct Parts;
    std::unique_ptr<Parts> parts;
};

/** The song under the chain: where it is, play and record, speed and key. */
class SongStrip : public juce::Component,
                  public juce::FileDragAndDropTarget
{
public:
    explicit SongStrip (PracticeHost&);
    ~SongStrip() override;
    void refresh();
    void paint (juce::Graphics&) override;
    void resized() override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

    static constexpr int height = 92;
    std::function<void()> onLarge;

private:
    PracticeHost& host;
    struct Parts;
    std::unique_ptr<Parts> parts;
};
