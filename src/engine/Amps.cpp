// Sources:
//  Valves: N. Koren, "Improved vacuum tube models for SPICE simulations" (normankoren.com): equations, and the parameters
//    of the 12AX7, 6L6 and 6550.
//  Tone stacks: D. T. Yeh, J. O. Smith, "Discretization of the '59 Fender Bassman Tone Stack", DAFx-06; part values from the
//    Guitarix project's list in the Faust libraries (tonestacks.lib).
//  Fender AB763 (Twin Reverb) and Marshall 2203/JCM800, 1959: R. Robinette's circuit descriptions (robrobinette.com).
//  1959 (lead channel), Deluxe Reverb AB763, Soldano SLO-100: the same descriptions; tone stacks from the Faust list again.
//  Vox AC30: ampbooks.com, "Vox AC30"; its tone stack from the Faust list, which notes that the circuit differs a little.
//  6V6, EL34, EL84: Koren's equation, fitted to current and transconductance in the data sheets (6V6: 250 V, -12.5 V, 49.5 mA,
//    mu 9.8; EL34: 250 V, screen 265 V, -13.5 V, 100 mA, 11 mA/V; EL84: 250 V, -7.3 V, 48 mA, 11.3 mA/V, mu 19). Knees are usual.
//  Speakers: resonances from the Celestion and Jensen data sheets. The rest of the drawn cabinets' curves is ours.
//  The other cabinets are impulse responses from Guitarix: see CabinetData.cpp.
// Where those don't give a value, a usual one is taken; these are marked "usual".
//  In the last four amps that goes for: supplies and idle currents (but the Deluxe's and the AC30's supply), sag, resonances, how much
//  feedback there is; the Deluxe's first stage and load; the 1959's load and the capacitor across its volume control, which is
//  left out; the AC30's second cathode and the capacitor in front of its volume control.
#include "Amps.h"
#include <cmath>

using juce::Decibels;

namespace
{
constexpr double twoPi = juce::MathConstants<double>::twoPi;

double audioTaper (double x) noexcept { return (std::pow (81.0, x) - 1) / 80; }

/** A curve in equal steps, straight in between, with its integral. Beyond the ends it stays level. */
struct Curve
{
    static constexpr int size = 2048;
    double lo = 0, perStep = 1;
    std::vector<double> values, integral;

    template <typename F>
    Curve (double from, double to, F&& f) : lo (from), perStep ((size - 1) / (to - from))
    {
        for (int i = 0; i < size; ++i)
            values.push_back (f (from + i / perStep));
        integral.push_back (0);
        for (size_t i = 1; i < values.size(); ++i)
            integral.push_back (integral.back() + 0.5 * (values[i - 1] + values[i]) / perStep);
    }
    double at (double x) const noexcept
    {
        const auto p = juce::jlimit (0.0, size - 1.0, (x - lo) * perStep);
        const auto i = juce::jmin (size - 2, (int) p);
        return values[(size_t) i] + (p - i) * (values[(size_t) i + 1] - values[(size_t) i]);
    }
    double integralAt (double x) const noexcept
    {
        const auto p = (x - lo) * perStep;
        if (p <= 0)
            return p * values.front() / perStep;
        if (p >= size - 1)
            return integral.back() + (p - (size - 1)) * values.back() / perStep;
        const auto i = (int) p;
        const auto f = p - i, a = values[(size_t) i], b = values[(size_t) i + 1];
        return integral[(size_t) i] + (a * f + 0.5 * (b - a) * f * f) / perStep;
    }
    /** The mean over a straight line from one input to the next: sampling the curve itself would alias. */
    double mean (double from, double to) const noexcept
    {
        return std::abs (to - from) < 1e-4 ? at (0.5 * (from + to)) : (integralAt (to) - integralAt (from)) / (to - from);
    }
};

/** Finds x with f (x) = 0 for a rising f. */
template <typename F>
double solve (double lo, double hi, F&& f)
{
    for (int i = 0; i < 36; ++i)
        (f (0.5 * (lo + hi)) > 0 ? hi : lo) = 0.5 * (lo + hi);
    return 0.5 * (lo + hi);
}

double softPlus (double x, double width) { return x > 30 * width ? x : width * std::log1p (std::exp (x / width)); }

double triodeCurrent (double grid, double plate) // 12AX7
{
    constexpr double mu = 100, ex = 1.4, kg1 = 1060, kp = 600, kvb = 300;
    if (plate <= 0)
        return 0;
    const auto e = plate / kp * softPlus (kp * (1 / mu + grid / std::sqrt (kvb + plate * plate)), 1);
    return 2 * std::pow (e, ex) / kg1;
}

struct Pentode { double mu, ex, kg1, kp, kvb; };
constexpr Pentode type6L6 { 8.7, 1.35, 1460, 48, 12 }, type6550 { 7.9, 1.35, 890, 60, 24 }, type6V6 { 9.8, 1.35, 2049, 48, 12 },
                  typeEL34 { 10.85, 1.35, 777, 60, 24 }, typeEL84 { 19, 1.35, 676, 150, 24 };

double pentodeCurrent (const Pentode& p, double grid, double screen, double plate)
{
    const auto e = screen / p.kp * softPlus (p.kp * (1 / p.mu + grid / screen), 1);
    return 2 * std::pow (e, p.ex) / p.kg1 * std::atan (juce::jmax (0.0, plate) / p.kvb);
}

constexpr double gridResistance = 2000;
constexpr double gridWidth = 0.08;

/** A 12AX7 with its plate and cathode resistors, as the current for a voltage on the way to its grid. */
struct Stage
{
    double supply, cathodeR, cathodeC; // cathodeC 0: no capacitor there
    double sourceR, couplingC, leakR;
    double plateLoad, plateC;           // 100 k is the usual load; plateC: a capacitor across it, or 0

    double restCathode = 0, restCurrent = 0;
    Curve current;

    Stage (double supplyV, double rk, double ck, double rs, double cc, double rg, double load = 100e3, double cp = 0)
        : supply (supplyV), cathodeR (rk), cathodeC (ck), sourceR (rs), couplingC (cc), leakR (rg), plateLoad (load), plateC (cp),
          current (-14, 10, [=] (double open)
          {
              // Above the cathode the grid draws current, which the source resistance turns into a loss.
              const auto grid = [=] (double cathode) { return open - cathode - softPlus (open - cathode, gridWidth) * rs / (rs + gridResistance); };
              const auto after = [=] (double i) { return triodeCurrent (grid (ck > 0 ? 0 : i * rk), supplyV - i * (load + rk)); };
              return solve (0, supplyV / load, [&] (double i) { return i - after (i); });
          })
    {
        restCathode = ck > 0 ? solve (0, 10, [this] (double v) { return v / cathodeR - current.at (-v); }) : 0;
        restCurrent = current.at (-restCathode);
    }
    double gridCurrent (double open) const noexcept { return juce::jmax (0.0, open) / (sourceR + gridResistance); }
};

/** Phase inverter, a push-pull pair of pentodes and the transformer, with the feedback around them. Volts at the phase
    inverter's grid in, share of the supply voltage out. */
Curve makePower (const Pentode& p, int pairs, double supply, double load, double idle, double feedback)
{
    constexpr double inverterGain = 25, inverterSwing = 75; // usual
    const auto bias = solve (-90, -5, [&] (double g) { return pentodeCurrent (p, g, supply, supply) - idle; });
    const auto open = [&] (double in)
    {
        const auto v = inverterSwing * std::tanh (in * inverterGain / inverterSwing);
        // The inverter cannot push the grids above their cathodes.
        const auto grid = [&] (double g) { return g - 0.95 * softPlus (g, 1.0); };
        const auto a = grid (bias + v), b = grid (bias - v);
        return solve (-supply, supply, [&] (double y)
        { return y - pairs * load / 4 * (pentodeCurrent (p, a, supply, supply - y) - pentodeCurrent (p, b, supply, supply + y)); });
    };
    // With feedback the input has to be larger by what comes back.
    constexpr int n = 1200;
    constexpr double range = 12;
    std::vector<double> in, out;
    for (int i = 0; i <= n; ++i)
    {
        const auto w = range * std::pow (2.0 * i / n - 1, 3); // more points where it is steep
        out.push_back (open (w));
        in.push_back (w + feedback * out.back());
    }
    return { -range, range, [&] (double x)
    {
        const auto i = (size_t) juce::jlimit (1, n, (int) (std::upper_bound (in.begin(), in.end(), x) - in.begin()));
        return (out[i - 1] + (out[i] - out[i - 1]) * juce::jlimit (0.0, 1.0, (x - in[i - 1]) / (in[i] - in[i - 1]))) / supply;
    } };
}

struct ToneStack { double r1, r2, r3, r4, c1, c2, c3; };
struct Loss { int after; double top, bottom, cap; }; // two resistors behind a valve, and the capacitor across the upper one
}

struct AmpBlock::Model
{
    const char* name;
    std::vector<Stage> stages;
    ToneStack stack;
    int stackAfter;              // which valve feeds the tone stack
    double brightCap;            // across the volume control behind the first valve
    double volumeR;              // that control
    std::vector<Loss> losses;    // two at most
    double mixing;               // loss on the way to the phase inverter
    Curve power;
    double sagDepth;
    double resonance, resonanceDb, trebleDb, presenceDb; // what the speaker's impedance and the presence control do: our choice
    double masterCurve;          // the master is x to this power, 0: an audio taper. Only the 2203 has one; the others get one that starts more open
    double makeup;               // to the loudness of a normalised NAM model at the usual setting

    static const std::array<Model, numModels>& all()
    {
        constexpr double u = 1e-6, n = 1e-9, p = 1e-12, k = 1e3, M = 1e6;
        static const std::array<Model, numModels> models { {
            { "US Clean", // Twin Reverb, normal channel
              { { 270, 1.5 * k, 25 * u, 34 * k, 100 * n, 1 * M }, { 270, 1.64 * k, 25 * u, 100 * k, 100 * n, 1 * M } }, // 820 ohms shared by two valves
              { 250 * k, 250 * k, 10 * k, 100 * k, 120 * p, 100 * n, 47 * n }, 0, 47 * p, 1 * M, {}, 0.5,
              makePower (type6L6, 2, 460, 2000, 0.035, 0.0097), 0.05, 110, 2.5, 3, 7, 1, 0.66 },
            { "Tweed Crunch", // Bassman 5F6-A, and the 1959 that Marshall made of it
              { { 300, 820, 330 * u, 34 * k, 22 * n, 1 * M }, { 300, 820, 0, 220 * k, 22 * n, 1 * M } },
              { 250 * k, 1 * M, 25 * k, 56 * k, 250 * p, 20 * n, 20 * n }, 1, 100 * p, 1 * M, { { 0, 470 * k, 470 * k, 470 * p } }, 1,
              makePower (type6L6, 1, 430, 4000, 0.035, 0.005), 0.14, 90, 3, 3, 7, 1, 0.22 },
            { "British Lead", // JCM800 2203, high input, with the 6550 of the amps sold in the USA
              { { 300, 2.7 * k, 0.68 * u, 68 * k, 22 * n, 1 * M }, { 300, 10 * k, 0, 220 * k, 22 * n, 1 * M }, { 300, 820, 0, 220 * k, 22 * n, 1 * M } },
              { 220 * k, 1 * M, 22 * k, 33 * k, 470 * p, 22 * n, 22 * n }, 2, 1 * n, 1 * M, { { 1, 470 * k, 470 * k, 470 * p } }, 1,
              makePower (type6550, 2, 470, 1700, 0.035, 0.0036), 0.08, 95, 3.5, 3, 8, 0, 0.12 },
            { "US Deluxe", // Deluxe Reverb AB763. Its middle resistor is fixed at 6.8 k, which is where the knob stands at 5
              { { 270, 1.5 * k, 25 * u, 34 * k, 100 * n, 1 * M }, { 270, 1.64 * k, 25 * u, 100 * k, 20 * n, 1 * M } },
              { 250 * k, 250 * k, 13.6 * k, 100 * k, 250 * p, 100 * n, 47 * n }, 0, 47 * p, 1 * M, {}, 0.5,
              makePower (type6V6, 1, 415, 6600, 0.022, 0.0075), 0.13, 100, 3, 3, 7, 0.2, 0.31 },
            { "British Plexi", // Marshall 1959, lead channel, EL34
              { { 300, 2.7 * k, 0.68 * u, 34 * k, 22 * n, 1 * M }, { 300, 820, 0.68 * u, 220 * k, 2.2 * n, 1 * M } },
              { 250 * k, 1 * M, 25 * k, 33 * k, 500 * p, 22 * n, 22 * n }, 1, 0, 1 * M, { { 0, 470 * k, 470 * k, 470 * p } }, 1,
              makePower (typeEL34, 2, 460, 1700, 0.035, 0.0036), 0.09, 95, 3.5, 3, 8, 1, 0.25 },
            { "British Chime", // Vox AC30 with top boost: no feedback, valves biased by their cathodes. The middle is fixed at 10 k, the knob's 5
              { { 275, 1.5 * k, 25 * u, 34 * k, 22 * n, 1 * M, 220 * k }, { 275, 1.5 * k, 0, 150 * k, 500 * p, 500 * k } },
              { 1 * M, 1 * M, 20 * k, 100 * k, 50 * p, 22 * n, 22 * n }, 1, 100 * p, 500 * k, {}, 1,
              makePower (typeEL84, 2, 335, 4000, 0.045, 0), 0.16, 85, 4.5, 4, 5, 2.4, 0.16 },
            { "Modern Lead", // Soldano SLO-100, overdrive channel, without its effects loop
              { { 300, 1.8 * k, 1 * u, 68 * k, 22 * n, 1 * M, 220 * k }, { 300, 1.8 * k, 0, 240 * k, 20 * n, 1 * M },
                { 300, 39 * k, 0, 320 * k, 20 * n, 1 * M, 100 * k, 1 * n }, { 300, 1.8 * k, 1 * u, 320 * k, 20 * n, 1 * M, 220 * k } },
              { 250 * k, 1 * M, 25 * k, 47 * k, 470 * p, 20 * n, 20 * n }, 3, 1 * n, 500 * k, { { 0, 470 * k, 500 * k, 2 * n }, { 1, 470 * k, 1 * M, 0 } }, 1,
              makePower (type6L6, 2, 470, 2200, 0.035, 0.0094), 0.06, 95, 3.5, 3, 8, 0, 0.138 },
        } };
        return models;
    }
};

//==============================================================================
AmpBlock::AmpBlock()
    : Block (BlockType::amp),
      model (add ("model", "Model", 0, numModels - 1, 0, "")),
      level (add ("level", "Level", -24, 24, 0, "dB"))
{
    for (auto& m : Model::all())
        model.choices.add (m.name);
    knobs = { &add ("gain", "Gain", 0, 10, 5, ""), &add ("bass", "Bass", 0, 10, 5, ""), &add ("mid", "Mid", 0, 10, 5, ""),
              &add ("treble", "Treble", 0, 10, 5, ""), &add ("presence", "Presence", 0, 10, 4, ""), &add ("master", "Master", 0, 10, 5, "") };
    std::rotate (params.begin() + 1, params.begin() + 2, params.end()); // the level comes last
}

void AmpBlock::Divider::design (double top, double bottom, double cap, double step) noexcept
{
    // H (s) = bottom (1 + s top cap) / (top + bottom + s top bottom cap)
    const auto k = 2 / step, zero = k * top * cap, pole = k * top * bottom * cap, sum = top + bottom;
    b0 = bottom * (1 + zero) / (sum + pole);
    b1 = bottom * (1 - zero) / (sum + pole);
    a1 = (sum - pole) / (sum + pole);
}

double AmpBlock::Divider::process (double x) noexcept
{
    const auto y = b0 * x + z;
    z = b1 * x - a1 * y;
    return y;
}

AmpBlock::Knobs AmpBlock::wanted() const noexcept
{
    Knobs k;
    for (size_t i = 0; i < k.size(); ++i)
        k[i] = knobs[i]->get() / 10;
    return k;
}

void AmpBlock::reset() noexcept
{
    const auto& m = Model::all()[(size_t) current];
    for (size_t i = 0; i < triodes.size(); ++i)
    {
        const auto rest = i < m.stages.size() ? m.stages[i].restCathode : 0.0;
        triodes[i] = { 0, 0, rest, -rest, 0 };
    }
    volume.z = 0;
    toneStack.reset();
    inverterCap = lastPower = sag = 0;
    for (auto* f : { &speakerLow, &speakerHigh, &presenceShelf })
        f->reset();
    now = wanted();
    turn();
    const auto sr = currentSpec.sampleRate;
    for (size_t i = 0; i < m.losses.size(); ++i)
    {
        dividers[i].z = 0;
        dividers[i].design (m.losses[i].top, m.losses[i].bottom, m.losses[i].cap, step);
    }
    speakerLow.peak (sr, m.resonance, 1.2, m.resonanceDb);
    speakerHigh.shelf (sr, 1800, m.trebleDb, true);
}

void AmpBlock::prepare()
{
    const auto sr = currentSpec.sampleRate;
    const auto doublings = sr < 50000 ? 2 : sr < 100000 ? 1 : 0;
    oversampling = std::make_unique<juce::dsp::Oversampling<float>> (1, doublings, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true);
    oversampling->initProcessing ((size_t) currentSpec.maxBlock);
    latency = juce::roundToInt (oversampling->getLatencyInSamples());
    step = 1 / (sr * (1 << doublings));
    current = juce::roundToInt (model.get());
    fade = 1;
    outGain.reset (sr, 0.02);
    outGain.setCurrentAndTargetValue (Decibels::decibelsToGain (level.get()));
    reset();
}

void AmpBlock::wake() noexcept
{
    current = juce::roundToInt (model.get());
    fade = 1;
    oversampling->reset();
    reset();
}

void AmpBlock::turn() noexcept
{
    const auto& m = Model::all()[(size_t) current];
    designed = now;
    const auto top = juce::jmax (1e-4, audioTaper (now[gain]));
    volume.design (m.volumeR * (1 - top) + 1, m.volumeR * top, m.brightCap, step);
    masterGain = m.masterCurve > 0 ? std::pow (now[master], m.masterCurve) : audioTaper (now[master]);
    presenceShelf.shelf (currentSpec.sampleRate, 2200, m.presenceDb * now[presence], true);

    // The three pots, four resistors and three capacitors of the tone stack, solved for its output (Yeh and Smith)
    const auto& [r1, r2, r3, r4, c1, c2, c3] = m.stack;
    const double t = now[treble], md = now[mid], l = std::exp (3.4 * (now[bass] - 1.0));
    const auto c123 = c1 * c2 * c3, r33 = r3 * r3, bend = md - md * md; // the mid pot works against itself
    const auto b1 = t * c1 * r1 + md * c3 * r3 + l * (c1 + c2) * r2 + (c1 + c2) * r3;
    const auto b2 = t * c1 * (c2 + c3) * r1 * r4 + bend * (c1 + c2) * c3 * r33 + md * c1 * c3 * r1 * r3
                  + l * (c1 * c2 * r1 * r2 + c1 * (c2 + c3) * r2 * r4) + l * md * (c1 + c2) * c3 * r2 * r3
                  + c1 * c2 * r1 * r3 + c1 * (c2 + c3) * r3 * r4;
    const auto common = l * md * c123 * r2 * r3 * (r1 + r4) + bend * c123 * r33 * (r1 + r4);
    const auto b3 = common + t * (1 - md) * c123 * r1 * r3 * r4 + t * l * c123 * r1 * r2 * r4;
    const auto a1 = c1 * r1 + (c1 + c2) * r3 + (c2 + c3) * r4 + md * c3 * r3 + l * (c1 + c2) * r2;
    const auto a2 = md * (c1 * c3 * r1 * r3 - c2 * c3 * r3 * r4) + bend * (c1 + c2) * c3 * r33 + l * md * (c1 + c2) * c3 * r2 * r3
                  + l * (c1 * c2 * r2 * r4 + c1 * c2 * r1 * r2 + (c1 + c2) * c3 * r2 * r4)
                  + c1 * (c2 + c3) * r1 * r4 + c1 * c2 * r3 * (r4 + r1) + (c1 + c2) * c3 * r3 * r4;
    const auto a3 = common - md * c123 * r1 * r3 * r4 + l * c123 * r1 * r2 * r4 + c123 * r1 * r3 * r4;
    toneStack.design (1 / step, { 0, b1, b2, b3 }, { 1, a1, a2, a3 });
}

double AmpBlock::amplify (const Model& m, int index, double in) noexcept
{
    const auto& s = m.stages[(size_t) index];
    auto& t = triodes[(size_t) index];

    // Through the coupling capacitor. Loud notes charge it by way of the grid, and the valve goes cold for a moment.
    const auto open = in - t.coupling;
    // The capacitance between plate and grid counts as many times as the stage amplifies: about 170 pF
    t.miller += (open - t.miller) * step / (step + s.sourceR * 170e-12);
    const auto grid = t.miller - t.cathode;
    const auto current = s.current.mean (t.last, grid);
    // Without a capacitor the cathode follows the current, and the grid conducts only above that
    t.coupling += step * (open / s.leakR + s.gridCurrent (s.cathodeC > 0 ? grid : grid - current * s.cathodeR)) / s.couplingC;
    t.last = grid;
    if (s.cathodeC > 0)
        t.cathode += step * (current - t.cathode / s.cathodeR) / s.cathodeC;
    const auto out = (s.restCurrent - current) * s.plateLoad;
    t.plate += (out - t.plate) * step / (step + s.plateLoad * s.plateC);
    return t.plate;
}

void AmpBlock::drive (const Model& m, float* x, int n) noexcept
{
    const auto fall = step / 0.12, rise = step / 0.015, inverterStep = step / (22e-9 * 1e6);
    for (int i = 0; i < n; ++i)
    {
        auto v = (double) x[i]; // full scale is taken as 1 V, as in the pedals
        for (int stage = 0; stage < (int) m.stages.size(); ++stage)
        {
            v = amplify (m, stage, v);
            if (stage == m.stackAfter) // the cathode follower in front of it, where there is one, is taken as perfect
                v = toneStack.process (v);
            if (stage == 0)
                v = volume.process (v);
            for (size_t i = 0; i < m.losses.size(); ++i)
                if (stage == m.losses[i].after)
                    v = dividers[i].process (v);
        }
        v = v * m.mixing * masterGain;
        inverterCap += (v - inverterCap) * inverterStep;
        v -= inverterCap;

        // The louder it plays, the further the supply sinks, and with it the level at which it clips.
        const auto supply = 1 - m.sagDepth * sag;
        const auto drive = v / supply;
        const auto out = m.power.mean (lastPower, drive) * supply;
        lastPower = drive;
        const auto load = juce::jmin (1.0, std::abs (out) * 1.6);
        sag += (load - sag) * (load > sag ? rise : fall);
        x[i] = (float) out;
    }
}

void AmpBlock::process (juce::AudioBuffer<float>& buffer) noexcept
{
    const auto total = buffer.getNumSamples();
    const auto sr = (float) currentSpec.sampleRate;
    auto *l = buffer.getWritePointer (0), *r = buffer.getWritePointer (1);
    for (int i = 0; i < total; ++i)
        l[i] = 0.5f * (l[i] + r[i]);

    juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), 1, (size_t) total);
    const auto up = oversampling->processSamplesUp (block);
    auto* x = up.getChannelPointer (0);
    const auto ratio = (int) up.getNumSamples() / total;

    outGain.setTargetValue (Decibels::decibelsToGain (level.get()));
    const auto target = wanted();
    const auto chosen = juce::roundToInt (model.get());
    for (int start = 0; start < total; start += 8)
    {
        const auto n = juce::jmin (8, total - start);
        if (chosen != current && fade == 0)
        {
            current = chosen;
            reset();
        }
        if (now != target)
        {
            const auto k = 1.0f - std::exp (-(float) n / (0.015f * sr));
            for (size_t i = 0; i < now.size(); ++i)
            {
                now[i] += (target[i] - now[i]) * k;
                if (std::abs (target[i] - now[i]) < 0.0005f)
                    now[i] = target[i];
            }
            turn();
        }
        const auto& m = Model::all()[(size_t) current];
        drive (m, x + start * ratio, n * ratio);
    }
    oversampling->processSamplesDown (block);

    for (auto* f : { &speakerLow, &speakerHigh, &presenceShelf })
        f->process (l, total, 0);
    const auto makeup = (float) Model::all()[(size_t) current].makeup;
    const auto fadeStep = 1 / (0.01f * sr);
    for (int i = 0; i < total; ++i)
    {
        fade = juce::jlimit (0.0f, 1.0f, fade + (chosen == current ? fadeStep : -fadeStep));
        l[i] = r[i] = l[i] * outGain.getNextValue() * makeup * fade;
    }
}

//==============================================================================
namespace
{
struct Peak { double freq, q, dB; };
struct Speaker
{
    const char* name;
    double resonance, resonanceQ;
    std::array<Peak, 7> peaks;
    double roll1, roll2; // two second order low-passes
};

// Shapes that a close dynamic microphone typically gives with such cabinets, drawn by hand; the resonances come from the data sheets.
constexpr std::array<Speaker, CabinetBlock::numDrawn> speakers { {
    { "2x12 Open US", 95, 0.9, { { { 125, 1.2, 2.5 }, { 420, 1.0, -3 }, { 1200, 1.2, -1.5 }, { 2600, 1.1, 5 }, { 3900, 2.5, 3 }, { 5300, 4, -5 }, { 6400, 4, 2 } } }, 5200, 6800 },       // Jensen C12N: 113 Hz
    { "2x12 Open UK", 75, 0.8, { { { 110, 1.2, 2 }, { 380, 1.0, -2.5 }, { 900, 1.5, 1 }, { 2300, 1.2, 5.5 }, { 3500, 3, 3.5 }, { 4600, 5, -4 }, { 5800, 4, 3 } } }, 5300, 7200 },         // Celestion Blue: 75 Hz
    { "4x12 Closed Vintage", 72, 1.1, { { { 105, 1.3, 4 }, { 330, 0.9, -3 }, { 620, 2, 1.5 }, { 1500, 1.5, 1 }, { 2400, 1.4, 5 }, { 3300, 3, 2 }, { 4300, 4, -6 } } }, 4700, 6500 },   // Celestion G12M: 75 Hz
    { "4x12 Closed Modern", 72, 1.2, { { { 100, 1.3, 4.5 }, { 420, 0.9, -4.5 }, { 800, 1.5, -1 }, { 1600, 1.5, 2 }, { 2700, 1.3, 7.5 }, { 3800, 4, -3 }, { 4700, 4, 3 } } }, 5000, 7000 }, // Celestion Vintage 30: 75 Hz
} };
}

CabinetBlock::CabinetBlock()
    : Block (BlockType::cabinet),
      model (add ("model", "Model", 0, numModels - 1, 0, "")),
      mic (add ("mic", "Mic Edge", 0, 100, 30, "%")),
      lowCut (add ("lowCut", "Low Cut", 20, 500, 20, "Hz", 100)),
      highCut (add ("highCut", "High Cut", 2000, 20000, 20000, "Hz", 8000)),
      level (add ("level", "Level", -36, 24, 0, "dB"))
{
    for (auto& s : speakers)
        model.choices.add (s.name);
    for (auto& ir : cabinetIrs)
        model.choices.add (ir.name);
}

void CabinetBlock::design (Sections& b, int index, const Settings& s, double sr) noexcept
{
    size_t i = 0;
    auto edge = s[0];
    if (index < numDrawn)
    {
        const auto& c = speakers[(size_t) index];
        b[i++].highPass (sr, c.resonance, c.resonanceQ);
        for (auto& p : c.peaks)
            b[i++].peak (sr, p.freq, p.q, p.dB);
        b[i++].lowPass (sr, c.roll1, 0.85);
        b[i++].lowPass (sr, c.roll2, 0.85);
    }
    else
    {
        for (; i < numSections - 3; ++i)
            b[i].peak (sr, 1000, 1, 0); // lets everything through: the convolution has done this part
        edge -= 30; // where the knob starts, the recording is as it was made
    }
    b[i++].shelf (sr, 1900, -0.09 * edge, true); // towards the edge of the cone there is less treble
    b[i++].highPass (sr, s[1], 0.7071);
    b[i++].lowPass (sr, s[2], 0.7071);
}

/** The gain that lets white noise through at its own level, as the IR block does with its files. */
float CabinetBlock::normaliseGain (int index)
{
    static const auto gains = []
    {
        std::array<float, numModels> g {};
        for (int m = numDrawn; m < numModels; ++m)
        {
            const auto& ir = cabinetIrs[(size_t) (m - numDrawn)];
            double energy = 0;
            for (int i = 0; i < ir.length; ++i)
                energy += juce::square ((double) ir.samples[i]);
            g[(size_t) m] = (float) (1 / std::sqrt (energy));
        }
        for (int m = 0; m < numDrawn; ++m)
        {
            Sections b;
            design (b, m, { 0, 20, 20000 }, 48000);
            double power = 0;
            for (int i = 0; i < 2000; ++i)
            {
                double h = 1;
                for (auto& s : b)
                    h *= s.magnitude ((i + 0.5) * 12, 48000);
                power += h * h / 2000;
            }
            g[(size_t) m] = (float) (1 / std::sqrt (power));
        }
        return g;
    }();
    return gains[(size_t) index];
}

void CabinetBlock::choose (int index) noexcept
{
    current = index;
    for (auto& s : sections)
        s.reset();
    if (index >= numDrawn)
        convolutions[(size_t) (index - numDrawn)]->reset();
    design (sections, current, designed, currentSpec.sampleRate);
    outGain.setCurrentAndTargetValue (Decibels::decibelsToGain (level.get()) * normaliseGain (current));
}

void CabinetBlock::prepare()
{
    using C = juce::dsp::Convolution;
    for (auto& c : convolutions)
        c.reset();
    if (queue == nullptr)
        queue = std::make_unique<juce::dsp::ConvolutionMessageQueue>();
    for (size_t i = 0; i < convolutions.size(); ++i)
    {
        juce::AudioBuffer<float> ir (1, cabinetIrs[i].length);
        ir.copyFrom (0, 0, cabinetIrs[i].samples, cabinetIrs[i].length);
        convolutions[i] = std::make_unique<C> (*queue);
        convolutions[i]->loadImpulseResponse (dsputil::resampleImpulse (ir, 48000, currentSpec.sampleRate), currentSpec.sampleRate, C::Stereo::no, C::Trim::no, C::Normalise::no);
        convolutions[i]->prepare ({ currentSpec.sampleRate, (juce::uint32) currentSpec.maxBlock, 2 }); // waits for the IR
    }

    fade = 1;
    smoothed = designed = settings();
    outGain.reset (currentSpec.sampleRate, 0.02);
    choose (juce::roundToInt (model.get()));
}

void CabinetBlock::process (juce::AudioBuffer<float>& b) noexcept
{
    const auto target = settings();
    const auto total = b.getNumSamples();
    const auto sr = (float) currentSpec.sampleRate;
    const auto chosen = juce::roundToInt (model.get());
    const auto fadeStep = 1 / (0.01f * sr);
    auto *l = b.getWritePointer (0), *r = b.getWritePointer (1);

    if (chosen != current && fade == 0)
        choose (chosen);
    if (current >= numDrawn)
    {
        juce::dsp::AudioBlock<float> block (b);
        convolutions[(size_t) (current - numDrawn)]->process (juce::dsp::ProcessContextReplacing<float> (block));
    }

    for (int start = 0; start < total; start += 16)
    {
        const auto n = juce::jmin (16, total - start);
        const auto k = 1.0f - std::exp (-(float) n / (0.015f * sr));
        for (size_t i = 0; i < target.size(); ++i)
        {
            smoothed[i] += (target[i] - smoothed[i]) * k;
            if (std::abs (target[i] - smoothed[i]) < 0.001f * (1 + target[i]))
                smoothed[i] = target[i];
        }
        if (smoothed != designed)
        {
            designed = smoothed;
            design (sections, current, designed, sr);
        }
        for (auto& s : sections)
            for (int ch = 0; ch < 2; ++ch)
                s.process (b.getWritePointer (ch, start), n, ch);

        outGain.setTargetValue (Decibels::decibelsToGain (level.get()) * normaliseGain (current));
        for (int i = start; i < start + n; ++i)
        {
            fade = juce::jlimit (0.0f, 1.0f, fade + (chosen == current ? fadeStep : -fadeStep));
            const auto g = outGain.getNextValue() * fade;
            l[i] *= g;
            r[i] *= g;
        }
    }
}

float CabinetBlock::magnitudeAt (double freq) const
{
    Sections b;
    const auto index = juce::roundToInt (model.get());
    design (b, index, settings(), currentSpec.sampleRate);
    auto m = Decibels::decibelsToGain (level.get()) * normaliseGain (index);
    if (index >= numDrawn)
    {
        const auto& ir = cabinetIrs[(size_t) (index - numDrawn)];
        const auto turn = std::polar (1.0, -twoPi * freq / 48000);
        std::complex<double> phase = 1, sum = 0;
        for (int i = 0; i < ir.length; ++i, phase *= turn)
            sum += phase * (double) ir.samples[i];
        m *= freq < 24000 ? (float) std::abs (sum) : 0.0f;
    }
    for (auto& s : b)
        m *= s.magnitude (freq, currentSpec.sampleRate);
    return m;
}
