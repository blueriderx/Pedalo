#pragma once
#include "engine/Block.h"
#include "Looper.h"
#include "Player.h"
#include "Recorder.h"
#include "Rhythm.h"

/** The practice tools, played after the guitar's output level: looper, backing track and drums are added to the
    guitar, and the recorder hears both. With all of them off the output is untouched. */
class Practice
{
public:
    explicit Practice (std::atomic<float>& bpm) : rhythm (bpm) {}

    Rhythm rhythm;
    Player player;
    Looper looper;
    Recorder recorder;
    std::atomic<double> takeStart { 0 }; // where in the song the take began whose recording started last

    bool isActive() const { return rhythm.isRunning() || player.isPlaying() || recorder.isRecording() || isLooping() || isCounting(); } // anything playing or recording
    bool isLooping() const; // the looper plays, records or waits for a note

    // Message thread: a count-in before something starts. It takes its beat from the rhythm if that runs (and then begins
    // at a bar line), else from `tempo`. Its clicks are heard, but are in no take and no loop.
    enum Counted { looperTake = 1, recorderTake = 2, songLoop = 4, anything = 7 };
    std::atomic<int> countInBars { 0 }; // 0: things start at once
    void countIn (Counted, double tempo); // joins the count that is under way, if there is one
    /** Returns false if it was too late, or there was nothing to cancel. */
    bool cancelCount (int what = anything);
    bool isCounting (int what = anything) const { return (counting.load() & what) != 0; }
    /** The beat of the bar being counted, from 1; 0 while waiting for the bar line. */
    int countedBeat() const { const auto b = beat.load(); return b == 0 ? 0 : (b - 1) % juce::jmax (1, rhythm.barBeats()) + 1; }
    /** The looper's button and its stop, with the count-in before a first take. */
    void pressLooper (double tempo);
    void stopLooper();

    // Message thread: the pattern (with its edits), levels, trainer, speed and key
    juce::ValueTree toTree() const;
    void fromTree (const juce::ValueTree&);

    // Audio thread (prepare: while the device is stopped)
    void prepare (AudioSpec);
    /** l and r: the guitar after the output level, in place. dry: the device's input before any gain, or null. */
    void process (float* l, float* r, const float* dry, int n) noexcept;

private:
    void run (float* l, float* r, const float* dry, int n) noexcept;
    void onBeat() noexcept;
    void startCounted() noexcept;
    void addClick (float* l, float* r, int n) noexcept;

    static constexpr int starting = 8; // the audio thread is just starting what was counted in
    std::atomic<int> counting { 0 };   // what is waiting (Counted), `starting`, and above those a number for each count
    std::atomic<int> beat { 0 };
    std::atomic<double> countTempo { 120 };

    // Audio thread
    double sampleRate = 48000, toBeat = 0, beatLength = 24000;
    int count = 0, beatsDone = 0, beatsToCount = 0;
    bool justCounted = false;
    float clickAmp = 0, clickEnv = 0, clickPhase = 0, clickFrequency = 0;

    juce::AudioBuffer<float> backing;
};
