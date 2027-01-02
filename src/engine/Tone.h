#pragma once
#include <array>
#include <vector>
#include "Block.h"
#include "DspUtils.h"

// Pedals that change level and tone without bending the wave. All are our own designs, none is a particular product.

/** What they share: a few filters in a row, whose knobs glide in small steps, and a level. Stereo, no latency. */
class ToneBlock : public Block
{
protected:
    using Block::Block;
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;

    static constexpr size_t most = 8;
    virtual void design (const std::array<float, most>& values) noexcept = 0; // sets `filters` from the knobs, in the order of `knobs`

    std::vector<BlockParam*> knobs;
    BlockParam* level = nullptr;
    std::array<dsputil::Biquad, most> filters;
    size_t used = 0;

private:
    std::array<float, most> now {};
    juce::SmoothedValue<float> outGain;
};

/** More level with its tone untouched, and a shelf at either end. */
class CleanBoostBlock : public ToneBlock
{
public:
    CleanBoostBlock();
    juce::String displayName() const override { return "Clean Boost"; }

private:
    void design (const std::array<float, most>&) noexcept override;
};

/** Seven bands an octave apart. */
class GraphicEqBlock : public ToneBlock
{
public:
    GraphicEqBlock();
    juce::String displayName() const override { return "Graphic EQ"; }
    static constexpr std::array<double, 7> centres { 100, 200, 400, 800, 1600, 3200, 6400 };

private:
    void design (const std::array<float, most>&) noexcept override;
};

/** Takes out what a magnetic pickup adds in the middle, and puts in the resonances of a wooden body and the sparkle of its top. */
class AcousticBlock : public ToneBlock
{
public:
    AcousticBlock();
    juce::String displayName() const override { return "Acoustic Simulator"; }

private:
    void design (const std::array<float, most>&) noexcept override;
};

/** A volume pedal, for an expression pedal above all. */
class VolumeBlock : public Block
{
public:
    VolumeBlock();
    juce::String displayName() const override { return "Volume Pedal"; }

protected:
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;

private:
    BlockParam &position, &minimum;
    juce::SmoothedValue<float> gain;
    float wanted() const noexcept;
};
