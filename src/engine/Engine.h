#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include "Block.h"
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
    std::atomic<bool> muted { false }, tunerActive { false }; // tunerActive: with the output off
    std::atomic<bool> tunerListening { false };               // for the small tuner, which leaves it on

    // Peaks since the last read
    std::atomic<float> inputPeak { 0 }, outputPeak { 0 };
    std::atomic<int> deviceLatencySamples { 0 };

    Practice practice { bpm }; // after the output level, before the ceiling

    /** The whole signal path; public so that tests can drive it without a sound card. */
    void process (const float* const* in, int numIn, float* const* out, int numOut, int numSamples) noexcept;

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

    void processChunk (int numSamples) noexcept;
    void prepareAll (Chain&);

    mutable juce::CriticalSection control; // message thread vs. device start/stop; never taken while processing
    AudioSpec spec;
    std::atomic<bool> running { false };

    std::atomic<Chain*> pending { nullptr }, retired { nullptr };
    std::unique_ptr<Chain> current { new Chain }; // the audio thread's, while running

    juce::AudioBuffer<float> work, laneB;
    float fade = 1;
    juce::SmoothedValue<float> inGain, outGain;
    std::atomic<juce::int64> samplePosition { 0 };

    juce::AbstractFifo tunerFifo { 1 << 15 };
    std::vector<float> tunerData = std::vector<float> (1 << 15);

    JUCE_DECLARE_NON_COPYABLE (Engine)
};
