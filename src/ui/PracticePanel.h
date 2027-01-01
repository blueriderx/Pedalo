#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "session/Session.h"
#include "Style.h"
#if PEDALO_SEPARATION
#include "practice/Separator.h"
#endif

/** What outlives the practice window: the take being recorded, the separator, and what went wrong. Owned by MainComponent. */
class PracticeHost
{
public:
    PracticeHost (Session&, const juce::File& dataFolder);

    Session& session;
    Practice& practice;
    int countInBars = 0; // before the rhythm starts
    std::function<juce::File()> newTake = [] { return Recorder::newTakeFolder(); }; // tests record elsewhere

    void startRhythm() { practice.rhythm.start (countInBars); }
    bool startRecording();
    /** `then` comes once the take is closed and Mix.wav written, or at once if nothing is recording. */
    void stopRecording (std::function<void()> then = {});
    bool isStopping() const { return stopping; }
    juce::File lastTake;
    bool mixReady = false; // lastTake has its Mix.wav

    /** Into the backing player; the track `muted` (if any) starts muted. */
    void load (const juce::Array<juce::File>&, int muted = -1);

    /** Message thread, often: ends a take that the disk or the device cut short. */
    void poll();

    void say (const juce::String&, bool isError);
    juce::String message;
    bool messageIsError = false;
    std::function<void (const juce::String&)> notify; // the main window's status bar

   #if PEDALO_SEPARATION
    Separator separator;
    /** The song that is loaded alone, into six tracks; fetches the model first if it isn't there. */
    void split (bool download);
   #endif

private:
    bool stopping = false;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true); // the player and recorder call back after we may be gone
    juce::File songToSplit;
};

/** Metronome and drums, backing tracks, the looper and recording, on four tabs. */
class PracticePanel : public juce::Component,
                      public juce::FileDragAndDropTarget,
                      private juce::Timer
{
public:
    enum Tab { rhythm, backing, looper, recording, numTabs };

    explicit PracticePanel (PracticeHost&);
    ~PracticePanel() override;
    void showTab (Tab);
    Tab currentTab() const { return shown; }

    void paint (juce::Graphics&) override;
    void resized() override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

    static bool isSong (const juce::File&);
    /** Tests: the texts of visible children that don't fit their space. */
    static juce::StringArray cutOff (juce::Component&);

    struct Page;

private:
    void timerCallback() override;

    PracticeHost& host;
    std::array<juce::TextButton, numTabs> tabs;
    std::array<std::unique_ptr<Page>, numTabs> pages;
    juce::Viewport viewport;
    std::unique_ptr<juce::Component> footer; // what the host last said
    Tab shown = rhythm;
};
