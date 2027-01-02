#pragma once
#include <juce_dsp/juce_dsp.h>
#include "Block.h"
#include "DspUtils.h"

// Pedals that go in front of an amp, modelled on well-known circuits whose schematics are public.
// 1.0 in the signal is taken as 1 V at the pedal's input. The part values are in Pedals.cpp.

/** Feedback compressor around a transconductance amplifier, as in the MXR Dyna Comp. */
class CompressorBlock : public Block
{
public:
    CompressorBlock();
    juce::String displayName() const override { return "OTA Compressor"; }
    std::atomic<float> gainDb { 0 }; // what it does right now, for the UI

protected:
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;

private:
    BlockParam &sustain, &level;
    float control = 1; // charge of the timing capacitor: 1 = full gain
    juce::SmoothedValue<float> fullGain, outGain;
};

/** Feed-forward compressor with every control, as in a studio. No particular product. */
class StudioCompressorBlock : public Block
{
public:
    StudioCompressorBlock();
    juce::String displayName() const override { return "Studio Compressor"; }
    std::atomic<float> gainDb { 0 }; // what it does right now, for the UI

protected:
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;

private:
    BlockParam &threshold, &ratio, &attack, &release, &blend, &level;
    float held = 0, reduction = 0; // dB
    juce::SmoothedValue<float> wetness, outGain;
};

/** The resonant band-pass of a Cry Baby, moved by hand or by how hard the strings are hit. */
class WahBlock : public Block
{
public:
    WahBlock();
    juce::String displayName() const override { return "Inductor Wah"; }

protected:
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;

private:
    BlockParam &position, &automatic, &level;
    float envelope = 0, pedal = 0;
    std::array<float, 2> s1 {}, s2 {};
    juce::SmoothedValue<float> outGain;
};

/** What the drives share: mono, oversampled so that new harmonics don't fold back, two smoothed knobs and a level. */
class DriveBlock : public Block
{
public:
    int latencySamples() const override { return latency; }

protected:
    using Block::Block;
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;

    // Everything below runs at the oversampled rate. Knobs go from 0 to 1.
    virtual void reset (double rate) = 0;
    virtual void turn (float first, float second) noexcept = 0; // and `c`, for those with a third knob
    virtual void drive (float* x, int n) noexcept = 0;

    BlockParam *first = nullptr, *second = nullptr, *third = nullptr, *level = nullptr;
    float makeup = 1; // brings level 0 dB close to the loudness of the input
    float c = 0;

private:
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    int latency = 0;
    float a = 0, b = 0;
    juce::SmoothedValue<float> outGain;
};

/** Ibanez Tube Screamer TS808: diodes in the feedback of an op-amp, then its tone stage. */
class OverdriveBlock : public DriveBlock
{
public:
    OverdriveBlock();
    juce::String displayName() const override { return "808 Overdrive"; }

private:
    void reset (double) override;
    void turn (float, float) noexcept override;
    void drive (float*, int) noexcept override;
    double step = 0, feedback = 0, legCap = 0, clipped = 0;
    dsputil::AnalogFilter toneStage;
};

/** ProCo RAT: a slow op-amp with a lot of gain into diodes to ground, then a one-knob low-pass. */
class DistortionBlock : public DriveBlock
{
public:
    DistortionBlock();
    juce::String displayName() const override { return "Op-Amp Distortion"; }

private:
    void reset (double) override;
    void turn (float, float) noexcept override;
    void drive (float*, int) noexcept override;
    double step = 0, feedback = 0, follow = 0, darkness = 0;
    double cap47 = 0, cap560 = 0, amplified = 0, target = 0, opamp = 0, coupling = 0, beforeDiodes = 0, filtered = 0, gateCap = 0, outputCap = 0;
};

/** Electro-Harmonix Big Muff Pi: a booster, two clipping stages and a tone control that scoops the middle. */
class SustainerBlock : public DriveBlock
{
public:
    SustainerBlock();
    juce::String displayName() const override { return "Sustain Fuzz"; }

private:
    struct Stage { double coupling = 0, across = 0; };
    void reset (double) override;
    void turn (float, float) noexcept override;
    void drive (float*, int) noexcept override;
    double run (Stage&, double in, double sourceR, double loadR, bool diodes) const noexcept;
    double step = 0, sustain = 0;
    std::array<Stage, 3> stages;
    dsputil::AnalogFilter toneStage;
};

/** Dallas Arbiter Fuzz Face with silicon transistors: both of them solved together, bias included. */
class FuzzBlock : public DriveBlock
{
public:
    FuzzBlock();
    juce::String displayName() const override { return "Round Fuzz"; }

private:
    void reset (double) override;
    void turn (float, float) noexcept override;
    void drive (float*, int) noexcept override;
    double mean (double from, double outFrom, double to, double outTo, int depth) noexcept;
    double solve (double in, bool charge) noexcept; // charge: also move the capacitors on by a step
    double step = 0, fuzz = 0;
    std::array<double, 4> nodes {}; // base 1, collector 1 = base 2, emitter 2, collector 2
    double inputCap = 0, emitterCap = 0, outputCap = 0, lastIn = 0, lastOut = 0;
};

/** Three clipping stages in a row and an equaliser with three bands behind them. Our own design, not a particular product. */
class HighGainBlock : public DriveBlock
{
public:
    HighGainBlock();
    juce::String displayName() const override { return "High-Gain Drive"; }

private:
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;
    void reset (double) override;
    void turn (float, float) noexcept override;
    void drive (float*, int) noexcept override;
    void designTone() noexcept;
    BlockParam *bass = nullptr, *mid = nullptr, *treble = nullptr;
    std::array<float, 3> tone {};           // the knobs as they are heard, in dB
    std::array<dsputil::Biquad, 3> bands;
    double step = 0, tight = 0, gain1 = 0, gain2 = 0;
    std::array<double, 3> last {}, low {}, blocked {}; // per stage: its input before, the low-pass and the capacitor behind it
    double inputCap = 0;
    dsputil::AnalogFilter fizz;
};
