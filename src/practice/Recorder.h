#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

/** Records a take into one folder: Guitar.wav (the effected sound, stereo), DI.wav (the input before any gain,
    mono), Backing.wav (what played along, if anything did) and, once stopped, Mix.wav. All 24 bit.

    The guitar is heard after the backing it answers, by the round trip through the device and the chain, so it
    is moved earlier by that much. The headers are rewritten every second: a crash leaves files that open. */
class Recorder
{
public:
    Recorder();
    ~Recorder();

    /** A new folder named after the time, in Music/Pedalo on desktops and in the app's Documents on phones. */
    static juce::File newTakeFolder();

    // Message thread
    /** latencySamples: device input + output + chain; the DI, which skips the chain, moves by the device's part only. */
    bool start (const juce::File& folder, int latencySamples, int chainLatencySamples, juce::String& error);
    /** Closes the files, then writes Mix.wav in the background; done gets an error or an empty string. */
    void stop (std::function<void (juce::String error)> done);
    bool isRecording() const { return active; }
    double seconds() const;
    bool failed() const { return *failure; } // the disk is full or went away; stop() to keep what is there
    bool interrupted() const { return cut; }  // the device stopped or changed its sample rate; stop() to keep what is there
    juce::File folder() const { return take; }
    float takePeak() { return peak.exchange (0); } // the loudest guitar sample since the last call, for drawing

    // Audio thread (prepare: while the device is stopped)
    void prepare (double sampleRate, int maxBlock);
    void deviceStopped() { if (active) cut = true; }
    /** Returns whether this block was the first of a take. */
    bool process (const float* guitarL, const float* guitarR, const float* dry, const float* backingL, const float* backingR, int n) noexcept;

private:
    class Stream;
    struct File
    {
        std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer;
        int skip = 0; // samples to drop at the start, for the alignment
    };
    bool open (File&, const juce::String& name, int channels, int skip, juce::String& error);
    void write (File&, const float* const* data, int n) noexcept;

    juce::TimeSliceThread thread { "Recorder" };
    File guitar, di, backing;
    juce::File take;
    std::atomic<bool> active { false }, busy { false }, heardBacking { false }, cut { false };
    std::shared_ptr<std::atomic<bool>> failure = std::make_shared<std::atomic<bool>> (false);
    std::atomic<juce::int64> samples { 0 };
    std::atomic<float> peak { 0 };
    std::atomic<double> rate { 48000 }, deviceRate { 48000 }; // rate: that of the take
    juce::AudioBuffer<float> dryCopy;
};
