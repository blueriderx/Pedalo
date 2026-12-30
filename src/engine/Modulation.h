#pragma once
#include <array>
#include <vector>
#include "Block.h"
#include "DspUtils.h"

// Modulation, delay and reverb, modelled on well-known units. Sources and part values are in Modulation.cpp.

/** MXR Phase 90: four all-passes swept by one LFO, mixed half and half with the dry signal. */
class PhaserBlock : public Block
{
public:
    PhaserBlock();
    juce::String displayName() const override { return "Four-Stage Phaser"; }

protected:
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;
    void wake() noexcept override;

private:
    BlockParam &rate, &depth, &feedback;
    double phase = 0;
    std::array<std::array<float, 4>, 2> states {};
    juce::SmoothedValue<float> sweep, resonance;
};

/** Boss CE-2: a short bucket-brigade delay swept by a triangle, between two low-passes. */
class ChorusBlock : public Block
{
public:
    ChorusBlock();
    juce::String displayName() const override { return "BBD Chorus"; }

protected:
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;
    void wake() noexcept override;

private:
    BlockParam &rate, &depth, &mix;
    double phase = 0;
    std::array<std::vector<float>, 2> lines;
    int mask = 0, position = 0;
    std::array<dsputil::AnalogFilter, 2> before, after;
    juce::SmoothedValue<float> swing, blend;
};

/** The volume pulsing of an amp's tremolo, from a sine to a choppy near-square. */
class TremoloBlock : public Block
{
public:
    TremoloBlock();
    juce::String displayName() const override { return "Tremolo"; }

protected:
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;
    void wake() noexcept override;

private:
    BlockParam &rate, &depth, &shape, &stereo;
    double phase = 0;
    juce::SmoothedValue<float> speed, amount, squareness, width;
    void snap() noexcept;
};

/** A delay time that moves by fading from one read position to another, so that there is no click or pitch bend. */
struct CrossfadedTap
{
    int from = 0, to = 0;
    float fade = 1; // from -> to

    void snap (int delay) noexcept
    {
        from = to = delay;
        fade = 1;
    }
    /** Once per sample. A change during a fade waits for its end. */
    void advance (int wanted, float step) noexcept
    {
        if (fade >= 1.0f && wanted != to)
        {
            from = to;
            to = wanted;
            fade = 0;
        }
        if (fade < 1.0f)
            fade = juce::jmin (1.0f, fade + step);
    }
    template <typename Read>
    float read (Read&& at) const noexcept
    {
        const float now = at (to);
        if (fade >= 1.0f)
            return now;
        const float old = at (from);
        return old + fade * (now - old);
    }
};

/** Bucket-brigade delay in the manner of the Boss DM-2: every repeat is darker and a little squashed. */
class DelayBlock : public Block
{
public:
    DelayBlock();
    juce::String displayName() const override { return "Analog Delay"; }
    /** Any thread. The delay time in effect: the note at the current tempo, or the Time knob. */
    float currentMs() const noexcept;

protected:
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;
    void wake() noexcept override;

private:
    BlockParam &time, &note, &repeat, &mix;
    std::array<std::vector<float>, 2> lines;
    int mask = 0, position = 0;
    int valid = 0; // samples written since wake(); anything older is read as silence
    CrossfadedTap tap;
    std::array<dsputil::AnalogFilter, 2> lowPass;
    std::array<float, 2> rumble {};
    juce::SmoothedValue<float> regeneration, blend;
    int wantedSamples() const noexcept;
    void snap() noexcept;
};

/** Jon Dattorro's plate: input diffusion into a figure-eight tank. */
class ReverbBlock : public Block
{
public:
    ReverbBlock();
    juce::String displayName() const override { return "Plate Reverb"; }

protected:
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;
    void wake() noexcept override;

private:
    struct Line
    {
        std::vector<float> data;
        int mask = 0, position = 0, length = 1;

        float at (int delay) const noexcept { return data[(size_t) ((position - delay) & mask)]; } // 1 = the newest
        float end() const noexcept { return at (length); }
        void push (float x) noexcept
        {
            data[(size_t) position] = x;
            position = (position + 1) & mask;
        }
    };

    BlockParam &preDelay, &decay, &tone, &mix;
    std::array<Line, 12> tank;
    std::array<int, 14> taps {};
    std::vector<float> early; // pre-delay
    int earlyMask = 0, earlyPosition = 0, valid = 0;
    CrossfadedTap earlyTap;
    float bandwidth = 0;
    std::array<float, 2> damped {};
    double phase = 0;
    juce::SmoothedValue<float> feed, inputPole, dampingPole, blend;
    int earlySamples() const noexcept;
    float decayGain() const noexcept;
    float pole (double frequency) const noexcept;
    void snap() noexcept;
};

/** A bucket-brigade delay of a few milliseconds, swept by a triangle and fed back: a comb that moves. */
class FlangerBlock : public Block
{
public:
    FlangerBlock();
    juce::String displayName() const override { return "BBD Flanger"; }

protected:
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;
    void wake() noexcept override;

private:
    BlockParam &rate, &depth, &manual, &feedback;
    double phase = 0;
    std::array<std::vector<float>, 2> lines;
    int mask = 0, position = 0;
    std::array<dsputil::AnalogFilter, 2> lowPass;
    juce::SmoothedValue<float> swing, centre, resonance;
    void snap() noexcept;
};

/** A clean delay of up to two seconds, whose repeats can go from side to side. */
class DigitalDelayBlock : public Block
{
public:
    DigitalDelayBlock();
    juce::String displayName() const override { return "Digital Delay"; }
    /** Any thread. The delay time in effect: the note at the current tempo, or the Time knob. */
    float currentMs() const noexcept;

protected:
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;
    void wake() noexcept override;

private:
    BlockParam &time, &note, &repeat, &tone, &mix, &pingPong;
    std::array<std::vector<float>, 2> lines;
    int mask = 0, position = 0;
    int valid = 0; // samples written since wake(); anything older is read as silence
    CrossfadedTap tap;
    std::array<float, 2> darkened {};
    juce::SmoothedValue<float> regeneration, blend, pole, crossing;
    int wantedSamples() const noexcept;
    float wantedPole() const noexcept;
    void snap() noexcept;
};
