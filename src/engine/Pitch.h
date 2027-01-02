#pragma once
#include <array>
#include <vector>
#include "Block.h"
#include "DspUtils.h"

// Pedals that change the pitch. Our own designs; the methods are described in Pitch.cpp.

/** Pitch going up and down: a short delay swept by a sine, with nothing of the dry sound. */
class VibratoBlock : public Block
{
public:
    VibratoBlock();
    juce::String displayName() const override { return "Vibrato"; }

protected:
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;
    void wake() noexcept override;

private:
    BlockParam &rate, &depth;
    double phase = 0;
    std::array<std::vector<float>, 2> lines;
    int mask = 0, position = 0;
    juce::SmoothedValue<float> swing; // samples to either side
    float wantedSwing() const noexcept;
};

/** An octave below and above, of chords too: the sound is taken apart into narrow bands, and each is put back at half and twice its phase. */
class OctaverBlock : public Block
{
public:
    OctaverBlock();
    juce::String displayName() const override { return "Poly Octaver"; }

protected:
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;
    void wake() noexcept override;

private:
    static constexpr size_t most = 64;
    using Row = std::array<float, most>;
    BlockParam &dry, &sub, &up;
    size_t bands = 0;
    alignas (32) Row poleRe {}, poleIm {}, feed {}, re1 {}, im1 {}, re2 {}, im2 {}, halfRe {}, halfIm {};
    alignas (32) std::array<float, most + 2> size {}, weight {}; // with a silent neighbour at either end
    juce::SmoothedValue<float> dryGain, subGain, upGain;
};

/** A pedal that bends the pitch as far as two octaves. Chords too: it repeats or leaves out pieces of the sound where they fit. */
class PitchBlock : public Block
{
public:
    PitchBlock();
    juce::String displayName() const override { return "Pitch Pedal"; }
    static constexpr std::array<int, 8> semitones { -24, -12, -7, -5, 5, 7, 12, 24 };
    const std::atomic<float>* shiftBy = nullptr; // semitones, instead of the knobs; set before it plays

protected:
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;
    void wake() noexcept override;

private:
    BlockParam &position, &interval, &mix;
    std::array<std::vector<float>, 2> lines;
    std::vector<float> coarse;          // the sum of both sides at about 6 kHz, to search in
    int mask = 0, now = 0, coarseMask = 0, coarseNow = 0, step = 1, filled = 0;
    float gathered = 0;
    double delay = 0, oldDelay = 0;     // the reading position, and the one it is fading away from
    float fade = 1, fadeStep = 1;
    float shift = 0;                    // semitones, gliding
    std::array<dsputil::Biquad, 2> guard; // nothing may end up above half the sample rate
    float guarded = -1;
    juce::SmoothedValue<float> wetness, blend;
    float wantedShift() const noexcept;
    void designGuard (float ratio) noexcept;
    int bestJump (int from, int shortest, int longest) const noexcept;
    float read (size_t ch, double at) const noexcept;
};
