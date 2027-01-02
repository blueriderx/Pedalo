#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include "Block.h"
#include "Limiter.h"
#include "Pitch.h"
#include "PitchDetector.h"
#include "practice/Practice.h"

/** Runs the chain: input gain -> blocks -> mute -> output gain. Blocks in lanes A and B run side by
    side, up to the MixBlock after them; the order in the list is shared, A, B, mix, shared.

    The audio thread never locks, allocates or frees. The message thread hands over a complete
    new chain through an atomic pointer; the audio thread fades out, swaps, fades back in, and
    hands the old chain back to be deleted on the message thread. */
class Engine : public juce::AudioIODeviceCallback,
               public juce::AudioPlayHead
{
public:
    using Blocks = std::vector<BlockPtr>;

    Engine();
    ~Engine() override;

    // Message thread
    void setChain (Blocks);
    void collectGarbage();
    AudioSpec getSpec() const;
    bool isRunning() const { return running; }
    void readTunerWindow (std::vector<float>& window); // keeps the newest PitchDetector::windowSize samples

    std::atomic<float> inputGainDb { 0 }, outputGainDb { 0 }, bpm { 120 };
    std::atomic<int> inputChannel { 0 };
    std::atomic<float> inputSemitones { 0 }; // the guitar in another tuning, before the chain; the tuner and DI.wav have it as it is played
    std::atomic<bool> muted { false }, tunerActive { false }; // tunerActive: with the output off
    std::atomic<bool> tunerListening { false };               // for the small tuner, which leaves it on

    std::atomic<float> chainLevelDb { 0 };   // evens out presets; saved with them, and apart from the player's own output level
    std::atomic<bool> limiterOn { true };    // otherwise peaks are cut off
    std::atomic<float> standbyMinutes { 0 }; // without playing, until the blocks are left out to rest the CPU; 0: never
    bool isStandingBy() const { return standingBy; }
    void wake() { wakeWanted = true; }
    static constexpr float standbyThreshold = 0.0018f; // -55 dBFS at the input, before its gain

    /** While set, blocks note their peaks, and what leaves the chain is measured whenever the guitar plays. */
    std::atomic<bool> measuring { false };
    void startMeasuring();
    std::atomic<juce::int64> measuredSamples { 0 };
    std::atomic<double> measuredEnergy { 0 }; // the sum of squares, over both channels
    std::atomic<float> measuredPeak { 0 };

    // Peaks since the last read
    std::atomic<float> inputPeak { 0 }, outputPeak { 0 };
    std::atomic<int> deviceLatencySamples { 0 };

    Practice practice { bpm }; // after the output level, before the ceiling

    /** The whole signal path; public so that tests can drive it without a sound card. */
    void process (const float* const* in, int numIn, float* const* out, int numOut, int numSamples) noexcept;

    /** Worker thread: sends a recording through the chain as it is now, faster than real time, while the device plays silence.
        `write` gets what leaves the output level, as loud as unmuted, moved earlier by `latency` samples. Returns false if
        write did, or if the device stopped or changed meanwhile. */
    bool render (const std::vector<float>& input, int latency, const std::function<bool (const float* l, const float* r, int n)>& write, std::atomic<float>& progress);

    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const*, int, int, const juce::AudioIODeviceCallbackContext&) override;

    void start (AudioSpec); // what audioDeviceAboutToStart does, minus the device
    void stop();

    juce::Optional<PositionInfo> getPosition() const override;

private:
    struct Chain
    {
        Blocks blocks;
        std::vector<Lane> lanes; // of each block, as they were when the chain was made
        int mix = -1;            // index of the MixBlock
    };

    void processGuitar (const float* source, int numSamples, bool offline) noexcept; // into work, up to the output level
    void endRender() noexcept;
    void processChunk (int numSamples) noexcept;
    void updateStandby (float rawPeak, int numSamples) noexcept;
    void prepareAll (Chain&);

    mutable juce::CriticalSection control; // message thread vs. device start/stop; never taken while processing
    AudioSpec spec;
    std::atomic<bool> running { false };

    std::atomic<Chain*> pending { nullptr }, retired { nullptr };
    std::unique_ptr<Chain> current { new Chain }; // the audio thread's, while running

    enum class Chains { live, wanted, away }; // away: the chain is the render thread's, and the audio thread leaves it alone
    std::atomic<Chains> chains { Chains::live };
    std::atomic<bool> rendering { false }, renderCancel { false };

    juce::AudioBuffer<float> work, laneB, di;
    float fade = 1;
    Limiter limiter;
    PitchBlock inputPitch;
    std::atomic<bool> standingBy { false }, wakeWanted { false }, measureReset { false };
    juce::int64 quietSamples = 0;
    float awake = 1; // the fade into and out of standby
    int playing = 0; // samples left that count as played, after the last loud enough one
    juce::SmoothedValue<float> inGain, outGain;
    std::atomic<juce::int64> samplePosition { 0 };

    juce::AbstractFifo tunerFifo { 1 << 15 };
    std::vector<float> tunerData = std::vector<float> (1 << 15);

    JUCE_DECLARE_NON_COPYABLE (Engine)
};
