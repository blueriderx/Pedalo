#pragma once
#include <array>
#include <juce_dsp/juce_dsp.h>
#include "Block.h"
#include "CabinetData.h"
#include "DspUtils.h"

// The amps and cabinets that come with the app. Sources and values are in Amps.cpp.

/** Valve amps after well-known circuits, from the input jack to the output transformer. Needs a cabinet behind it. */
class AmpBlock : public Block
{
public:
    static constexpr int numModels = 7;

    AmpBlock();
    juce::String displayName() const override { return "Amp"; }
    int latencySamples() const override { return latency; }

    struct Model;

protected:
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;
    void wake() noexcept override;

private:
    enum { gain, bass, mid, treble, presence, master, numKnobs };
    using Knobs = std::array<float, numKnobs>;

    /** A resistor with a capacitor across it, into a resistor to ground: a volume control, or two resistors between valves. */
    struct Divider
    {
        void design (double top, double bottom, double cap, double step) noexcept;
        double process (double x) noexcept;
        double b0 = 1, b1 = 0, a1 = 0, z = 0;
    };
    struct Triode
    {
        double coupling = 0, miller = 0, cathode = 0, last = 0, plate = 0; // capacitor voltages, and the grid one step ago
    };

    BlockParam &model, &level;
    std::array<BlockParam*, numKnobs> knobs {};
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    int latency = 0, current = 0;
    float fade = 1; // down to 0 and up again around a change of model
    double step = 0;
    Knobs now {}, designed {};
    std::array<Triode, 4> triodes;
    Divider volume;
    std::array<Divider, 2> dividers;
    dsputil::AnalogFilter toneStack;
    double masterGain = 0, inverterCap = 0, lastPower = 0, sag = 0;
    dsputil::Biquad speakerLow, speakerHigh, presenceShelf;
    juce::SmoothedValue<float> outGain;

    Knobs wanted() const noexcept;
    void reset() noexcept;
    void turn() noexcept;
    double amplify (const Model&, int stage, double in) noexcept;
    void drive (const Model&, float* x, int n) noexcept;
};

/** Guitar cabinets with a close microphone: four as filters, then the impulse responses of CabinetData. No file, no latency. */
class CabinetBlock : public Block
{
public:
    static constexpr int numDrawn = 4, numModels = numDrawn + numCabinetIrs;

    CabinetBlock();
    juce::String displayName() const override { return "Cabinet"; }
    float magnitudeAt (double freq) const; // message thread; computed from the parameters
    bool isDrawn() const noexcept { return juce::roundToInt (model.get()) < numDrawn; }

protected:
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;

private:
    static constexpr size_t numSections = 13;
    using Sections = std::array<dsputil::Biquad, numSections>;
    using Settings = std::array<float, 3>; // mic, low cut, high cut
    static void design (Sections&, int model, const Settings&, double sampleRate) noexcept;
    static float normaliseGain (int model);
    void choose (int index) noexcept;
    Settings settings() const noexcept { return { mic.get(), lowCut.get(), highCut.get() }; }

    // All are kept ready, so that changing the model needs no loading. Declared first: the queue has to outlive them.
    std::unique_ptr<juce::dsp::ConvolutionMessageQueue> queue;
    std::array<std::unique_ptr<juce::dsp::Convolution>, numCabinetIrs> convolutions;

    BlockParam &model, &mic, &lowCut, &highCut, &level;
    Sections sections;
    Settings smoothed {}, designed {};
    int current = 0;
    float fade = 1;
    juce::SmoothedValue<float> outGain;
};
