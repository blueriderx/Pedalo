#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <array>
#include <functional>

/** Splits a song into six stems with Demucs (htdemucs_6s). Desktop only: PEDALO_SEPARATION.

    The model isn't part of the app; downloadModel() fetches it when the user asks. Stems go to
    `<data>/Stems/<song>-<hash>/` and are reused for the same content. The work runs on background threads
    at low priority; callbacks arrive on the message thread. Destroying the object cancels and waits. */
class Separator
{
public:
    static constexpr std::array<const char*, 6> stemNames { "Drums", "Bass", "Other", "Vocals", "Guitar", "Piano" };
    static constexpr const char* modelUrl = "https://huggingface.co/datasets/Retrobear/demucs.cpp/resolve/8f58ac0491bbea657275bcd3e38af1ab3a27bfc9/ggml-model-htdemucs-6s-f16.bin";
    static constexpr const char* modelSha256 = "09704f4ceae204e56e77d5eefd6ac71d7275be81fd507e6913371d59abcee856";
    static constexpr juce::int64 modelSize = 54855129;

    /** `dataFolder` holds Models/ and Stems/. */
    explicit Separator (juce::File dataFolder);
    ~Separator();

    juce::File modelFile() const;
    /** The file is there with the right size (its hash is checked before each use). */
    bool hasModel() const;

    enum class State { idle, downloading, separating };
    State state() const { return current; }
    /** 0..1 of the current job. */
    float progress() const { return done; }

    /** Each does nothing unless idle. */
    void downloadModel();
    void separate (const juce::File& song);
    /** The callback still comes, with no stems and no error. */
    void cancel() { cancelled = true; }

    /** Stems in the order of stemNames, or an error. Both empty: cancelled. */
    std::function<void (juce::Array<juce::File> stems, juce::String error)> onFinished;
    /** Empty when the model is in place (or the download was cancelled: see hasModel()). */
    std::function<void (juce::String error)> onDownloaded;

    /** Tests only: replaces the model. Gets 2 channels, fills 12 (stemNames order, left and right), may throw to cancel. */
    using Network = std::function<void (const juce::AudioBuffer<float>& in, juce::AudioBuffer<float>& out, const std::function<void (float)>& progress)>;
    Network network;
    /** Songs are split into pieces for the workers, overlapping by overlapSeconds. 10 + 1 s plus the library's
        shift of up to 0.5 s just fits two of its 5.85 s steps: short songs get every worker, without extra work. */
    double pieceSeconds = 10, overlapSeconds = 1;

    static int numWorkers();

private:
    struct Job;
    void start (State, std::function<void()>);
    juce::String download();
    juce::String run (const juce::File& song, juce::Array<juce::File>& stems);

    const juce::File data;
    std::unique_ptr<Job> job;
    std::atomic<State> current { State::idle };
    std::atomic<float> done { 0 };
    std::atomic<bool> cancelled { false };
    JUCE_DECLARE_WEAK_REFERENCEABLE (Separator)
};
