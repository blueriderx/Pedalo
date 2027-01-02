#pragma once
#include <juce_dsp/juce_dsp.h>
#include "Block.h"
#include "DspUtils.h"
#include "NamModel.h"

/** Tells noise from playing. Between notes hum and hiss stay level for as long as they are heard, and a string dies away, so
    two seconds without a slope are noise. Whatever is quieter than that noise for half a second shows that it has become less.
    Takes the levels of each tenth of a second: first that of the whole signal, which decides, then any parts of it. */
template <int numLevels>
struct NoiseWatch
{
    static constexpr int perSecond = 10, all = 2 * perSecond, half = perSecond;
    using Levels = std::array<float, numLevels>; // dB

    Levels noise {}; // the loudest of it, once it is known
    bool known = false;

    void reset() noexcept { known = false; numHeard = 0; }
    void add (const Levels& now) noexcept
    {
        if (now[0] < -110.0f) // nothing is connected
        {
            numHeard = 0;
            return;
        }
        heard[(size_t) (numHeard % all)] = now;
        if (++numHeard >= 1000 * all)
            numHeard -= 999 * all;
        if (known && numHeard >= 5)
            for (size_t i = 0; i < (size_t) numLevels; ++i)
                if (const auto loudest = loudestOf (i, 5); loudest < noise[i] - 1)
                    noise[i] = loudest;
        if (numHeard < all)
            return;
        auto quietest = back (0)[0], slope = 0.0f;
        for (int i = 0; i < all; ++i)
        {
            quietest = juce::jmin (quietest, back (i)[0]);
            slope += (i < half ? back (i)[0] : -back (i)[0]) / (float) half; // dB in a second
        }
        const auto loudest = loudestOf (0, all);
        if (loudest - quietest < 4.5f && std::abs (slope) < 0.8f && loudest < -38.0f) // louder than that is playing, or a case for the knob
        {
            for (size_t i = 0; i < (size_t) numLevels; ++i)
                noise[i] = loudestOf (i, all);
            known = true;
        }
    }

private:
    const Levels& back (int i) const noexcept { return heard[(size_t) ((numHeard - 1 - i) % all)]; }
    float loudestOf (size_t level, int count) const noexcept
    {
        auto m = back (0)[level];
        for (int i = 1; i < count; ++i)
            m = juce::jmax (m, back (i)[level]);
        return m;
    }
    std::array<Levels, (size_t) all> heard {}; // of the last two seconds, going round
    int numHeard = 0;
};

class GateBlock : public Block
{
public:
    GateBlock();
    juce::String displayName() const override { return "Noise Gate"; }
    std::atomic<bool> open { false }; // for the UI's indicator

    /** With Auto on, the threshold follows the noise while one plays: see follow(). */
    bool isAutomatic() const noexcept { return automatic.get() > 0.5f; }
    bool knowsNoise() const noexcept { return noiseKnown; }

protected:
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;

private:
    void follow (float windowPeak) noexcept;

    BlockParam &threshold, &release, &automatic;
    float envelope = 0, gain = 0;
    int hold = 0;
    bool isOpen = false;

    NoiseWatch<1> watch;
    float followPeak = 0;
    int followFill = 0;
    std::atomic<bool> noiseKnown { false };
};

/** Takes hum and hiss down while one plays as well: in each of four bands, as long as nothing there is louder than the noise.
    It needs no look-ahead, so it adds no latency. Splitting the signal with one-pole filters whose differences add up to the
    input again, and opening every band for the attack of a note, are from HUSH Live in RigX (source/dsp/Hush.h,
    https://github.com/tporret/RigX, GNU AGPL version 3). Through filters that gentle a loud string is heard in every band and
    would open them all, so here steeper ones, which the sound doesn't pass, decide. What counts as noise is found as in the gate. */
class NoiseReducerBlock : public Block
{
public:
    NoiseReducerBlock();
    juce::String displayName() const override { return "Noise Reducer"; }
    std::atomic<bool> knowsNoise { false };                 // for the UI, as the next ones
    std::atomic<float> noiseDb { -120 }, gainDb { 0 };      // what there is, and how much all of it is turned down right now

protected:
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;
    void wake() noexcept override { prepare(); }

private:
    static constexpr int numBands = 4;
    BlockParam &reduction, &sensitivity, &release;
    struct Band { float envelope = 0, gain = 1, loudest = 0; };
    std::array<Band, numBands> bands;
    std::array<std::array<float, numBands - 1>, 2> low {}; // the filters, by channel
    std::array<std::array<std::array<float, 4>, numBands>, 2> steep {}; // and those that decide: by channel, band and stage
    NoiseWatch<1 + numBands> watch;
    float peak = 0, slow = 0, loudest = 0, shownGain = 1;
    int attack = 0, filled = 0; // attack: samples for which all bands stay open
};

class NamBlock : public Block
{
public:
    NamBlock();
    juce::String displayName() const override { return "NAM"; }
    int latencySamples() const override { return model != nullptr ? model->latencySamples() : 0; }
    bool loadFile (const juce::File&, juce::String& error) override;
    const NamModel* getModel() const { return model.get(); }
    bool light = false; // before loadFile()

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

/** Joins lanes A and B. The faster lane is delayed so that both arrive together; without that,
    mixing them would sound hollow. Switched off, only lane A is heard. */
class MixBlock : public Block
{
public:
    MixBlock();
    juce::String displayName() const override { return "A/B Mix"; }

    /** Any thread. How much to hold each lane back, in samples. */
    void setDelays (int a, int b) noexcept { delays[0] = a; delays[1] = b; }
    int delayOf (int lane) const noexcept { return delays[(size_t) lane]; }

    /** Audio thread: hands over what came out of both lanes. Then call processBlock() on lane A's buffer. */
    void feed (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b) noexcept;

protected:
    void prepare() override;
    void process (juce::AudioBuffer<float>&) noexcept override;

private:
    static constexpr int ringSize = 1 << 16;
    BlockParam &levelA, &levelB, &panA, &panB, &balance, &invertA, &invertB;
    std::array<std::atomic<int>, 2> delays {};
    juce::AudioBuffer<float> ring; // A left, A right, B left, B right
    int written = 0;
    std::array<int, 2> from {}, to {};
    float slide = 1; // from -> to
    std::array<juce::SmoothedValue<float>, 4> gains;
    std::array<float, 4> targets() const noexcept;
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
