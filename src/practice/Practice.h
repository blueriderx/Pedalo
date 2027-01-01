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

    bool isActive() const { return rhythm.isRunning() || player.isPlaying() || recorder.isRecording() || isLooping(); } // anything playing or recording
    bool isLooping() const; // the looper plays or records

    // Message thread: the pattern (with its edits), levels, trainer, speed and key
    juce::ValueTree toTree() const;
    void fromTree (const juce::ValueTree&);

    // Audio thread (prepare: while the device is stopped)
    void prepare (AudioSpec);
    /** l and r: the guitar after the output level, in place. dry: the device's input before any gain, or null. */
    void process (float* l, float* r, const float* dry, int n) noexcept;

private:
    juce::AudioBuffer<float> backing;
};
