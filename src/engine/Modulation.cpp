// Sources:
//  Phaser: MXR Phase 90; F. Eichas et al., "Physical Modeling of the MXR Phase 90 Guitar Effect Pedal", DAFx-14.
//  Chorus: Boss CE-2 schematic; MN3007 bucket brigade, 1024 stages.
//  Delay: Boss DM-2/DM-3 schematics (MN3005/MN3205 and the filters around them).
//  Flanger: 1024 stages as in the chorus. The range of the delay and the filter are our choice, not taken from a pedal.
//  Digital delay: no particular product.
//  Reverb: J. Dattorro, "Effect Design, Part 1: Reverberator and Other Filters", J. Audio Eng. Soc. 45(9), 1997.
#include "Modulation.h"
#include <cmath>

namespace
{
constexpr double pi = juce::MathConstants<double>::pi;
constexpr double twoPi = juce::MathConstants<double>::twoPi;
constexpr double glide = 0.02;      // seconds for a knob change
constexpr double crossfade = 0.03;  // seconds for a delay time change

void advancePhase (double& phase, double step) noexcept
{
    phase += step;
    if (phase >= 1.0)
        phase -= 1.0;
}

/** 4-point Hermite: between y0 and y1, at f from y0. */
float hermite (float before, float y0, float y1, float after, float f) noexcept
{
    const auto c1 = 0.5f * (y1 - before);
    const auto c2 = before - 2.5f * y0 + 2.0f * y1 - 0.5f * after;
    const auto c3 = 0.5f * (after - before) + 1.5f * (y0 - y1);
    return ((c3 * f + c2) * f + c1) * f + y0;
}

void start (juce::SmoothedValue<float>& v, double sampleRate, float value) noexcept
{
    v.reset (sampleRate, glide);
    v.setCurrentAndTargetValue (value);
}

// 0 % is exactly dry and 50 % is both in full
float dryShare (float m) noexcept { return juce::jmin (1.0f, 2.0f - 2.0f * m); }
float wetShare (float m) noexcept { return juce::jmin (1.0f, 2.0f * m); }

//==============================================================================
// Phase 90: fc = 1 / (2 pi (Rfix || Rjfet) C), C = 47 nF, Rfix = 22k.
constexpr double phaserLow = 1.0 / (twoPi * 22000.0 * 47.0e-9); // JFET off, about 154 Hz
constexpr double phaserHigh = 2500.0;                            // JFET at its most conductive
constexpr float phaserFeedback = 0.45f;                          // the "block logo" resistor

//==============================================================================
// CE-2: the clock is about 110 kHz at the centre, so the delay is 1024 / (2 * 110 kHz).
constexpr double chorusCentre = 1024.0 / (2.0 * 110000.0);
constexpr double chorusSwing = 0.0023; // seconds either way at full depth: our choice, not taken from the pedal

//==============================================================================
constexpr double flangerLongest = 0.010, flangerShortest = 0.0005; // seconds
constexpr double flangerCutoff = 10000.0;

//==============================================================================
constexpr double tremoloEdge = 0.004; // seconds a square step takes, so that it doesn't click

//==============================================================================
// The DM-3 has 3rd order 2.5 kHz in front and 3rd order 1.9 kHz + 2nd order 4.4 kHz behind, which makes
// very dark repeats. One 3rd order Butterworth in the loop keeps them usable.
constexpr double delayCutoff = 3000.0;
constexpr double delayRumble = 60.0;
constexpr float delayCeiling = 0.9f; // where self-oscillation runs into the rails

/** The time of a note at a tempo; choice 0 is the knob instead. */
const juce::StringArray& noteNames()
{
    static const juce::StringArray names { "Off", "1/2", "1/4.", "1/4", "1/4T", "1/8.", "1/8", "1/8T", "1/16" };
    return names;
}
float noteMs (float choice, float knobMs, const std::atomic<float>* tempo, float longest) noexcept
{
    // Quarter notes per choice
    static constexpr std::array<float, 9> beats { 0.0f, 2.0f, 1.5f, 1.0f, 2.0f / 3.0f, 0.75f, 0.5f, 1.0f / 3.0f, 0.25f };
    const auto i = juce::jlimit (0, (int) beats.size() - 1, juce::roundToInt (choice));
    if (i == 0)
        return knobMs;
    auto bpm = tempo != nullptr ? tempo->load (std::memory_order_relaxed) : 120.0f;
    if (! (bpm > 0.0f))
        bpm = 120.0f;
    return juce::jlimit (20.0f, longest, beats[(size_t) i] * 60000.0f / bpm);
}

float saturate (float x) noexcept { return delayCeiling * std::tanh (x / delayCeiling); } // unity for small signals

//==============================================================================
// Dattorro's lengths are given at 29761 Hz.
constexpr double plateRate = 29761.0;
enum { in1, in2, in3, in4, modLeft, firstLeft, apLeft, lastLeft, modRight, firstRight, apRight, lastRight };
constexpr std::array<int, 12> plateLengths { 142, 107, 379, 277, 672, 4453, 1800, 3720, 908, 4217, 2656, 3163 };
constexpr double plateLoopSeconds = (672 + 4453 + 1800 + 3720 + 908 + 4217 + 2656 + 3163) / plateRate;
constexpr double plateExcursion = 16.0;
constexpr double plateModRate = 1.0;
constexpr float plateInputDiffusion1 = 0.75f, plateInputDiffusion2 = 0.625f, plateDecayDiffusion1 = 0.70f;
constexpr float plateMakeup = 0.55f; // on top of the table's 0.6: at 2 s the plate sits a little under the dry guitar

// Table 2, seven taps for the left output and then seven for the right one.
struct Tap { int line, offset; float sign; };
constexpr std::array<Tap, 14> plateTaps { {
    { firstRight, 266, 1.0f }, { firstRight, 2974, 1.0f }, { apRight, 1913, -1.0f }, { lastRight, 1996, 1.0f },
    { firstLeft, 1990, -1.0f }, { apLeft, 187, -1.0f }, { lastLeft, 1066, -1.0f },
    { firstLeft, 353, 1.0f }, { firstLeft, 3627, 1.0f }, { apLeft, 1228, -1.0f }, { lastLeft, 2673, 1.0f },
    { firstRight, 2111, -1.0f }, { apRight, 335, -1.0f }, { lastRight, 121, -1.0f },
} };
} // namespace

//==============================================================================
PhaserBlock::PhaserBlock()
    : Block (BlockType::phaser),
      rate (add ("rate", "Rate", 0.05f, 8.0f, 0.5f, "Hz", 0.8f)),
      depth (add ("depth", "Depth", 0.0f, 100.0f, 100.0f, "%")),
      feedback (addToggle ("feedback", "Feedback", true)) {}

void PhaserBlock::prepare()
{
    phase = 0;
    start (sweep, currentSpec.sampleRate, depth.get() / 100.0f);
    start (resonance, currentSpec.sampleRate, feedback.get() > 0.5f ? phaserFeedback : 0.0f);
    states = {};
}

void PhaserBlock::wake() noexcept
{
    states = {};
    sweep.setCurrentAndTargetValue (depth.get() / 100.0f);
    resonance.setCurrentAndTargetValue (feedback.get() > 0.5f ? phaserFeedback : 0.0f);
}

void PhaserBlock::process (juce::AudioBuffer<float>& b) noexcept
{
    const auto sr = currentSpec.sampleRate;
    const auto step = (double) rate.get() / sr;
    const auto middle = std::sqrt (phaserLow * phaserHigh);
    const auto halfSpan = 0.5 * std::log (phaserHigh / phaserLow);
    sweep.setTargetValue (depth.get() / 100.0f);
    resonance.setTargetValue (feedback.get() > 0.5f ? phaserFeedback : 0.0f);

    std::array<float*, 2> data { b.getWritePointer (0), b.getWritePointer (1) };
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const auto triangle = phase < 0.5 ? 4.0 * phase - 1.0 : 3.0 - 4.0 * phase;
        advancePhase (phase, step);
        const auto fc = middle * std::exp (halfSpan * (double) sweep.getNextValue() * triangle);
        const auto g = std::tan (pi * fc / sr);
        const auto G = (float) (g / (1.0 + g));
        const auto a = 2.0f * G - 1.0f; // each zero-delay all-pass puts out a * in + 2 (1 - G) * state
        const auto k = resonance.getNextValue();
        const auto level = 1.0f - 0.3f * k; // the feedback's peaks would otherwise make it louder

        for (size_t ch = 0; ch < 2; ++ch)
        {
            auto& s = states[ch];
            float held = 0;
            for (auto state : s)
                held = a * held + 2.0f * (1.0f - G) * state;

            // Solved for the chain's input, so that the feedback has no extra sample of delay.
            const auto x = data[ch][i];
            auto y = (x + k * held) / (1.0f - k * a * a * a * a);
            for (auto& state : s)
            {
                const auto v = (y - state) * G;
                const auto low = v + state;
                state = low + v;
                y = 2.0f * low - y;
            }
            data[ch][i] = 0.5f * level * (x + y);
        }
    }
}

//==============================================================================
ChorusBlock::ChorusBlock()
    : Block (BlockType::chorus),
      rate (add ("rate", "Rate", 0.3f, 3.5f, 0.8f, "Hz", 1.0f)),
      depth (add ("depth", "Depth", 0.0f, 100.0f, 50.0f, "%")),
      mix (add ("mix", "Mix", 0.0f, 100.0f, 50.0f, "%")) {}

void ChorusBlock::prepare()
{
    const auto sr = currentSpec.sampleRate;
    const auto size = juce::nextPowerOfTwo ((int) ((chorusCentre + chorusSwing) * sr) + 8);
    mask = size - 1;
    position = 0;
    phase = 0;

    // Both of the pedal's filters: unity-gain 3rd order Sallen-Key.
    constexpr double R = 10.0e3, C1 = 3.3e-9, C2 = 8.2e-9, C3 = 470.0e-12;
    const dsputil::AnalogFilter::Polynomial top { 1.0, 0.0, 0.0, 0.0 };
    const dsputil::AnalogFilter::Polynomial bottom { 1.0, R * (C1 + 3.0 * C3), 2.0 * R * R * C3 * (C1 + C2), R * R * R * C1 * C2 * C3 };
    for (size_t ch = 0; ch < 2; ++ch)
    {
        lines[ch].assign ((size_t) size, 0.0f);
        before[ch].design (sr, top, bottom);
        after[ch].design (sr, top, bottom);
        before[ch].reset();
        after[ch].reset();
    }
    start (swing, sr, depth.get() / 100.0f);
    start (blend, sr, mix.get() / 100.0f);
}

void ChorusBlock::wake() noexcept
{
    for (size_t ch = 0; ch < 2; ++ch)
    {
        std::fill (lines[ch].begin(), lines[ch].end(), 0.0f); // a few milliseconds: cheap to clear
        before[ch].reset();
        after[ch].reset();
    }
    swing.setCurrentAndTargetValue (depth.get() / 100.0f);
    blend.setCurrentAndTargetValue (mix.get() / 100.0f);
}

void ChorusBlock::process (juce::AudioBuffer<float>& b) noexcept
{
    const auto sr = currentSpec.sampleRate;
    const auto step = (double) rate.get() / sr;
    swing.setTargetValue (depth.get() / 100.0f);
    blend.setTargetValue (mix.get() / 100.0f);

    // A triangle with its corners rounded off, so that the pitch doesn't jump from sharp to flat.
    constexpr double roundness = 0.98;
    const auto peak = std::asin (roundness);

    std::array<float*, 2> data { b.getWritePointer (0), b.getWritePointer (1) };
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const auto lfo = std::asin (roundness * std::sin (twoPi * phase)) / peak;
        advancePhase (phase, step);
        const auto offset = chorusSwing * (double) swing.getNextValue() * lfo;
        const auto m = blend.getNextValue();

        for (size_t ch = 0; ch < 2; ++ch)
        {
            auto* line = lines[ch].data();
            const auto x = data[ch][i];
            line[position] = (float) before[ch].process (x);

            // The right side sweeps the other way, for width.
            const auto delay = (chorusCentre + (ch == 0 ? offset : -offset)) * sr;
            const auto whole = (int) delay;
            const auto at = [&] (int d) { return line[(position - d) & mask]; };
            const auto read = hermite (at (whole - 1), at (whole), at (whole + 1), at (whole + 2), (float) (delay - whole));
            const auto swept = (float) after[ch].process (read);

            data[ch][i] = (1.0f - m) * x + m * swept;
        }
        position = (position + 1) & mask;
    }
}

//==============================================================================
TremoloBlock::TremoloBlock()
    : Block (BlockType::tremolo),
      rate (add ("rate", "Rate", 0.5f, 15.0f, 5.0f, "Hz", 5.0f)),
      depth (add ("depth", "Depth", 0.0f, 100.0f, 60.0f, "%")),
      shape (add ("shape", "Shape", 0.0f, 100.0f, 0.0f, "%")),
      stereo (addToggle ("stereo", "Stereo", false)) {}

void TremoloBlock::snap() noexcept
{
    speed.setCurrentAndTargetValue (rate.get());
    amount.setCurrentAndTargetValue (depth.get() / 100.0f);
    squareness.setCurrentAndTargetValue (shape.get() / 100.0f);
    width.setCurrentAndTargetValue (stereo.get() > 0.5f ? 1.0f : 0.0f);
}

void TremoloBlock::prepare()
{
    phase = 0;
    for (auto* v : { &speed, &amount, &squareness, &width })
        v->reset (currentSpec.sampleRate, glide);
    snap();
}

void TremoloBlock::wake() noexcept { snap(); }

void TremoloBlock::process (juce::AudioBuffer<float>& b) noexcept
{
    const auto sr = currentSpec.sampleRate;
    speed.setTargetValue (rate.get());
    amount.setTargetValue (depth.get() / 100.0f);
    squareness.setTargetValue (shape.get() / 100.0f);
    width.setTargetValue (stereo.get() > 0.5f ? 1.0f : 0.0f);

    auto *l = b.getWritePointer (0), *r = b.getWritePointer (1);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const auto hz = (double) speed.getNextValue();
        const auto wave = std::cos (twoPi * phase);
        advancePhase (phase, hz / sr);

        // Square: the cosine, much amplified and clipped, with the step's corners rounded.
        const auto clipped = juce::jlimit (-1.0, 1.0, wave / std::sin (pi * tremoloEdge * hz));
        const auto sine = (float) (0.5 + 0.5 * wave);
        const auto square = (float) (0.5 + 0.5 * std::sin (0.5 * pi * clipped));
        const auto left = sine + squareness.getNextValue() * (square - sine); // 1 = loud
        const auto right = left + width.getNextValue() * (1.0f - 2.0f * left); // wide: the opposite phase

        const auto d = amount.getNextValue();
        l[i] *= 1.0f - d * (1.0f - left);
        r[i] *= 1.0f - d * (1.0f - right);
    }
}

//==============================================================================
DelayBlock::DelayBlock()
    : Block (BlockType::delay),
      time (add ("time", "Time", 20.0f, 1000.0f, 350.0f, "ms", 300.0f)),
      note (add ("note", "Note", 0.0f, 8.0f, 0.0f, "")),
      repeat (add ("repeat", "Repeat", 0.0f, 110.0f, 35.0f, "%")),
      mix (add ("mix", "Mix", 0.0f, 100.0f, 35.0f, "%"))
{
    note.choices = noteNames();
}

float DelayBlock::currentMs() const noexcept { return noteMs (note.get(), time.get(), tempo, 1000.0f); }

int DelayBlock::wantedSamples() const noexcept
{
    // The loop's low-pass holds the signal back by 2 / w seconds, which is taken off the line.
    const auto seconds = 0.001 * (double) currentMs() - 2.0 / (twoPi * delayCutoff);
    return juce::jlimit (1, mask, juce::roundToInt (seconds * currentSpec.sampleRate));
}

void DelayBlock::snap() noexcept
{
    tap.snap (wantedSamples());
    valid = 0;
    rumble = {};
    for (auto& f : lowPass)
        f.reset();
    regeneration.setCurrentAndTargetValue (repeat.get() / 100.0f);
    blend.setCurrentAndTargetValue (mix.get() / 100.0f);
}

void DelayBlock::prepare()
{
    const auto sr = currentSpec.sampleRate;
    const auto size = juce::nextPowerOfTwo ((int) sr + 8); // one second and a bit
    mask = size - 1;
    position = 0;

    const auto w = twoPi * delayCutoff;
    for (size_t ch = 0; ch < 2; ++ch)
    {
        lines[ch].assign ((size_t) size, 0.0f);
        lowPass[ch].design (sr, { 1.0, 0.0, 0.0, 0.0 }, { 1.0, 2.0 / w, 2.0 / (w * w), 1.0 / (w * w * w) });
    }
    regeneration.reset (sr, glide);
    blend.reset (sr, glide);
    snap();
}

// Up to a second of line is left as it is: `valid` hides it.
void DelayBlock::wake() noexcept { snap(); }

void DelayBlock::process (juce::AudioBuffer<float>& b) noexcept
{
    const auto sr = currentSpec.sampleRate;
    const auto wanted = wantedSamples();
    const auto fadeStep = (float) (1.0 / (crossfade * sr));
    const auto rumblePole = (float) (1.0 - std::exp (-twoPi * delayRumble / sr));
    regeneration.setTargetValue (repeat.get() / 100.0f);
    blend.setTargetValue (mix.get() / 100.0f);

    std::array<float*, 2> data { b.getWritePointer (0), b.getWritePointer (1) };
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        tap.advance (wanted, fadeStep);
        const auto again = regeneration.getNextValue();
        const auto m = blend.getNextValue();
        const auto dryGain = dryShare (m), wetGain = wetShare (m);

        for (size_t ch = 0; ch < 2; ++ch)
        {
            auto* line = lines[ch].data();
            const auto delayed = tap.read ([&] (int d) { return d <= valid ? line[(position - d) & mask] : 0.0f; });
            auto echo = (float) lowPass[ch].process (delayed);
            rumble[ch] += rumblePole * (echo - rumble[ch]);
            echo = saturate (echo - rumble[ch]); // last, so that no echo can pass the ceiling

            const auto x = data[ch][i];
            line[position] = x + again * echo;
            data[ch][i] = dryGain * x + wetGain * echo;
        }
        position = (position + 1) & mask;
        valid = juce::jmin (valid + 1, mask);
    }
}

//==============================================================================
ReverbBlock::ReverbBlock()
    : Block (BlockType::reverb),
      preDelay (add ("preDelay", "Pre-Delay", 0.0f, 200.0f, 10.0f, "ms")),
      decay (add ("decay", "Decay", 0.3f, 10.0f, 2.0f, "s", 2.0f)),
      tone (add ("tone", "Tone", 1000.0f, 16000.0f, 6000.0f, "Hz", 5000.0f)),
      mix (add ("mix", "Mix", 0.0f, 100.0f, 30.0f, "%")) {}

int ReverbBlock::earlySamples() const noexcept
{
    return juce::jlimit (0, earlyMask, juce::roundToInt (0.001 * (double) preDelay.get() * currentSpec.sampleRate));
}

// The loop passes four decay gains, and has to lose 60 dB in the time on the knob.
float ReverbBlock::decayGain() const noexcept
{
    return (float) juce::jmin (0.9999, std::pow (10.0, -3.0 * plateLoopSeconds / (double) decay.get() / 4.0));
}

float ReverbBlock::pole (double frequency) const noexcept
{
    const auto sr = currentSpec.sampleRate;
    return (float) (1.0 - std::exp (-twoPi * juce::jmin (frequency, 0.49 * sr) / sr));
}

void ReverbBlock::snap() noexcept
{
    for (auto& line : tank)
        std::fill (line.data.begin(), line.data.end(), 0.0f);
    valid = 0; // hides what is left in the pre-delay
    bandwidth = 0;
    damped = {};
    earlyTap.snap (earlySamples());
    feed.setCurrentAndTargetValue (decayGain());
    inputPole.setCurrentAndTargetValue (pole (2.0 * (double) tone.get()));
    dampingPole.setCurrentAndTargetValue (pole ((double) tone.get()));
    blend.setCurrentAndTargetValue (mix.get() / 100.0f);
}

void ReverbBlock::prepare()
{
    const auto sr = currentSpec.sampleRate;
    const auto scale = sr / plateRate;
    const auto excursion = (int) std::ceil (plateExcursion * scale);

    for (size_t i = 0; i < tank.size(); ++i)
    {
        auto& line = tank[i];
        line.length = juce::roundToInt (plateLengths[i] * scale);
        const auto size = juce::nextPowerOfTwo (line.length + excursion + 4);
        line.data.assign ((size_t) size, 0.0f);
        line.mask = size - 1;
        line.position = 0;
    }
    for (size_t i = 0; i < taps.size(); ++i)
        taps[i] = juce::roundToInt (plateTaps[i].offset * scale);

    const auto size = juce::nextPowerOfTwo ((int) (0.2 * sr) + 8);
    early.assign ((size_t) size, 0.0f);
    earlyMask = size - 1;
    earlyPosition = 0;
    phase = 0;

    for (auto* v : { &feed, &inputPole, &dampingPole, &blend })
        v->reset (sr, glide);
    snap();
}

// The tank is small enough to clear here.
void ReverbBlock::wake() noexcept { snap(); }

void ReverbBlock::process (juce::AudioBuffer<float>& b) noexcept
{
    const auto sr = currentSpec.sampleRate;
    const auto wanted = earlySamples();
    const auto fadeStep = (float) (1.0 / (crossfade * sr));
    const auto excursion = plateExcursion * sr / plateRate;
    feed.setTargetValue (decayGain());
    inputPole.setTargetValue (pole (2.0 * (double) tone.get()));
    dampingPole.setTargetValue (pole ((double) tone.get()));
    blend.setTargetValue (mix.get() / 100.0f);

    const auto allPass = [] (Line& line, float x, float g)
    {
        const auto d = line.end();
        const auto v = x - g * d;
        line.push (v);
        return d + g * v;
    };
    // The tank's first all-passes: signs reversed, and their length moves to smear the ringing modes.
    const auto movingAllPass = [] (Line& line, float x, double delay)
    {
        const auto whole = (int) delay;
        const auto d = hermite (line.at (whole - 1), line.at (whole), line.at (whole + 1), line.at (whole + 2), (float) (delay - whole));
        const auto v = x + plateDecayDiffusion1 * d;
        line.push (v);
        return d - plateDecayDiffusion1 * v;
    };

    auto *l = b.getWritePointer (0), *r = b.getWritePointer (1);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const auto gain = feed.getNextValue();
        const auto diffusion2 = juce::jlimit (0.25f, 0.5f, gain + 0.15f);
        const auto inPole = inputPole.getNextValue();
        const auto dampPole = dampingPole.getNextValue();

        early[(size_t) earlyPosition] = 0.5f * (l[i] + r[i]);
        earlyTap.advance (wanted, fadeStep);
        const auto delayed = earlyTap.read ([this] (int d) { return d <= valid ? early[(size_t) ((earlyPosition - d) & earlyMask)] : 0.0f; });
        earlyPosition = (earlyPosition + 1) & earlyMask;
        valid = juce::jmin (valid + 1, earlyMask);

        bandwidth += inPole * (delayed - bandwidth);
        auto x = allPass (tank[in1], bandwidth, plateInputDiffusion1);
        x = allPass (tank[in2], x, plateInputDiffusion1);
        x = allPass (tank[in3], x, plateInputDiffusion2);
        x = allPass (tank[in4], x, plateInputDiffusion2);

        // Each half is fed by the end of the other one.
        const auto endLeft = tank[lastLeft].end(), endRight = tank[lastRight].end();
        const auto angle = twoPi * phase;
        advancePhase (phase, plateModRate / sr);

        const auto half = [&] (int first, float input, double offset, float& damping)
        {
            auto& moving = tank[(size_t) first];
            auto& longDelay = tank[(size_t) first + 1];
            const auto y = movingAllPass (moving, input, moving.length + offset);
            damping += dampPole * (longDelay.end() - damping);
            longDelay.push (y);
            tank[(size_t) first + 3].push (allPass (tank[(size_t) first + 2], gain * damping, diffusion2));
        };
        half (modLeft, x + gain * endRight, excursion * std::sin (angle), damped[0]);
        half (modRight, x + gain * endLeft, excursion * std::cos (angle), damped[1]);

        std::array<float, 2> out {};
        for (size_t t = 0; t < plateTaps.size(); ++t)
            out[t / 7] += plateTaps[t].sign * tank[(size_t) plateTaps[t].line].at (taps[t]);

        const auto m = blend.getNextValue();
        const auto dryGain = dryShare (m), wetGain = wetShare (m) * plateMakeup * 0.6f;
        l[i] = dryGain * l[i] + wetGain * out[0];
        r[i] = dryGain * r[i] + wetGain * out[1];
    }
}

//==============================================================================
FlangerBlock::FlangerBlock()
    : Block (BlockType::flanger),
      rate (add ("rate", "Rate", 0.05f, 10.0f, 0.25f, "Hz", 0.8f)),
      depth (add ("depth", "Depth", 0.0f, 100.0f, 80.0f, "%")),
      manual (add ("manual", "Manual", 0.0f, 100.0f, 50.0f, "%")),
      feedback (add ("feedback", "Feedback", 0.0f, 90.0f, 50.0f, "%")) {}

void FlangerBlock::snap() noexcept
{
    for (size_t ch = 0; ch < 2; ++ch)
    {
        std::fill (lines[ch].begin(), lines[ch].end(), 0.0f); // a few milliseconds: cheap to clear
        lowPass[ch].reset();
    }
    swing.setCurrentAndTargetValue (depth.get() / 100.0f);
    centre.setCurrentAndTargetValue (manual.get() / 100.0f);
    resonance.setCurrentAndTargetValue (feedback.get() / 100.0f);
}

void FlangerBlock::prepare()
{
    const auto sr = currentSpec.sampleRate;
    const auto size = juce::nextPowerOfTwo ((int) (flangerLongest * sr) + 8);
    mask = size - 1;
    position = 0;
    phase = 0;
    constexpr double w = twoPi * flangerCutoff;
    for (size_t ch = 0; ch < 2; ++ch)
    {
        lines[ch].resize ((size_t) size);
        lowPass[ch].design (sr, { 1.0, 0.0, 0.0, 0.0 }, { 1.0, juce::MathConstants<double>::sqrt2 / w, 1.0 / (w * w), 0.0 });
    }
    for (auto* v : { &swing, &centre, &resonance })
        v->reset (sr, glide);
    snap();
}

void FlangerBlock::wake() noexcept { snap(); }

void FlangerBlock::process (juce::AudioBuffer<float>& b) noexcept
{
    const auto sr = currentSpec.sampleRate;
    const auto step = (double) rate.get() / sr;
    const auto held = juce::MathConstants<double>::sqrt2 / (twoPi * flangerCutoff); // by the filter, and taken off the line
    const auto span = std::log (flangerShortest / flangerLongest);
    swing.setTargetValue (depth.get() / 100.0f);
    centre.setTargetValue (manual.get() / 100.0f);
    resonance.setTargetValue (feedback.get() / 100.0f);

    std::array<float*, 2> data { b.getWritePointer (0), b.getWritePointer (1) };
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const auto triangle = phase < 0.5 ? 2.0 * phase : 2.0 - 2.0 * phase;
        advancePhase (phase, step);
        // Without depth the delay stays where Manual puts it, with all of it the sweep covers the whole range.
        // In equal ratios, so that the comb moves evenly to the ear.
        const auto d = (double) swing.getNextValue();
        const auto place = (double) centre.getNextValue() * (1.0 - d) + d * triangle;
        const auto delay = (flangerLongest * std::exp (span * place) - held) * sr;
        const auto whole = (int) delay;
        const auto fraction = (float) (delay - whole);
        const auto k = resonance.getNextValue();
        const auto level = 0.7f - 0.3f * k; // the feedback's peaks would otherwise make it louder

        for (size_t ch = 0; ch < 2; ++ch)
        {
            auto* line = lines[ch].data();
            const auto at = [&] (int n) { return line[(position - n) & mask]; };
            const auto x = data[ch][i];
            const auto echo = (float) lowPass[ch].process (hermite (at (whole - 1), at (whole), at (whole + 1), at (whole + 2), fraction));
            line[position] = 2.0f * std::tanh (0.5f * (x + k * echo)); // the chip's limit
            data[ch][i] = level * (x + echo);
        }
        position = (position + 1) & mask;
    }
}

//==============================================================================
DigitalDelayBlock::DigitalDelayBlock()
    : Block (BlockType::digitalDelay),
      time (add ("time", "Time", 20.0f, 2000.0f, 400.0f, "ms", 400.0f)),
      note (add ("note", "Note", 0.0f, 8.0f, 0.0f, "")),
      repeat (add ("repeat", "Repeat", 0.0f, 100.0f, 35.0f, "%")),
      tone (add ("tone", "Tone", 1000.0f, 16000.0f, 12000.0f, "Hz", 5000.0f)),
      mix (add ("mix", "Mix", 0.0f, 100.0f, 30.0f, "%")),
      pingPong (addToggle ("pingPong", "Ping-Pong", false))
{
    note.choices = noteNames();
}

float DigitalDelayBlock::currentMs() const noexcept { return noteMs (note.get(), time.get(), tempo, 2000.0f); }

int DigitalDelayBlock::wantedSamples() const noexcept
{
    return juce::jlimit (1, mask, juce::roundToInt (0.001 * (double) currentMs() * currentSpec.sampleRate));
}

float DigitalDelayBlock::wantedPole() const noexcept
{
    const auto sr = currentSpec.sampleRate;
    return (float) (1.0 - std::exp (-twoPi * juce::jmin ((double) tone.get(), 0.49 * sr) / sr));
}

void DigitalDelayBlock::snap() noexcept
{
    tap.snap (wantedSamples());
    valid = 0;
    darkened = {};
    regeneration.setCurrentAndTargetValue (repeat.get() / 100.0f);
    blend.setCurrentAndTargetValue (mix.get() / 100.0f);
    pole.setCurrentAndTargetValue (wantedPole());
    crossing.setCurrentAndTargetValue (pingPong.get() > 0.5f ? 1.0f : 0.0f);
}

void DigitalDelayBlock::prepare()
{
    const auto sr = currentSpec.sampleRate;
    const auto size = juce::nextPowerOfTwo ((int) (2 * sr) + 8);
    mask = size - 1;
    position = 0;
    for (auto& line : lines)
        line.assign ((size_t) size, 0.0f);
    for (auto* v : { &regeneration, &blend, &pole, &crossing })
        v->reset (sr, glide);
    snap();
}

void DigitalDelayBlock::wake() noexcept { snap(); }

void DigitalDelayBlock::process (juce::AudioBuffer<float>& b) noexcept
{
    const auto wanted = wantedSamples();
    const auto fadeStep = (float) (1.0 / (crossfade * currentSpec.sampleRate));
    regeneration.setTargetValue (repeat.get() / 100.0f);
    blend.setTargetValue (mix.get() / 100.0f);
    pole.setTargetValue (wantedPole());
    crossing.setTargetValue (pingPong.get() > 0.5f ? 1.0f : 0.0f);

    // Untouched up to 1, and never above 2: at 100 % what is played keeps adding up
    const auto limit = [] (float x) { const auto m = std::abs (x); return m <= 1.0f ? x : std::copysign (1.0f + std::tanh (m - 1.0f), x); };

    auto *l = b.getWritePointer (0), *r = b.getWritePointer (1);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        tap.advance (wanted, fadeStep);
        const auto again = regeneration.getNextValue(), p = pole.getNextValue(), across = crossing.getNextValue();
        const auto m = blend.getNextValue();
        const auto dryGain = dryShare (m), wetGain = wetShare (m);
        for (size_t ch = 0; ch < 2; ++ch)
        {
            const auto* line = lines[ch].data();
            darkened[ch] += p * (tap.read ([&] (int d) { return d <= valid ? line[(position - d) & mask] : 0.0f; }) - darkened[ch]);
        }
        // From side to side: both inputs go in on the left, and each side feeds the other
        const auto left = darkened[0], right = darkened[1], both = 0.5f * (l[i] + r[i]);
        lines[0][(size_t) position] = limit (l[i] + across * (both - l[i]) + again * (left + across * (right - left)));
        lines[1][(size_t) position] = limit ((1.0f - across) * r[i] + again * (right + across * (left - right)));
        l[i] = dryGain * l[i] + wetGain * left;
        r[i] = dryGain * r[i] + wetGain * right;
        position = (position + 1) & mask;
        valid = juce::jmin (valid + 1, mask);
    }
}
