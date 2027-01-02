#pragma once
#include <juce_audio_basics/juce_audio_basics.h>

/** One stereo loop of the guitar, up to two minutes, with undo and redo of the last overdub.

    The buttons are pressed on the message thread and act at the start of the next block. The memory
    (about 90 MB at 48 kHz) is taken at the first press, on the message thread. */
class Looper
{
public:
    enum class State { empty, recording, playing, overdubbing, stopped, armed }; // armed: waits for the first note
    static constexpr double maxSeconds = 120;

    // Message thread
    void press(); // record -> play -> overdub -> play; from stopped, play
    void allocate(); // what press() does first; only needed before begin()
    void stop();
    void clear();
    void undo();
    void redo();
    State state() const { return current; }
    bool canUndo() const { return undoable; }
    bool canRedo() const { return redoable; }
    double length() const { return lengthSeconds; }
    double position() const { return positionSeconds; }
    int layers() const { return numLayers; } // the first take and the overdubs on it
    int bars() const { return numBars; }     // that the first take was fitted to, 0 if there was no rhythm
    /** Peaks of the loop, or of the take so far, evenly spread over it. */
    std::vector<float> overview (int points) const;
    bool canCopy() const { return ! working && (current == State::playing || current == State::stopped); }
    /** The loop at its own level; empty unless canCopy(). */
    juce::AudioBuffer<float> copy() const;
    double sampleRate() const { return rate; }

    std::atomic<float> gainDb { 0 };
    std::atomic<bool> autoStart { false };     // the first press waits for a note
    std::atomic<float> thresholdDb { -40 };    // how loud it has to be

    // Audio thread (prepare: while the device is stopped)
    void prepare (double sampleRate);
    void begin() noexcept; // the first take, from the next sample on
    /** Records from guitar and adds the loop to l and r. barSamples rounds the first take to whole bars, 0 for none. */
    bool process (const float* guitarL, const float* guitarR, float* l, float* r, int n, double barSamples) noexcept;

private:
    enum class Request { none, press, stop, clear, undo, redo };
    void request (Request);
    void handle (Request, double barSamples) noexcept;
    void startTake() noexcept;
    void finishTake (double barSamples) noexcept;
    void reset() noexcept;
    bool pending (juce::int64 f) const noexcept; // part of the dub still to be taken out by an undo, or put back by a redo
    void workOff (juce::int64 frames) noexcept;
    void startWork (float sign) noexcept;
    void notePeak (std::vector<std::atomic<float>>&, juce::int64 f, float l, float r) noexcept;

    // Requests wait in a small ring, so two quick presses are both seen.
    std::array<std::atomic<Request>, 16> requests {};
    std::atomic<juce::uint32> written { 0 };
    juce::uint32 read = 0;

    std::atomic<State> current { State::empty };
    std::atomic<bool> undoable { false }, redoable { false }, working { false };
    std::atomic<int> numLayers { 0 }, numBars { 0 };
    std::atomic<double> lengthSeconds { 0 }, positionSeconds { 0 };

    // Allocated on the message thread while the audio thread leaves them alone
    juce::AudioBuffer<float> base, dub;
    std::atomic<double> allocatedRate { 0 }, rate { 48000 };

    // For drawing: one peak per hundredth of a second, the last overdub by itself so that it can come and go
    static constexpr int peaksPerSecond = 100;
    std::vector<std::atomic<float>> basePeaks = std::vector<std::atomic<float>> ((size_t) (maxSeconds * peaksPerSecond) + 1),
                                    dubPeaks = std::vector<std::atomic<float>> ((size_t) (maxSeconds * peaksPerSecond) + 1);
    std::atomic<bool> dubShown { false };
    std::atomic<juce::int64> shownFrames { 0 };

    // Audio thread
    juce::int64 size = 0, pos = 0; // frames
    juce::int64 dubStart = 0, dubCovered = 0; // the last overdub, from dubStart, this many frames around the loop
    juce::int64 worked = -1;                  // while an undo or redo is being worked off: how much of the dub is done already
    float workSign = -1;                      // -1 takes the dub out, 1 puts it back
    float gain = 1;
};
