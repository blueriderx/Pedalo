#pragma once
#include "Pedals.h"

// More drives modelled on well-known circuits. The part values and where they come from are in Drives.cpp.

namespace pedals
{
/** A circuit of resistors, capacitors, ideal op-amps and transconductances, with two inputs and, if wanted, a pair of
    diodes at one place. Nodes count from 1, 0 is ground. Describe it between begin() and finish(); nothing allocates.
    Backward Euler. What the diodes do is averaged over each step, against aliasing. */
class Network
{
public:
    void reset() noexcept;
    void begin (double step) noexcept;
    void resistor (int a, int b, double ohms) noexcept;
    void capacitor (int a, int b, double farads) noexcept;
    void source (int node) noexcept;                       // the next input
    void opamp (int plus, int minus, int out) noexcept;
    void transistor (int base, int collector, int emitter, double gm, double gain) noexcept; // around its bias point
    void diodes (int a, int b, double twoIs, double nVt) noexcept;
    void output (int node) noexcept;                       // the next output
    void finish() noexcept;

    void process (double in0, double in1 = 0) noexcept;
    double out (size_t i = 0) const noexcept { return outs[i]; }

private:
    static constexpr size_t maxSize = 20, maxCaps = 10, maxOuts = 3, columns = maxCaps + 3; // capacitors, two inputs, the diodes
    using Row = std::array<double, columns>;
    void stamp (int a, int b, double g) noexcept;
    Row difference (const std::array<Row, maxSize>& x, int a, int b) const noexcept;
    double diodeVoltage (double open) const noexcept;
    double integral (double v) const noexcept;

    struct Capacitor { int a, b; double g; };
    std::array<std::array<double, maxSize + 1>, maxSize + 1> matrix {};
    struct Opamp { int plus, minus, out; };
    std::array<Opamp, 3> opamps {};
    size_t numOpamps = 0;
    std::array<Capacitor, maxCaps> caps {};
    std::array<int, 2> inputs {};
    std::array<int, maxOuts> outNodes {};
    size_t size = 0, numCaps = 0, numInputs = 0, numOuts = 0;
    int diodeA = 0, diodeB = 0;
    bool clips = false;
    double is2 = 0, slope = 1, seen = 1, step = 1;         // `seen`: the resistance the diodes look into

    std::array<Row, maxCaps> capRows {};
    std::array<Row, maxOuts> outRows {};
    Row diodeRow {};
    std::array<double, maxCaps> charge {};                 // volts
    std::array<double, maxOuts> outs {}, lastLinear {};
    double lastOpen = 0, lastIntegral = 0, lastVoltage = 0;
};

/** What a supply leaves of a signal, averaged over each step against aliasing. */
class Rails
{
public:
    void reset() noexcept { last = 0; }
    double hard (double x, double low, double high) noexcept;
    double soft (double x, double limit) noexcept;

private:
    double last = 0;
};
}

/** Dallas Rangemaster: one germanium transistor, which a small capacitor feeds little but treble. */
class TrebleBoostBlock : public DriveBlock
{
public:
    TrebleBoostBlock();
    juce::String displayName() const override { return "Treble Booster"; }

private:
    void reset (double) override;
    void turn (float, float) noexcept override;
    void drive (float*, int) noexcept override;
    double solve (double in, bool charge) noexcept;
    double mean (double from, double outFrom, double to, double outTo, int depth) noexcept;
    double step = 0, pot = 1, base = 1, collector = 7, emitter = 0.8, inputCap = 1, outputCap = 0, lastIn = 0, lastOut = 0;
};

/** Paul Cochrane's Timmy: bass is taken out before the clipping, treble after it. */
class TransparentDriveBlock : public DriveBlock
{
public:
    TransparentDriveBlock();
    juce::String displayName() const override { return "Transparent Drive"; }

private:
    void reset (double) override;
    void turn (float, float) noexcept override;
    void drive (float*, int) noexcept override;
    double step = 0;
    pedals::Network clipping, after;
};

/** Klon Centaur: two clean paths around a stage that clips into germanium diodes, all three mixed by the gain knob. */
class GoldDriveBlock : public DriveBlock
{
public:
    GoldDriveBlock();
    juce::String displayName() const override { return "Clean Blend Drive"; }

private:
    void reset (double) override;
    void turn (float, float) noexcept override;
    void drive (float*, int) noexcept override;
    double step = 0;
    pedals::Network amplifier, clipping, toneStage;
    pedals::Rails supply;
};

/** Boss BD-2: two gain stages with an amp's tone stack between them. */
class BluesDriveBlock : public DriveBlock
{
public:
    BluesDriveBlock();
    juce::String displayName() const override { return "Blues Drive"; }

private:
    void reset (double) override;
    void turn (float, float) noexcept override;
    void drive (float*, int) noexcept override;
    double step = 0;
    pedals::Network stage1, stack, stage2, toneStage, bump;
    pedals::Rails supply1, supply2;
};

/** Boss DS-1: a transistor into an op-amp into diodes to ground. */
class OrangeDistortionBlock : public DriveBlock
{
public:
    OrangeDistortionBlock();
    juce::String displayName() const override { return "Transistor Distortion"; }

private:
    void reset (double) override;
    void turn (float, float) noexcept override;
    void drive (float*, int) noexcept override;
    double step = 0;
    pedals::Network booster, amplifier, clipping;
    pedals::Rails collector, supply;
};

/** The Big Muff with op-amps instead of transistors. */
class OpAmpFuzzBlock : public DriveBlock
{
public:
    OpAmpFuzzBlock();
    juce::String displayName() const override { return "Op-Amp Fuzz"; }

private:
    void reset (double) override;
    void turn (float, float) noexcept override;
    void drive (float*, int) noexcept override;
    double step = 0;
    pedals::Network input, filter, clipping, toneStage;
    pedals::Rails supply1, supply2;
};
