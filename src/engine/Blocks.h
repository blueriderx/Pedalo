#pragma once
#include <juce_dsp/juce_dsp.h>
#include "Block.h"
#include "DspUtils.h"
#include "NamModel.h"

class GateBlock : public Block
{
public:
    GateBlock();
    juce::String displayName() const override { return "Noise Gate"; }
    std::atomic<bool> open { false }; // for the UI's indicator

protected:
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;

private:
    BlockParam &threshold, &release;
    float envelope = 0, gain = 0;
    int hold = 0;
    bool isOpen = false;
};

class NamBlock : public Block
{
public:
    NamBlock();
    juce::String displayName() const override { return "NAM"; }
    int latencySamples() const override { return model != nullptr ? model->latencySamples() : 0; }
    bool loadFile (const juce::File&, juce::String& error) override;
    const NamModel* getModel() const { return model.get(); }

protected:
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;

private:
    BlockParam &input, &output, &normalise;
    std::unique_ptr<NamModel> model;
    juce::SmoothedValue<float> inGain, outGain;
    std::vector<float> monoIn, monoOut;
    float outputTarget() const noexcept;
};

class EqBlock : public Block
{
public:
    EqBlock();
    juce::String displayName() const override { return "EQ"; }
    float magnitudeAt (double freq) const; // message thread; computed from the parameters

protected:
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;

private:
    BlockParam &bass, &mid, &midFreq, &treble, &presence, &level;
    using Bands = std::array<dsputil::Biquad, 4>;
    std::array<float, 5> settings() const noexcept;
    static void design (Bands&, const std::array<float, 5>&, double sampleRate) noexcept;
    Bands bands;
    std::array<float, 5> smoothed {}, designed {};
    juce::SmoothedValue<float> outGain;
};

class IrBlock : public Block
{
public:
    static constexpr double maxSeconds = 2.0;

    IrBlock();
    juce::String displayName() const override { return "Cab IR"; }
    bool loadFile (const juce::File&, juce::String& error) override;

    // Facts about the loaded IR, for the UI
    bool hasImpulse() const { return impulse.getNumSamples() > 0; }
    bool isStereo() const { return impulse.getNumChannels() > 1; }
    bool wasTruncated() const { return truncated; }
    double fileSampleRate() const { return impulseRate; }
    double lengthMs() const { return impulseRate > 0 ? 1000.0 * impulse.getNumSamples() / impulseRate : 0; }
    float magnitudeAt (double freq) const;

protected:
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;

private:
    BlockParam &lowCut, &highCut, &level, &normalise;
    juce::AudioBuffer<float> impulse;
    double impulseRate = 0;
    float normaliseGain = 1;
    bool truncated = false;
    std::vector<float> response; // dB-free magnitude on a log axis, 20 Hz - 20 kHz
    std::unique_ptr<juce::dsp::Convolution> convolution;
    dsputil::Biquad hp, lp;
    float hpFreq = 0, lpFreq = 0;
    juce::SmoothedValue<float> outGain;
    float outputTarget() const noexcept;
    void computeResponse();
};
