#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "session/Session.h"
#include "Style.h"
#if PEDALO_SEPARATION
#include "practice/Separator.h"
#endif

/** What outlives the practice view and the rhythm window: the take being recorded, the separator, and what went wrong. Owned by MainComponent. */
class PracticeHost
{
public:
    PracticeHost (Session&, const juce::File& dataFolder);

    Session& session;
    Practice& practice;
    int countInBars = 0; // before the rhythm starts
    std::function<juce::File()> newTake = [] { return Recorder::newTakeFolder(); }; // tests record elsewhere

    void startRhythm() { practice.rhythm.start (countInBars); }
    int armedGuitar = 0; // the lane that the next take goes to
    /** The song plays along from where it is. The take is then put on its lane, in place of the one there (whose files stay). */
    bool startRecording();
    void toggleRecording() { practice.recorder.isRecording() ? stopRecording() : (void) startRecording(); }
    /** `then` comes once the take is closed and Mix.wav written, or at once if nothing is recording. */
    void stopRecording (std::function<void()> then = {});
    bool isStopping() const { return stopping; }
    std::vector<float> livePeaks; // of the take being recorded, evenly spread over it
    juce::File lastTake;
    bool mixReady = false; // lastTake has its Mix.wav

    void togglePlay();
    void stopPlaying(); // and a take, if one is being recorded
    void openSongs();   // asks for the files
    void unload();
    /** Asks for a file and has `how` write it, then says how that went. */
    void exportTo (const juce::String& name, std::function<void (const juce::File&, std::function<void (juce::String error)>)> how);

    /** Into the backing player, or once the take has ended; the track `muted` (if any) starts muted. */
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
    int takeLane = 0, waitingMuted = -1;
    float takeSpeed = 1;
    juce::Array<juce::File> waiting; // to be loaded after the take
    std::unique_ptr<juce::FileChooser> chooser;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true); // the player and recorder call back after we may be gone
    juce::File songToSplit;
};

/** One of the practice tools: backing track, looper or recording, each in the main window, or metronome and drums, in a window of their own. */
class PracticePanel : public juce::Component,
                      public juce::FileDragAndDropTarget,
                      private juce::Timer
{
public:
    enum Kind { rhythm, backing, looper, recording, numKinds };

    PracticePanel (PracticeHost&, Kind);
    ~PracticePanel() override;
    const Kind kind;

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
    std::unique_ptr<Page> page;
    juce::Viewport viewport;
    std::unique_ptr<juce::Component> footer; // what the host last said
};
