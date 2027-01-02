#include "Drives.h"
#include "PedalMath.h"

// Where the part values come from:
//   Rangemaster      aionfx.com, Radian documentation; the transistor is ours, set to the bias point given there
//   Timmy            aionfx.com, Termina documentation
//   Klon Centaur     aionfx.com, Refractor documentation; J. Chowdhury: "A Comparison of Virtual Analog Modelling Techniques", CCRMA
//   BD-2             madbeanpedals.com, Blue Steel; analogisnotdead.com. Its op-amps are made of transistors, here they are ideal
//                    ones that run into a soft limit, and the tone knob is taken to be a resistor in series with 18 nF to ground
//   DS-1             aionfx.com, Comet documentation (the version before 1994)
//   Op-amp Big Muff  generalguitargadgets.com, IC Big Muff
// The circuits are facts; code and drawings of these projects were not used.

using namespace pedals;

//==============================================================================
void Network::reset() noexcept
{
    charge = {};
    outs = lastLinear = {};
    lastOpen = lastIntegral = lastVoltage = 0;
}

void Network::begin (double s) noexcept
{
    step = s;
    for (auto& row : matrix)
        row.fill (0);
    size = numCaps = numInputs = numOuts = numOpamps = 0;
    clips = false;
}

void Network::stamp (int a, int b, double g) noexcept
{
    size = juce::jmax (size, (size_t) a, (size_t) b);
    matrix[(size_t) a][(size_t) a] += g;
    matrix[(size_t) b][(size_t) b] += g;
    matrix[(size_t) a][(size_t) b] -= g;
    matrix[(size_t) b][(size_t) a] -= g;
}

void Network::resistor (int a, int b, double ohms) noexcept { stamp (a, b, 1 / juce::jmax (1.0, ohms)); }

void Network::capacitor (int a, int b, double farads) noexcept
{
    jassert (numCaps < maxCaps);
    caps[numCaps++] = { a, b, farads / step };
    stamp (a, b, farads / step);
}

void Network::source (int node) noexcept { inputs[numInputs++] = node; size = juce::jmax (size, (size_t) node); }
void Network::output (int node) noexcept { outNodes[numOuts++] = node; }

void Network::transistor (int base, int collector, int emitter, double gm, double gain) noexcept
{
    resistor (base, emitter, gain / gm);
    const auto b = (size_t) base, c = (size_t) collector, e = (size_t) emitter;
    size = juce::jmax (size, c);
    matrix[c][b] += gm;
    matrix[c][e] -= gm;
    matrix[e][b] -= gm;
    matrix[e][e] += gm;
}

void Network::opamp (int plus, int minus, int out) noexcept
{
    opamps[numOpamps++] = { plus, minus, out };
    size = juce::jmax (size, (size_t) out);
}

void Network::diodes (int a, int b, double twoIs_, double nVt_) noexcept
{
    diodeA = a;
    diodeB = b;
    is2 = twoIs_;
    slope = nVt_;
    clips = true;
}

Network::Row Network::difference (const std::array<Row, maxSize>& x, int a, int b) const noexcept
{
    Row r {};
    if (a > 0) for (size_t i = 0; i < columns; ++i) r[i] += x[(size_t) a - 1][i];
    if (b > 0) for (size_t i = 0; i < columns; ++i) r[i] -= x[(size_t) b - 1][i];
    return r;
}

void Network::finish() noexcept
{
    // Every node's voltage as a sum over what the capacitors held before, the inputs, and the current of the diodes
    jassert (size <= maxSize);
    std::array<Row, maxSize> x {};
    std::array<std::array<double, maxSize>, maxSize> m {};
    std::array<bool, maxSize + 1> fixed {};
    for (size_t i = 0; i < numInputs; ++i)
    {
        matrix[(size_t) inputs[i]].fill (0);
        matrix[(size_t) inputs[i]][(size_t) inputs[i]] = 1;
        fixed[(size_t) inputs[i]] = true;
        x[(size_t) inputs[i] - 1][maxCaps + i] = 1;
    }
    for (size_t i = 0; i < numOpamps; ++i)
    {
        // Its output gives whatever current it takes, so nothing has to add up there. In that place: both inputs are equal.
        auto& row = matrix[(size_t) opamps[i].out];
        row.fill (0);
        row[(size_t) opamps[i].plus] += 1;
        row[(size_t) opamps[i].minus] -= 1;
        fixed[(size_t) opamps[i].out] = true;
    }
    const auto inject = [&] (int node, size_t column, double amount) { if (node > 0 && ! fixed[(size_t) node]) x[(size_t) node - 1][column] += amount; };
    for (size_t k = 0; k < numCaps; ++k)
    {
        inject (caps[k].a, k, caps[k].g);
        inject (caps[k].b, k, -caps[k].g);
    }
    if (clips)
    {
        inject (diodeA, maxCaps + 2, 1);
        inject (diodeB, maxCaps + 2, -1);
    }
    for (size_t r = 0; r < size; ++r)
        for (size_t c = 0; c < size; ++c)
            m[r][c] = matrix[r + 1][c + 1];

    for (size_t p = 0; p < size; ++p)
    {
        auto best = p;
        for (size_t r = p + 1; r < size; ++r)
            if (std::abs (m[r][p]) > std::abs (m[best][p]))
                best = r;
        std::swap (m[p], m[best]);
        std::swap (x[p], x[best]);
        for (size_t r = 0; r < size; ++r)
            if (r != p && m[r][p] != 0)
            {
                const auto f = m[r][p] / m[p][p];
                for (size_t c = p; c < size; ++c)
                    m[r][c] -= f * m[p][c];
                for (size_t c = 0; c < columns; ++c)
                    x[r][c] -= f * x[p][c];
            }
    }
    for (size_t p = 0; p < size; ++p)
        for (auto& v : x[p])
            v /= m[p][p];

    for (size_t k = 0; k < numCaps; ++k)
        capRows[k] = difference (x, caps[k].a, caps[k].b);
    for (size_t i = 0; i < numOuts; ++i)
        outRows[i] = difference (x, outNodes[i], 0);
    if (clips)
    {
        diodeRow = difference (x, diodeA, diodeB);
        seen = diodeRow[maxCaps + 2];
        lastVoltage = diodeVoltage (lastOpen);
        lastIntegral = integral (lastVoltage);
    }
}

double Network::diodeVoltage (double open) const noexcept { return diodePair (1 / seen, open / seen, is2, slope); }

/** With v across the diodes, they would have v + seen I (v) if they drew no current; this is the integral of v over that. */
double Network::integral (double v) const noexcept
{
    const auto e = std::exp (std::abs (v) / slope);
    return 0.5 * v * v + seen * is2 * (std::abs (v) * 0.5 * (e - 1 / e) - slope * (0.5 * (e + 1 / e) - 1));
}

void Network::process (double in0, double in1) noexcept
{
    const auto sum = [&] (const Row& r)
    {
        auto v = r[maxCaps] * in0 + r[maxCaps + 1] * in1;
        for (size_t k = 0; k < numCaps; ++k)
            v += r[k] * charge[k];
        return v;
    };
    std::array<double, maxOuts> linear {};
    for (size_t i = 0; i < numOuts; ++i)
        linear[i] = sum (outRows[i]);

    double current = 0;
    if (clips)
    {
        const auto open = sum (diodeRow), v = diodeVoltage (open), area = integral (v);
        const auto average = meanBetween (lastOpen, open, lastIntegral, area, 0.5 * (lastVoltage + v));
        const auto averageCurrent = (average - 0.5 * (lastOpen + open)) / seen;
        for (size_t i = 0; i < numOuts; ++i)
            outs[i] = 0.5 * (lastLinear[i] + linear[i]) + outRows[i][maxCaps + 2] * averageCurrent;
        lastLinear = linear;
        current = (v - open) / seen;
        lastOpen = open;
        lastVoltage = v;
        lastIntegral = area;
    }
    else
        outs = linear;

    std::array<double, maxCaps> next {};
    for (size_t k = 0; k < numCaps; ++k)
        next[k] = sum (capRows[k]) + capRows[k][maxCaps + 2] * current;
    charge = next;
}

double Rails::hard (double x, double low, double high) noexcept
{
    const auto area = [=] (double v) { return v > high ? high * (v - 0.5 * high) : v < low ? low * (v - 0.5 * low) : 0.5 * v * v; };
    const auto from = std::exchange (last, x);
    return meanBetween (from, x, area (from), area (x), juce::jlimit (low, high, 0.5 * (from + x)));
}

double Rails::soft (double x, double limit) noexcept
{
    const auto area = [=] (double v) { const auto m = std::abs (v) / limit; return limit * limit * (m + std::log1p (std::exp (-2 * m))); };
    const auto from = std::exchange (last, x);
    return meanBetween (from, x, area (from), area (x), limit * std::tanh (0.5 * (from + x) / limit));
}

//==============================================================================
TrebleBoostBlock::TrebleBoostBlock() : DriveBlock (BlockType::trebleBoost)
{
    first = &add ("boost", "Boost", 0, 10, 7, "");
    level = &add ("level", "Level", -24, 24, 0, "dB");
    makeup = 0.4f;
}

void TrebleBoostBlock::reset (double rate)
{
    base = 1;
    collector = 7;
    emitter = 0.8;
    inputCap = 1;
    step = 0.05; // huge steps first: the capacitors settle at the bias point
    for (int i = 0; i < 400; ++i)
        solve (0, true);
    step = 1 / rate;
    lastIn = 0;
    lastOut = outputCap = solve (0, false);
}

void TrebleBoostBlock::turn (float boost, float) noexcept { pot = juce::jmax (0.003, audioTaper (boost)); }

double TrebleBoostBlock::solve (double in, bool charge) noexcept
{
    // Turned over, as if it were NPN: 470 k and 68 k at the base, 3.9 k and 47 uF at the emitter, and the 10 k pot at the collector.
    // The input comes from a pickup (10 k) through 4.7 nF. The emitter's capacitor hardly moves in one step.
    constexpr double supply = 9, r1 = 470e3, r2 = 68e3, load = 10e3, re = 3.9e3, ce = 47e-6, inC = 4.7e-9, pickup = 10e3;
    constexpr double is = 4e-7, forward = 1.0 / 80, backward = 1.0 / 10;
    const auto gIn = 1 / (pickup + step / inC);
    const auto gE = charge && step > 1e-3 ? 1 / re : 0.0; // while settling, without the capacitor
    auto b = base, c = collector, e = emitter;
    double ib = 0, ic = 0;
    for (int k = 0; k < 40; ++k)
    {
        const auto ef = std::exp (juce::jmin ((b - e) / thermal, 30.0)), er = std::exp (juce::jmin ((b - c) / thermal, 30.0));
        const auto f = is * (ef - 1), r = is * (er - 1), df = is * ef / thermal, dr = is * er / thermal;
        ib = f * forward + r * backward;
        ic = f - r * (1 + backward);
        const auto fb = (b - in - inputCap) * gIn + b / r2 + (b - supply) / r1 + ib, fc = (c - supply) / load + ic;
        const auto bb = gIn + 1 / r2 + 1 / r1 + df * forward + dr * backward, bc = -dr * backward, cb = df - dr * (1 + backward), cc = 1 / load + dr * (1 + backward);
        const auto det = bb * cc - bc * cb;
        const auto db = (fb * cc - bc * fc) / det, dc = (bb * fc - cb * fb) / det;
        const auto largest = juce::jmax (std::abs (db), std::abs (dc) * 0.02), scale = largest > 0.06 ? 0.06 / largest : 1.0;
        b = juce::jmin (b - scale * db, e + 0.45); // beyond these no current would be left that could flow,
        c = juce::jmax (c - scale * dc, b - 0.35); // and the way back is long
        if (gE > 0)
            e += ((ib + ic) * re - e) / (1 + re * df * (1 + forward));
        if (largest < 1e-7 && (gE == 0 || std::abs ((ib + ic) * re - e) < 1e-7))
            break;
    }
    base = b;
    collector = c;
    if (charge)
    {
        inputCap += (b - in - inputCap) * gIn * step / inC;
        emitter = gE > 0 ? e : emitter + (ib + ic - emitter / re) * step / ce;
    }
    return supply - c;
}

// As in the fuzz: the mean over the way from the last sample, halved where the curve bends
double TrebleBoostBlock::mean (double from, double outFrom, double to, double outTo, int depth) noexcept
{
    if (depth == 0 || std::abs (outTo - outFrom) < 0.6)
        return 0.5 * (outFrom + outTo);
    const auto middle = 0.5 * (from + to), out = solve (middle, false);
    return 0.5 * (mean (from, outFrom, middle, out, depth - 1) + mean (middle, out, to, outTo, depth - 1));
}

void TrebleBoostBlock::drive (float* x, int n) noexcept
{
    const auto k = 1 - std::exp (-step / (10e-9 * 500e3)); // 10 nF into the next input
    for (int i = 0; i < n; ++i)
    {
        const auto in = (double) x[i];
        auto now = solve (in, false);
        const auto out = mean (lastIn, lastOut, in, now, 5);
        now = solve (in, true);
        lastIn = in;
        lastOut = now;
        outputCap += (out - outputCap) * k;
        x[i] = (float) (pot * (outputCap - out));
    }
}

//==============================================================================
TransparentDriveBlock::TransparentDriveBlock() : DriveBlock (BlockType::transparentDrive)
{
    first = &add ("gain", "Gain", 0, 10, 4, "");
    second = &add ("bass", "Bass", 0, 10, 7, "");
    third = &add ("treble", "Treble", 0, 10, 7, "");
    level = &add ("level", "Level", -24, 24, 0, "dB");
    makeup = 0.08f;
}

void TransparentDriveBlock::reset (double rate)
{
    step = 1 / rate;
    clipping.reset();
    after.reset();
}

void TransparentDriveBlock::turn (float gain, float bass) noexcept
{
    const auto lower = 1e6 * (1 - audioTaper (gain));
    auto& n = clipping; // 1 in, 2 and 3 the op-amp's inputs, 4 its output
    n.begin (step);
    n.capacitor (1, 2, 39e-9);
    n.resistor (2, 0, 510e3);
    n.resistor (4, 3, 1e6 - lower + lower * 3.3e3 / (lower + 3.3e3));
    n.capacitor (4, 3, 100e-12);
    n.resistor (3, 5, 3.3e3);
    n.capacitor (5, 0, 39e-9);
    n.resistor (5, 6, 50e3 * audioTaper (1 - bass));
    n.capacitor (6, 0, 1e-6);
    n.opamp (2, 3, 4);
    n.source (1);
    n.diodes (4, 3, twoIs, 2 * nVt); // two in a row, both ways
    n.output (4);
    n.finish();

    auto& a = after;
    a.begin (step);
    a.resistor (1, 2, 1e3 + 50e3 * (1 - c));
    a.capacitor (2, 0, 10e-9);
    a.resistor (3, 0, 10e3);
    a.resistor (4, 3, 10e3);
    a.capacitor (4, 3, 2.2e-9);
    a.opamp (2, 3, 4);
    a.source (1);
    a.output (4);
    a.finish();
}

void TransparentDriveBlock::drive (float* x, int n) noexcept
{
    for (int i = 0; i < n; ++i)
    {
        clipping.process (x[i]);
        after.process (clipping.out());
        x[i] = (float) after.out();
    }
}

//==============================================================================
GoldDriveBlock::GoldDriveBlock() : DriveBlock (BlockType::goldDrive)
{
    first = &add ("gain", "Gain", 0, 10, 4, "");
    second = &add ("treble", "Treble", 0, 10, 5, "");
    level = &add ("level", "Level", -24, 24, 0, "dB");
    makeup = 0.09f;
}

void GoldDriveBlock::reset (double rate)
{
    step = 1 / rate;
    amplifier.reset();
    clipping.reset();
    toneStage.reset();
    supply.reset();
}

void GoldDriveBlock::turn (float gain, float treble) noexcept
{
    const auto g = 100e3 * gain;
    auto& n = amplifier; // 1 in, 2 behind the input capacitor, 3 to 5 the op-amp, 8 to 10 the other clean path, 13 and 14 the mixer
    n.begin (step);
    n.capacitor (1, 2, 100e-9);
    n.resistor (2, 3, 10e3);
    n.capacitor (2, 3, 68e-9);
    n.resistor (3, 0, g);
    n.resistor (4, 6, 100e3 - g + 2e3);
    n.resistor (6, 0, 15e3);
    n.capacitor (6, 0, 82e-9);
    n.resistor (5, 4, 422e3);
    n.capacitor (5, 4, 390e-12);
    n.resistor (2, 7, 1.5e3);
    n.capacitor (7, 0, 1e-6);
    n.resistor (7, 13, 15e3);
    n.resistor (1, 8, 5.1e3);
    n.capacitor (1, 8, 68e-9);
    n.resistor (8, 0, 1.5e3);
    n.capacitor (8, 9, 390e-9);
    n.resistor (9, 0, 1e3);
    n.resistor (8, 10, g);
    n.resistor (10, 0, 100e3 - g);
    n.resistor (10, 13, 27e3);
    n.resistor (10, 11, 12e3);
    n.capacitor (11, 13, 27e-9);
    n.resistor (10, 12, 22e3); // goes on in the other half, and is only a load here
    n.capacitor (12, 0, 2.2e-9);
    n.resistor (14, 13, 392e3);
    n.opamp (3, 4, 5);
    n.opamp (0, 13, 14);
    n.source (1);
    n.output (5);
    n.output (10);
    n.output (14);
    n.finish();

    auto& c2 = clipping; // 1 the op-amp, 2 the clean path's treble, 4 the diodes, 7 and 8 the mixer
    c2.begin (step);
    c2.capacitor (1, 3, 1e-6);
    c2.resistor (3, 4, 1e3);
    c2.capacitor (4, 5, 1e-6);
    c2.resistor (2, 6, 22e3);
    c2.capacitor (6, 5, 2.2e-9);
    c2.resistor (5, 7, 47e3);
    c2.resistor (8, 7, 392e3);
    c2.opamp (0, 7, 8);
    c2.source (1);
    c2.source (2);
    c2.diodes (4, 0, 2 * 8e-7, 1.9 * thermal); // germanium: 0.35 V at 1 mA
    c2.output (8);
    c2.finish();

    auto& t = toneStage;
    t.begin (step);
    t.resistor (1, 2, 392e3); // the mixer's 820 pF, as a low-pass of its own
    t.capacitor (2, 0, 820e-12);
    t.resistor (3, 4, 100e3);
    t.resistor (3, 5, 1.8e3 + 10e3 * (1 - treble));
    t.resistor (5, 6, 10e3 * treble + 4.7e3);
    t.resistor (4, 6, 100e3);
    t.capacitor (5, 4, 3.9e-9);
    t.opamp (2, 3, 3);
    t.opamp (0, 4, 6);
    t.source (1);
    t.output (6);
    t.finish();
}

void GoldDriveBlock::drive (float* x, int n) noexcept
{
    for (int i = 0; i < n; ++i)
    {
        amplifier.process (x[i]);
        clipping.process (supply.hard (amplifier.out (0), -4.5, 4.5), amplifier.out (1));
        toneStage.process (amplifier.out (2) + clipping.out());
        x[i] = (float) toneStage.out();
    }
}

//==============================================================================
BluesDriveBlock::BluesDriveBlock() : DriveBlock (BlockType::bluesDrive)
{
    first = &add ("gain", "Gain", 0, 10, 4, "");
    second = &add ("tone", "Tone", 0, 10, 5, "");
    level = &add ("level", "Level", -24, 24, 0, "dB");
    makeup = 0.055f;
}

void BluesDriveBlock::reset (double rate)
{
    step = 1 / rate;
    for (auto* n : { &stage1, &stack, &stage2, &toneStage, &bump })
        n->reset();
    supply1.reset();
    supply2.reset();
}

static void gainStage (Network& n, double step, double feedback, double feedbackC, double leg, double legC) noexcept
{
    n.begin (step);
    n.resistor (3, 2, feedback);
    n.capacitor (3, 2, feedbackC);
    n.resistor (2, 4, leg);
    n.capacitor (4, 0, legC);
    n.opamp (1, 2, 3);
    n.source (1);
    n.output (3);
    n.finish();
}

void BluesDriveBlock::turn (float gain, float tone) noexcept
{
    const auto pot = 250e3 * audioTaper (gain); // both halves of it
    gainStage (stage1, step, 22e3 + pot, 47e-12, 1.5e3, 150e-9);
    gainStage (stage2, step, 33e3 + pot, 100e-12, 2.2e3, 1e-6);

    auto& s = stack;
    s.begin (step);
    s.capacitor (1, 2, 220e-12);
    s.resistor (2, 5, 330e3);
    s.resistor (1, 3, 100e3);
    s.capacitor (3, 5, 100e-9);
    s.capacitor (3, 4, 47e-9);
    s.resistor (5, 4, 1e6);
    s.resistor (4, 0, 15e3);
    s.capacitor (5, 6, 2.2e-9);
    s.resistor (6, 0, 1e6);
    s.source (1);
    s.diodes (5, 0, twoIs, 2 * nVt);
    s.output (6);
    s.finish();

    auto& t = toneStage;
    t.begin (step);
    t.resistor (1, 2, 5.6e3);
    t.capacitor (1, 2, 5.6e-9);
    t.capacitor (2, 0, 5.6e-9);
    t.resistor (2, 3, 10e3 * tone);
    t.capacitor (3, 0, 18e-9);
    t.capacitor (2, 4, 47e-9);
    t.resistor (4, 0, 82.5e3); // volume 100 k and 470 k
    t.source (1);
    t.output (4);
    t.finish();

    auto& b = bump; // a gyrator: about 32 H in series with 56 nF, which lifts 120 Hz
    b.begin (step);
    b.resistor (3, 2, 6.8e3);
    b.capacitor (3, 2, 2.2e-9);
    b.capacitor (2, 4, 56e-9);
    b.capacitor (4, 5, 56e-9);
    b.resistor (5, 0, 470e3);
    b.resistor (6, 4, 1.2e3);
    b.opamp (1, 2, 3);
    b.opamp (5, 6, 6);
    b.source (1);
    b.output (3);
    b.finish();
}

void BluesDriveBlock::drive (float* x, int n) noexcept
{
    for (int i = 0; i < n; ++i)
    {
        stage1.process (x[i]);
        stack.process (supply1.soft (stage1.out(), 3.5));
        stage2.process (stack.out());
        toneStage.process (supply2.soft (stage2.out(), 3.5));
        bump.process (toneStage.out());
        x[i] = (float) bump.out();
    }
}

//==============================================================================
OrangeDistortionBlock::OrangeDistortionBlock() : DriveBlock (BlockType::orangeDistortion)
{
    first = &add ("distortion", "Distortion", 0, 10, 5, "");
    second = &add ("tone", "Tone", 0, 10, 4, "");
    level = &add ("level", "Level", -24, 24, 0, "dB");
    makeup = 0.55f;
}

void OrangeDistortionBlock::reset (double rate)
{
    step = 1 / rate;
    for (auto* n : { &booster, &amplifier, &clipping })
        n->reset();
    collector.reset();
    supply.reset();

    // It biases itself to about 3.7 V at the collector, which makes 0.53 mA through 10 k
    auto& b = booster;
    b.begin (step);
    b.capacitor (1, 2, 47e-9);
    b.resistor (2, 0, 100e3);
    b.resistor (3, 2, 470e3);
    b.capacitor (3, 2, 250e-12);
    b.resistor (3, 0, 10e3);
    b.resistor (3, 0, 100e3); // what follows
    b.resistor (4, 0, 22);
    b.transistor (2, 3, 4, 0.53e-3 / thermal, 450);
    b.source (1);
    b.output (3);
    b.finish();
}

void OrangeDistortionBlock::turn (float distortion, float tone) noexcept
{
    auto& a = amplifier;
    a.begin (step);
    a.capacitor (1, 2, 470e-9);
    a.resistor (2, 0, 100e3);
    a.resistor (4, 3, 100e3 * distortion);
    a.capacitor (4, 3, 250e-12);
    a.resistor (3, 5, 100e3 * (1 - distortion) + 4.7e3);
    a.capacitor (5, 0, 1e-6);
    a.opamp (2, 3, 4);
    a.source (1);
    a.output (4);
    a.finish();

    auto& c3 = clipping; // 3 the diodes, 4 the dark side of the tone pot, 6 the bright one, 7 its wiper
    c3.begin (step);
    c3.resistor (1, 2, 2.2e3);
    c3.capacitor (2, 3, 470e-9);
    c3.capacitor (3, 0, 10e-9);
    c3.resistor (3, 4, 6.8e3);
    c3.capacitor (4, 0, 100e-9);
    c3.capacitor (3, 5, 22e-9);
    c3.resistor (5, 6, 2.2e3);
    c3.resistor (6, 0, 6.8e3);
    c3.resistor (4, 7, 25e3 * tone);
    c3.resistor (7, 6, 25e3 * (1 - tone));
    c3.resistor (7, 0, 100e3);
    c3.source (1);
    c3.diodes (3, 0, twoIs, nVt);
    c3.output (7);
    c3.finish();
}

void OrangeDistortionBlock::drive (float* x, int n) noexcept
{
    for (int i = 0; i < n; ++i)
    {
        booster.process (x[i]);
        amplifier.process (collector.hard (booster.out(), -3.5, 5.2)); // from its bias point to ground, and to the battery
        clipping.process (supply.hard (amplifier.out(), -4, 4));
        x[i] = (float) clipping.out();
    }
}

//==============================================================================
OpAmpFuzzBlock::OpAmpFuzzBlock() : DriveBlock (BlockType::opAmpFuzz)
{
    first = &add ("sustain", "Sustain", 0, 10, 6, "");
    second = &add ("tone", "Tone", 0, 10, 5, "");
    level = &add ("level", "Level", -24, 24, 0, "dB");
    makeup = 0.25f;
}

void OpAmpFuzzBlock::reset (double rate)
{
    step = 1 / rate;
    for (auto* n : { &input, &filter, &clipping, &toneStage })
        n->reset();
    supply1.reset();
    supply2.reset();

    input.begin (step);
    input.capacitor (1, 2, 150e-9);
    input.resistor (2, 3, 56e3);
    input.resistor (4, 3, 330e3);
    input.opamp (0, 3, 4);
    input.source (1);
    input.output (4);
    input.finish();

    filter.begin (step); // a low-pass that rises a little before 1 kHz
    filter.resistor (1, 2, 10e3);
    filter.resistor (2, 3, 47e3);
    filter.capacitor (3, 0, 10e-9);
    filter.capacitor (2, 5, 4.7e-9);
    filter.resistor (5, 4, 560e3);
    filter.resistor (4, 6, 62e3);
    filter.capacitor (6, 0, 10e-6);
    filter.opamp (3, 4, 5);
    filter.source (1);
    filter.output (5);
    filter.finish();
}

void OpAmpFuzzBlock::turn (float sustain, float tone) noexcept
{
    auto& n = clipping;
    n.begin (step);
    n.resistor (1, 2, 10e3 * (1 - sustain));
    n.resistor (2, 0, 10e3 * sustain + 47);
    n.capacitor (2, 3, 4.7e-6);
    n.resistor (3, 4, 8.2e3);
    n.resistor (5, 4, 470e3);
    n.capacitor (5, 4, 15e-12);
    n.opamp (0, 4, 5);
    n.source (1);
    n.diodes (5, 4, twoIs, 3 * nVt); // three in a row, both ways
    n.output (5);
    n.finish();

    auto& t = toneStage;
    t.begin (step);
    t.capacitor (1, 2, 100e-9);
    t.resistor (2, 0, 1.2e3);
    t.capacitor (1, 3, 1e-6);
    t.resistor (3, 4, 5.6e3);
    t.capacitor (4, 0, 100e-9);
    t.resistor (4, 5, 10e3 * tone);
    t.resistor (5, 2, 10e3 * (1 - tone));
    t.resistor (5, 0, 50e3);
    t.source (1);
    t.output (5);
    t.finish();
}

void OpAmpFuzzBlock::drive (float* x, int n) noexcept
{
    for (int i = 0; i < n; ++i)
    {
        input.process (x[i]);
        filter.process (supply1.hard (input.out(), -4, 4));
        clipping.process (supply2.hard (filter.out(), -4, 4));
        toneStage.process (clipping.out());
        x[i] = (float) toneStage.out();
    }
}
