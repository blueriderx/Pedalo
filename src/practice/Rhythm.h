#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>

enum class Drum { kick, snare, closedHat, openHat, ride, tom, crash, click, numDrums };
constexpr int numDrums = (int) Drum::numDrums;

struct Pattern
{
    static constexpr int maxSteps = 32;
    juce::String id, korean, english;
    int steps = 4, stepsPerBeat = 1, beatsPerBar = 4;
    float swing = 0; // 0 straight, 1 the offbeats a triplet late
    std::array<std::array<juce::uint8, maxSteps>, numDrums> hits {}; // 0 none, 1 soft, 2 normal, 3 accent

    int stepsPerBar() const { return juce::jmax (1, stepsPerBeat * beatsPerBar); }
};

/** Metronome and drum machine, synthesised (no samples). The tempo is Engine::bpm, in beats per minute. */
class Rhythm
{
public:
    explicit Rhythm (std::atomic<float>& bpm);

    static const std::vector<Pattern>& builtIn(); // the first is the metronome (clicks only)
    static const char* drumId (Drum);

    // Message thread
    void setPattern (const Pattern&);
    Pattern pattern() const { return chosen; }
    void setHit (Drum, int step, int velocity); // edits the current pattern while it plays
    void start (int countInBars = 0);
    void stop();
    bool isRunning() const { return running; }
    bool isCountingIn() const { return countingIn; }
    int currentStep() const { return step; } // -1 while stopped or counting in

    struct Trainer
    {
        bool on = false;
        float addBpm = 5;
        int everyBars = 4;
        float targetBpm = 160;
    };
    void setTrainer (bool on, float addBpm, int everyBars, float targetBpm);
    Trainer trainer() const;

    std::atomic<float> gainDb { 0 };

    // Audio thread
    void prepare (double sampleRate);
    /** Adds the drums to l and r; returns whether anything sounded. */
    bool process (float* l, float* r, int n) noexcept;
    double barSamples() const noexcept; // 0 while stopped
    int barBeats() const noexcept { return beatsPerBar.load (std::memory_order_relaxed); }
    /** From the next sample to the next beat, or bar line, at the tempo as it is now. Below 1: it is that sample. */
    double samplesToBeat (bool barLine) const noexcept;

private:
    struct Voice
    {
        Drum drum = Drum::click;
        float amp = 0, env = 0, decay = 1, sweep = 0, sweepDecay = 0, phase = 0, frequency = 0, previous = 0; // sweep: pitch or second envelope
        int age = 0;
        juce::uint32 seed = 1;
    };
    void trigger (Drum, float amp) noexcept;
    float render (Voice&) noexcept;

    std::atomic<float>& bpm;
    Pattern chosen; // message thread
    // What the audio thread plays; single fields may change under it, which at worst plays one odd step.
    std::array<std::array<std::atomic<juce::uint8>, Pattern::maxSteps>, numDrums> hits;
    std::atomic<int> steps { 4 }, stepsPerBeat { 1 }, beatsPerBar { 4 };
    std::atomic<float> swing { 0 };
    std::atomic<bool> trainerOn { false };
    std::atomic<float> trainerAdd { 5 }, trainerTarget { 160 };
    std::atomic<int> trainerEvery { 4 };

    std::atomic<bool> running { false }, countingIn { false };
    std::atomic<int> startRequest { 0 }, step { -1 }; // startRequest: count-in bars + 1

    // Audio thread
    double sampleRate = 48000, toHit = 0;
    juce::int64 counter = 0; // steps since start, count-in included
    int countInSteps = 0, barsDone = 0;
    float gain = 1;
    juce::uint32 noiseSeed = 1;
    std::array<Voice, 24> voices;
};
