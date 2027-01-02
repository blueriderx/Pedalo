#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "practice/JamTracks.h"
#include "practice/SongBook.h"
#include "session/Session.h"
#include "Style.h"
#include <thread>
#if PEDALO_SEPARATION
#include "practice/Separator.h"
#endif

/** What outlives the practice view and the rhythm window: the take being recorded, the separator, and what went wrong. Owned by MainComponent. */
class PracticeHost
{
public:
    PracticeHost (Session&, const juce::File& dataFolder);
    ~PracticeHost();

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

    // Punch-in: only the marked part of the armed lane's take is recorded again
    bool punching = false; // as chosen; a take then begins two seconds earlier, or at the part itself after a count-in, and ends by itself
    /** Why that can't be done now; empty if it can. */
    juce::String punchProblem() const;
    struct Part { double from = 0, to = 0; };
    std::optional<Part> punchNow() const { return punch ? std::optional<Part> ({ punch->from, punch->to }) : std::nullopt; } // while it is recorded
    /** The armed lane's take as it was before its last punch-in. */
    bool canUndoPunch() const;
    void undoPunch();

    // Re-amping: the take's own input (DI.wav) through the chain again, so that its tone can be chosen without playing
    /** What the lane's take was played with: the DI.wav beside it, or the file itself if it is none of ours. */
    juce::File diOf (int lane) const;
    /** While the song plays, the armed lane's DI goes into the chain in place of the guitar. */
    void listenThroughChain (bool on);
    /** Makes the armed lane's take anew with the chain as it is now. The file it had stays. */
    void renderTake();
    void cancelRender() { renderStop = true; }
    bool isRendering() const { return renderer.joinable(); }
    float renderProgress() const { return progress; }
    void openTake(); // asks for a recording, and puts it on the armed lane where the song stands now
    void openTake (const juce::File&);

    void togglePlay();
    bool isPlaying() const { return practice.player.isPlaying() || practice.isCounting (Practice::songLoop); } // or about to
    void pressLooper() { practice.pressLooper (countTempo()); }
    /** The beat that is being counted in, as text; empty if none is. */
    juce::String countedBeat (int what = Practice::anything) const;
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
    SongBook songs;     // opened lately, with the parts marked in them
    JamTracks& jam();   // read when it is first wanted
    juce::File webFolder() const { return dataFolder.getChildFile ("WebView"); } // what the YouTube player keeps

    /** Plays the loop of the backing track faster every few times. */
    struct SpeedUp
    {
        bool on = false;
        float add = 5, target = 100; // percent
        int every = 2, seen = 0;
    };
    SpeedUp speedUp;

    juce::String message;
    bool messageIsError = false;
    std::function<void (const juce::String&)> notify; // the main window's status bar

   #if PEDALO_SEPARATION
    Separator separator;
    /** The song that is loaded alone, into six tracks; fetches the model first if it isn't there. */
    void split (bool download);
   #endif

private:
    double countTempo() const; // of the song where there is one to count to, else that of the rhythm

    struct Punch
    {
        double from = 0, to = 0, latency = 0; // latency: seconds that the recorder drops
        Player::TakeInfo old;
        juce::File oldDi, folder;
    };
    std::optional<Punch> punch; // from the start of its recording until it is joined to the old take
    struct Undo { int lane = 0; Player::TakeInfo before; juce::File after; };
    std::optional<Undo> undo;
    void joinPunch (juce::String error, std::function<void()> then);
    void putOnLane (int lane, const juce::File&, double start, float speed);

    void rendered (int lane, juce::File, juce::String error);
    std::thread renderer;
    std::atomic<bool> renderStop { false };
    std::atomic<float> progress { 0 };

    const juce::File dataFolder;
    std::unique_ptr<JamTracks> jamTracks;
    bool stopping = false, mixWasReady = false;
    juce::File takeBefore; // lastTake again, if the count-in of the next one is cancelled
    int takeLane = 0, waitingMuted = -1;
    float takeSpeed = 1;
    juce::Array<juce::File> waiting; // to be loaded after the take
    std::unique_ptr<juce::FileChooser> chooser;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true); // the player and recorder call back after we may be gone
    juce::File songToSplit;
};

/** One of the practice tools: backing track, jam tracks, looper or recording, each in the main window, or metronome and drums, in a window of their own. */
class PracticePanel : public juce::Component,
                      public juce::FileDragAndDropTarget,
                      private juce::Timer
{
public:
    enum Kind { rhythm, backing, looper, recording, jam, numKinds };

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
    juce::PopupMenu menu() const; // the page's own, as its menu button shows it

private:
    void timerCallback() override;

    PracticeHost& host;
    std::unique_ptr<Page> page;
    juce::Viewport viewport;
    std::unique_ptr<juce::Component> footer; // what the host last said
};
