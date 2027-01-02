#pragma once
#include <filesystem>
#include <memory>
#include <string>

/** Thin wrapper around a Neural Amp Modeler capture.

    Keeps Eigen and the NAM headers out of the rest of the app, and resamples when the
    audio device doesn't run at the rate the capture was trained at. */
class NamModel
{
public:
    struct Info
    {
        std::string name, gear, tone, architecture;
        double sampleRate = 48000.0;
        bool hasLoudness = false;
        double loudness = 0.0;
        bool hasLight = false; // the file holds smaller versions of the model as well
    };

    /** Returns nullptr and fills `error` if the file isn't a usable mono model. Never throws. */
    static std::unique_ptr<NamModel> load (const std::filesystem::path&, std::string& error);

    ~NamModel();

    /** The smallest version in the file, for less work; the whole model where there is none. Before prepare(). */
    void setLight (bool shouldBeLight) { light = shouldBeLight; }
    bool isLight() const noexcept { return light && information.hasLight; }

    /** Allocates and prewarms: not for the audio thread. */
    void prepare (double sampleRate, int maxBlockSize);

    /** Real-time safe. `in` and `out` must not alias. */
    void process (const float* in, float* out, int numSamples) noexcept;

    int latencySamples() const noexcept;
    const Info& info() const noexcept { return information; }

private:
    NamModel();
    struct Impl;
    std::unique_ptr<Impl> impl;
    Info information;
    bool light = false;
};
