#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>
#include <memory>
#include <optional>
#include "SongAnalysis.h"

namespace signalsmith::stretch { template <typename Sample, class RandomEngine> struct SignalsmithStretch; }

/** One file of a backing track (a stem). Written by the UI, read by the audio thread. */
struct Track
{
    juce::String name; // message thread
    std::atomic<float> gainDb { 0 };
    std::atomic<bool> muted { false }, soloed { false };
};

/** Backing tracks: one to six files on one time line, slowed down or transposed with Signalsmith Stretch.
    Beside them lie two guitar lanes, each with the last take recorded to it. The takes are played as they were recorded,
    past the stretcher, and so only at the speed that the song had then. */
class Player : private juce::AsyncUpdater
{
public:
    static constexpr int maxTracks = 6;
    static constexpr int numGuitars = 2;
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
    void pause() { if (recordingLane < 0) playing = false; } // while recording, endTake() is what stops it
    void seek (double seconds) { if (recordingLane < 0) seekTo = juce::jmax (0.0, seconds); }
    double position() const { return positionSeconds; }
    double length() const; // of the song
    double totalLength() const; // with the takes
    bool isPlaying() const { return playing; }
    void setLoop (double a, double b);
    void clearLoop() { loopEnd = -1.0; }
    bool hasLoop() const { return loopEnd.load() > loopStart.load(); }
    double loopStartSeconds() const { return loopStart; }
    double loopEndSeconds() const { return loopEnd; }
    std::vector<float> overview (int points) const; // peaks of the mix, for drawing
    bool isAnalysing() const { return analysing; }
    /** Tempo and key at the original speed and pitch, once isAnalysing() is over. */
    const SongAnalysis& analysis() const { return found; }
    void countBeats (double factor) { found.bpm *= factor; } // 2 or 0.5, if it was found at half or double
    /** The whole song at its original speed and key, with the levels, mutes and solos as they are now. */
    void exportMix (const juce::File& wav, std::function<void (juce::String error)> done) const;

    // The guitar lanes
    struct TakeInfo
    {
        juce::File file;
        double start = 0, length = 0; // seconds of the song
        float speed = 1;
    };
    void loadTake (int lane, const juce::File& wav, double startSeconds, float speed, std::function<void (juce::String error)> done);
    void clearTake (int lane);
    std::optional<TakeInfo> take (int lane) const;
    std::vector<float> takeOverview (int lane, int points) const;
    /** Plays from here until endTake(), without the loop and at the speed of now; the lane's old take is silent meanwhile. */
    void beginTake (int lane);
    void endTake();
    int laneBeingRecorded() const { return recordingLane; }
    float pace() const; // the speed that is heard: 1 without a song
    /** What is heard from `from` to `to` (seconds of the song): the song at the speed and key of now, and the takes. */
    void exportTimeline (const juce::File& wav, double from, double to, std::function<void (juce::String error)> done) const;

    std::array<Track, numGuitars> guitars;
    std::atomic<bool> songMuted { false };
    std::array<Track, maxTracks> tracks;
    std::atomic<float> speed { 1 };     // 0.25 to 1.5, the pitch stays
    std::atomic<float> semitones { 0 }; // -12 to 12
    std::atomic<float> gainDb { 0 };

    // Audio thread (prepare: while the device is stopped)
    void prepare (double sampleRate, int maxBlock);
    /** Adds the backing track to l and r; returns whether anything sounded. */
    bool process (float* l, float* r, int n) noexcept;
    double blockStart() const noexcept { return startOfBlock; } // where the last block began, seconds of the song

private:
    struct Song
    {
        double sampleRate = 0;
        juce::int64 length = 0;                   // frames
        std::vector<std::vector<juce::int16>> data; // per track, interleaved stereo
    };
    struct Take
    {
        double sampleRate = 0, start = 0;
        juce::int64 length = 0;         // frames as recorded
        float speed = 1;
        std::vector<juce::int16> data;  // interleaved stereo
        juce::File file;
    };
    using Stretch = signalsmith::stretch::SignalsmithStretch<float, void>;

    void handleAsyncUpdate() override; // the device's sample rate changed: read the files again
    void publish (std::shared_ptr<Song>);
    void analyse();
    void publishTake (int lane, std::shared_ptr<Take>);
    juce::int64 endOfTakes (double sr) const noexcept;
    void addTakes (double at, float speedNow, float* l, float* r, int n) noexcept;
    void mix (juce::int64 frame, float& l, float& r) const noexcept;
    void read (juce::int64& frame, int n, float* l, float* r) noexcept; // follows the loop
    void updateGains() noexcept;

    std::shared_ptr<Song> song; // message thread
    std::array<std::shared_ptr<Take>, numGuitars> takes; // message thread
    std::array<int, numGuitars> takeTickets {};
    SongAnalysis found;
    bool analysing = false;
    int analysisTicket = 0;
    juce::Array<juce::File> loadedFiles;
    std::function<void (juce::String)> lastDone;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
    std::atomic<int> loading { 0 }, generation { 0 };

    std::atomic<Song*> live { nullptr };
    std::array<std::atomic<Take*>, numGuitars> liveTakes {};
    std::atomic<int> recordingLane { -1 };
    std::atomic<float> recordingSpeed { 1 };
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
    std::array<const Take*, numGuitars> playingTakes {};
    std::array<float, numGuitars> takeGains {}, takeTargets {};
    std::array<juce::int64, numGuitars> takeNext {}; // past the stretcher: the frame that follows the last block
    bool takesInMix = false;
    double startOfBlock = 0;

    JUCE_DECLARE_NON_COPYABLE (Player)
};
