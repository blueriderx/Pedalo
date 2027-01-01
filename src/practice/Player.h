#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>
#include <memory>

namespace signalsmith::stretch { template <typename Sample, class RandomEngine> struct SignalsmithStretch; }

/** One file of a backing track (a stem). Written by the UI, read by the audio thread. */
struct Track
{
    juce::String name; // message thread
    std::atomic<float> gainDb { 0 };
    std::atomic<bool> muted { false }, soloed { false };
};

/** Backing tracks: one to six files on one time line, slowed down or transposed with Signalsmith Stretch. */
class Player : private juce::AsyncUpdater
{
public:
    static constexpr int maxTracks = 6;
    static constexpr double maxSeconds = 15 * 60;

    Player();
    ~Player() override;

    // Message thread
    /** Reads in the background; done gets an empty string on success. Tracks keep their levels only when the same files are reloaded. */
    void load (const juce::Array<juce::File>&, std::function<void (juce::String error)> done);
    void unload();
    bool isLoaded() const { return song != nullptr; }
    bool isLoading() const { return loading > 0; }
    juce::Array<juce::File> files() const { return loadedFiles; }
    int numTracks() const;
    void play() { playing = true; }
    void pause() { playing = false; }
    void seek (double seconds) { seekTo = juce::jmax (0.0, seconds); }
    double position() const { return positionSeconds; }
    double length() const;
    bool isPlaying() const { return playing; }
    void setLoop (double a, double b);
    void clearLoop() { loopEnd = -1.0; }
    bool hasLoop() const { return loopEnd.load() > loopStart.load(); }
    double loopStartSeconds() const { return loopStart; }
    double loopEndSeconds() const { return loopEnd; }
    std::vector<float> overview (int points) const; // peaks of the mix, for drawing
    /** The whole song at its original speed and key, with the levels, mutes and solos as they are now. */
    void exportMix (const juce::File& wav, std::function<void (juce::String error)> done) const;

    std::array<Track, maxTracks> tracks;
    std::atomic<float> speed { 1 };     // 0.25 to 1.5, the pitch stays
    std::atomic<float> semitones { 0 }; // -12 to 12
    std::atomic<float> gainDb { 0 };

    // Audio thread (prepare: while the device is stopped)
    void prepare (double sampleRate, int maxBlock);
    /** Adds the backing track to l and r; returns whether anything sounded. */
    bool process (float* l, float* r, int n) noexcept;

private:
    struct Song
    {
        double sampleRate = 0;
        juce::int64 length = 0;                   // frames
        std::vector<std::vector<juce::int16>> data; // per track, interleaved stereo
    };
    using Stretch = signalsmith::stretch::SignalsmithStretch<float, void>;

    void handleAsyncUpdate() override; // the device's sample rate changed: read the files again
    void publish (std::shared_ptr<Song>);
    void mix (juce::int64 frame, float& l, float& r) const noexcept;
    void read (juce::int64& frame, int n, float* l, float* r) noexcept; // follows the loop
    void updateGains() noexcept;

    std::shared_ptr<Song> song; // message thread
    juce::Array<juce::File> loadedFiles;
    std::function<void (juce::String)> lastDone;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
    std::atomic<int> loading { 0 }, generation { 0 };

    std::atomic<Song*> live { nullptr };
    std::atomic<bool> busy { false }, playing { false };
    std::atomic<double> seekTo { -1 }, positionSeconds { 0 }, loopStart { 0 }, loopEnd { -1 }, rate { 48000 };

    // Audio thread
    std::unique_ptr<Stretch> stretch;
    juce::AudioBuffer<float> input, output;
    juce::int64 frame = 0, tail = -1, tailDone = 0; // tail: the old position, while a loop's seam fades
    double owed = 0; // input frames the stretcher is due, carried between blocks
    bool stretching = false;
    float lastSemitones = 0;
    std::array<float, maxTracks> gains {}, targets {};
    const Song* playingSong = nullptr;

    JUCE_DECLARE_NON_COPYABLE (Player)
};
