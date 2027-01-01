#pragma once
#include <juce_audio_basics/juce_audio_basics.h>

/** One stereo loop of the guitar, up to two minutes, with one undo of the last overdub.

    The buttons are pressed on the message thread and act at the start of the next block. The memory
    (about 90 MB at 48 kHz) is taken at the first press, on the message thread. */
class Looper
{
public:
    enum class State { empty, recording, playing, overdubbing, stopped };
    static constexpr double maxSeconds = 120;

    // Message thread
    void press(); // record -> play -> overdub -> play; from stopped, play
    void stop();
    void clear();
    void undo();
    State state() const { return current; }
    bool canUndo() const { return undoable; }
    double length() const { return lengthSeconds; }
    double position() const { return positionSeconds; }

    std::atomic<float> gainDb { 0 };

    // Audio thread (prepare: while the device is stopped)
    void prepare (double sampleRate);
    /** Records from guitar and adds the loop to l and r. barSamples rounds the first take to whole bars, 0 for none. */
    bool process (const float* guitarL, const float* guitarR, float* l, float* r, int n, double barSamples) noexcept;

private:
    enum class Request { none, press, stop, clear, undo };
    void request (Request);
    void handle (Request, double barSamples) noexcept;
    void finishTake (double barSamples) noexcept;
    bool pending (juce::int64 f) const noexcept; // part of the dub still to be taken out by an undo
    void workOffUndo (juce::int64 frames) noexcept;

    // Requests wait in a small ring, so two quick presses are both seen.
    std::array<std::atomic<Request>, 16> requests {};
    std::atomic<juce::uint32> written { 0 };
    juce::uint32 read = 0;

    std::atomic<State> current { State::empty };
    std::atomic<bool> undoable { false };
    std::atomic<double> lengthSeconds { 0 }, positionSeconds { 0 };

    // Allocated on the message thread while the audio thread leaves them alone
    juce::AudioBuffer<float> base, dub;
    std::atomic<double> allocatedRate { 0 }, rate { 48000 };

    // Audio thread
    juce::int64 size = 0, pos = 0; // frames
    juce::int64 dubStart = 0, dubCovered = 0; // the last overdub, from dubStart, this many frames around the loop
    juce::int64 undone = -1;                  // while an undo is being worked off: how much of the dub is out already
    float gain = 1;
};
