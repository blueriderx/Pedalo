#include "Pedals.h"

using juce::Decibels;

// Where the part values come from:
//   Tube Screamer, RAT, Dyna Comp  LTspice schematics by cushychicken (github.com/Cushychicken/ltspice-guitar-pedals)
//   TS tone stage                  the same, and Yeh, Abel, Smith: "Simplified, physically-informed models...", DAFx-07
//   Big Muff                       J.L.: "A case study: re-engineering the Big Muff", guitarscience.net
//   Fuzz Face                      the parts list at guitarpcb.com/fuzz-face-analysis
//   Studio Compressor              Giannoulis, Massberg, Reiss: "Digital Dynamic Range Compressor Design", J. Audio Eng. Soc. 60(6), 2012
//   High-Gain Drive                no source: its stages, filters and gains are our choice
//   Cry Baby                       J. O. Smith's fit to a circuit simulation (crybaby in the Faust libraries, STK licence)

namespace
{
constexpr double thermal = 0.02585; // V

/** An audio-taper pot: a tenth of its resistance at noon. */
double audioTaper (double x) noexcept { return (std::pow (81.0, x) - 1) / 80; }

/** Two silicon diodes back to back (1N914/1N4148) next to a conductance g, fed with a current: the voltage across them.

    Solves g v + 2 Is sinh (v / nVt) = i. Each half of the sum alone would need at least the voltage we look for,
    so the smaller of the two is above it, and from there Newton's method comes down without overshooting. */
constexpr double twoIs = 2 * 2.52e-9, nVt = 1.752 * thermal;
double diodePair (double g, double i) noexcept
{
    const auto wanted = std::abs (i);
    auto v = juce::jmin (wanted / g, nVt * std::asinh (wanted / twoIs));
    for (int k = 0; k < 8; ++k)
    {
        const auto e = std::exp (v / nVt), inverse = 1 / e;
        const auto change = (g * v + twoIs * 0.5 * (e - inverse) - wanted) / (g + twoIs / nVt * 0.5 * (e + inverse));
        v -= change;
        if (std::abs (change) < 1e-7)
            break;
    }
    return i < 0 ? -v : v;
}

/** The mean of a curve while its input goes from one value to the next in a straight line: the integral's difference over the
    distance. Sampling the curve itself instead would misplace every steep edge by up to a sample, which is heard as aliasing. */
double meanBetween (double from, double to, double integralFrom, double integralTo, double middle) noexcept
{
    return std::abs (to - from) < 1e-5 ? middle : (integralTo - integralFrom) / (to - from);
}

void applyGain (juce::AudioBuffer<float>& b, juce::SmoothedValue<float>& g) noexcept
{
    auto *l = b.getWritePointer (0), *r = b.getWritePointer (1);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const auto v = g.getNextValue();
        l[i] *= v;
        r[i] *= v;
    }
}
}

//==============================================================================
CompressorBlock::CompressorBlock()
    : Block (BlockType::compressor),
      sustain (add ("sustain", "Sustain", 0, 10, 5, "")),
      level (add ("level", "Level", -24, 24, 0, "dB")) {}

void CompressorBlock::prepare()
{
    control = 1;
    gainDb = 0;
    fullGain.reset (currentSpec.sampleRate, 0.02);
    outGain.reset (currentSpec.sampleRate, 0.02);
    fullGain.setCurrentAndTargetValue (Decibels::decibelsToGain (6 + 3.4f * sustain.get()));
    outGain.setCurrentAndTargetValue (Decibels::decibelsToGain (level.get()));
}

void CompressorBlock::process (juce::AudioBuffer<float>& b) noexcept
{
    // The output is rectified; whatever exceeds a transistor's threshold drains the 10 uF capacitor that sets
    // the amplifier's gain, and 150 k fill it up again. So it is the output that is held constant.
    // The gain range, the threshold and the speed of the drain are chosen by ear, not taken from the circuit.
    constexpr float threshold = 0.12f;
    const auto refill = 1.0f - std::exp (-1.0f / (150e3f * 10e-6f * (float) currentSpec.sampleRate));
    const auto drain = 1.0f / (0.004f * (float) currentSpec.sampleRate * threshold);

    fullGain.setTargetValue (Decibels::decibelsToGain (6 + 3.4f * sustain.get()));
    outGain.setTargetValue (Decibels::decibelsToGain (level.get()));
    auto *l = b.getWritePointer (0), *r = b.getWritePointer (1);
    auto gain = 1.0f;
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        gain = control * fullGain.getNextValue();
        l[i] = std::tanh (l[i] * gain); // until the capacitor has caught up, the amplifier runs out of current
        r[i] = std::tanh (r[i] * gain);
        const auto over = juce::jmax (std::abs (l[i]), std::abs (r[i])) - threshold;
        control += (1.0f - control) * refill;
        if (over > 0)
            control /= 1.0f + over * drain;
    }
    applyGain (b, outGain);
    gainDb.store (Decibels::gainToDecibels (gain), std::memory_order_relaxed);
}

//==============================================================================
StudioCompressorBlock::StudioCompressorBlock()
    : Block (BlockType::studioCompressor),
      threshold (add ("threshold", "Threshold", -60, 0, -30, "dB")),
      ratio (add ("ratio", "Ratio", 1, 20, 4, ": 1", 4)),
      attack (add ("attack", "Attack", 0.1f, 100, 10, "ms", 10)),
      release (add ("release", "Release", 20, 1000, 150, "ms", 150)),
      blend (add ("blend", "Blend", 0, 100, 100, "%")),
      level (add ("level", "Level", -24, 24, 0, "dB")) {}

void StudioCompressorBlock::prepare()
{
    held = reduction = 0;
    gainDb = 0;
    wetness.reset (currentSpec.sampleRate, 0.02);
    outGain.reset (currentSpec.sampleRate, 0.02);
    wetness.setCurrentAndTargetValue (blend.get() / 100);
    outGain.setCurrentAndTargetValue (Decibels::decibelsToGain (level.get()));
}

void StudioCompressorBlock::process (juce::AudioBuffer<float>& b) noexcept
{
    // The paper's log-domain design: a curve with a soft knee gives the wanted reduction, and that is smoothed
    // by a decoupled peak detector, so that the attack starts from where the release has got to.
    constexpr float knee = 6;
    const auto sr = (float) currentSpec.sampleRate;
    const auto up = std::exp (-1000.0f / (attack.get() * sr)), down = std::exp (-1000.0f / (release.get() * sr));
    const auto slope = 1 - 1 / ratio.get(), from = threshold.get();
    wetness.setTargetValue (blend.get() / 100);
    outGain.setTargetValue (Decibels::decibelsToGain (level.get()));

    auto *l = b.getWritePointer (0), *r = b.getWritePointer (1);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const auto over = Decibels::gainToDecibels (juce::jmax (std::abs (l[i]), std::abs (r[i])), -120.0f) - from;
        const auto wanted = over <= -knee / 2 ? 0.0f
                          : over < knee / 2 ? slope * juce::square (over + knee / 2) / (2 * knee)
                          : slope * over;
        held = juce::jmax (wanted, down * held);
        reduction = up * reduction + (1 - up) * held;
        const auto w = wetness.getNextValue();
        const auto gain = 1 - w + w * std::exp (-0.115129255f * reduction);
        l[i] *= gain;
        r[i] *= gain;
    }
    applyGain (b, outGain);
    gainDb.store (-reduction, std::memory_order_relaxed);
}

//==============================================================================
WahBlock::WahBlock()
    : Block (BlockType::wah),
      position (add ("position", "Position", 0, 100, 10, "%")),
      automatic (add ("auto", "Auto", 0, 100, 60, "%")),
      level (add ("level", "Level", -24, 24, 0, "dB")) {}

void WahBlock::prepare()
{
    envelope = 0;
    pedal = position.get() / 100;
    s1 = s2 = {};
    outGain.reset (currentSpec.sampleRate, 0.02);
    outGain.setCurrentAndTargetValue (Decibels::decibelsToGain (level.get()));
}

void WahBlock::process (juce::AudioBuffer<float>& b) noexcept
{
    const auto sr = (float) currentSpec.sampleRate;
    const auto rise = 1.0f - std::exp (-1.0f / (0.005f * sr)), fall = 1.0f - std::exp (-1.0f / (0.12f * sr));
    const auto total = b.getNumSamples();
    auto *left = b.getWritePointer (0), *right = b.getWritePointer (1);

    for (int start = 0; start < total; start += 16)
    {
        const auto n = juce::jmin (16, total - start);
        for (int i = start; i < start + n; ++i)
        {
            const auto x = juce::jmax (std::abs (left[i]), std::abs (right[i]));
            envelope += (x - envelope) * (x > envelope ? rise : fall);
        }
        // From -50 dB (nothing) to -10 dB (all the way), as strings are heard on a dB scale
        const auto hit = juce::jlimit (0.0f, 1.0f, (Decibels::gainToDecibels (envelope) + 50) / 40);
        const auto target = juce::jlimit (0.0f, 1.0f, position.get() / 100 + hit * automatic.get() / 100);
        pedal += (target - pedal) * (1.0f - std::exp (-(float) n / (0.008f * sr)));

        const auto q = std::pow (2.0f, 2 * (1 - pedal) + 1);
        const auto freq = juce::jmin (450.0f * std::pow (2.0f, 2.3f * pedal), sr * 0.45f);
        // The original is H(z) = g (1 - 1/z) / (1 - 2 R cos (w) / z + R^2 / z^2) at 44.1 kHz, which peaks at about g Q 44100 / (2 pi f).
        const auto peak = 0.1f * std::pow (4.0f, pedal) * q * 44100.0f / (juce::MathConstants<float>::twoPi * freq);

        // Zavalishin's state variable filter: stays well-behaved while it is being swept
        const auto g = std::tan (juce::MathConstants<float>::pi * freq / sr), k = 1 / q;
        const auto a1 = 1 / (1 + g * (g + k)), a2 = g * a1, a3 = g * a2;
        for (size_t ch = 0; ch < 2; ++ch)
        {
            auto* x = ch == 0 ? left : right;
            for (int i = start; i < start + n; ++i)
            {
                const auto v3 = x[i] - s2[ch];
                const auto band = a1 * s1[ch] + a2 * v3, low = s2[ch] + a2 * s1[ch] + a3 * v3;
                s1[ch] = 2 * band - s1[ch];
                s2[ch] = 2 * low - s2[ch];
                x[i] = band * k * peak;
            }
        }
    }
    outGain.setTargetValue (Decibels::decibelsToGain (level.get()));
    applyGain (b, outGain);
}

//==============================================================================
void DriveBlock::prepare()
{
    const auto sr = currentSpec.sampleRate;
    const auto doublings = sr < 50000 ? 2 : sr < 100000 ? 1 : 0;
    oversampling = std::make_unique<juce::dsp::Oversampling<float>> (1, doublings, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true);
    oversampling->initProcessing ((size_t) currentSpec.maxBlock);
    latency = juce::roundToInt (oversampling->getLatencyInSamples());

    a = first->get() / 10;
    b = second != nullptr ? second->get() / 10 : 0;
    reset (sr * (1 << doublings));
    turn (a, b);
    outGain.reset (sr, 0.02);
    outGain.setCurrentAndTargetValue (makeup * Decibels::decibelsToGain (level->get()));
}

void DriveBlock::process (juce::AudioBuffer<float>& buffer) noexcept
{
    const auto total = buffer.getNumSamples();
    auto *l = buffer.getWritePointer (0), *r = buffer.getWritePointer (1);
    for (int i = 0; i < total; ++i)
        l[i] = 0.5f * (l[i] + r[i]);

    juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), 1, (size_t) total);
    const auto up = oversampling->processSamplesUp (block);
    auto* x = up.getChannelPointer (0);
    const auto ratio = (int) up.getNumSamples() / total;

    const auto wantedA = first->get() / 10, wantedB = second != nullptr ? second->get() / 10 : 0.0f;
    for (int start = 0; start < total; start += 8) // knobs glide in small steps
    {
        const auto n = juce::jmin (8, total - start);
        if (a != wantedA || b != wantedB)
        {
            const auto k = 1.0f - std::exp (-(float) n / (0.015f * (float) currentSpec.sampleRate));
            const auto glide = [k] (float& now, float to) { now += (to - now) * k; if (std::abs (to - now) < 0.0005f) now = to; };
            glide (a, wantedA);
            glide (b, wantedB);
            turn (a, b);
        }
        drive (x + start * ratio, n * ratio);
    }
    oversampling->processSamplesDown (block);

    outGain.setTargetValue (makeup * Decibels::decibelsToGain (level->get()));
    for (int i = 0; i < total; ++i)
        l[i] = r[i] = l[i] * outGain.getNextValue();
}

//==============================================================================
OverdriveBlock::OverdriveBlock() : DriveBlock (BlockType::overdrive)
{
    first = &add ("drive", "Drive", 0, 10, 4, "");
    second = &add ("tone", "Tone", 0, 10, 5, "");
    level = &add ("level", "Level", -24, 24, 0, "dB");
    makeup = 0.4f;
}

void OverdriveBlock::reset (double rate)
{
    step = 1 / rate;
    legCap = clipped = 0;
    toneStage.reset();
}

void OverdriveBlock::turn (float driveKnob, float toneKnob) noexcept
{
    feedback = 51e3 + 500e3 * audioTaper (driveKnob);

    // Tone stage: 1 k into 220 nF and 10 k, then an op-amp with 1 k of feedback. The 20 k pot joins its two inputs,
    // and its wiper goes to ground through 220 ohms and 220 nF: treble is lost on one side, amplified on the other.
    constexpr double rs = 1e3, ri = 10e3, cs = 0.22e-6, rf = 1e3, rz = 220, cz = 0.22e-6, pot = 20e3;
    const auto right = juce::jlimit (1.0, pot - 1, pot * (1 - toneKnob)), left = pot - right;
    const auto g = 1 / left + 1 / right, y = 1 / rs + 1 / ri, e = cz * (1 + g * rz);
    toneStage.design (1 / step, { g / rs, (e + cz * rf / right) / rs, 0, 0 },
                      { y * g, y * e + cs * g + cz / left, cs * e, 0 });
}

void OverdriveBlock::drive (float* x, int n) noexcept
{
    // The op-amp keeps its inverting input at the input voltage, so 4.7 k and 47 nF to ground draw a current that has
    // to come through the feedback: the drive pot, 51 pF and the diodes. The clean signal stays underneath.
    constexpr double leg = 4.7e3, legC = 0.047e-6, feedbackC = 51e-12;
    const auto g = 1 / feedback + feedbackC / step;
    for (int i = 0; i < n; ++i)
    {
        const auto in = (double) x[i];
        const auto current = (in - legCap) / (leg + step / legC);
        legCap += current * step / legC;
        clipped = diodePair (g, current + clipped * feedbackC / step);
        x[i] = (float) toneStage.process (in + clipped);
    }
}

//==============================================================================
DistortionBlock::DistortionBlock() : DriveBlock (BlockType::distortion)
{
    first = &add ("distortion", "Distortion", 0, 10, 5, "");
    second = &add ("filter", "Filter", 0, 10, 3, "");
    level = &add ("level", "Level", -24, 24, 0, "dB");
    makeup = 0.2f;
}

void DistortionBlock::reset (double rate)
{
    step = 1 / rate;
    cap47 = cap560 = amplified = target = opamp = coupling = beforeDiodes = filtered = gateCap = outputCap = 0;
}

void DistortionBlock::turn (float distortion, float filter) noexcept
{
    feedback = 1 + 100e3 * audioTaper (distortion);
    // The LM308 with 30 pF slews at 0.3 V/us; for a bipolar input pair that means a gain-bandwidth product of
    // slew rate / (4 pi Vt), about 0.9 MHz. At full gain only the lowest few hundred Hz get all of it.
    const auto gain = 1 + feedback * (1 / 47.0 + 1 / 560.0);
    const auto bandwidth = 0.3e6 / (2 * thermal) / gain; // rad/s
    follow = 1 - std::exp (-bandwidth * step);
    darkness = 1 - std::exp (-step / ((1.5e3 + 100e3 * audioTaper (filter)) * 3.3e-9));
}

void DistortionBlock::drive (float* x, int n) noexcept
{
    constexpr double feedbackC = 100e-12, couplingC = 4.7e-6, series = 1e3;
    const auto slew = 0.3e6 * step;
    const auto g = 1 / feedback + feedbackC / step;
    const auto into = series + step / couplingC;
    constexpr double leak = 1e-6;
    const auto gateStep = step / (22e-9 * 1e6), outputStep = step / (1e-6 * 100e3);

    const auto slewIntegral = [slew] (double v) { const auto m = std::abs (v); return m <= slew ? 0.5 * m * m : slew * (m - 0.5 * slew); };
    // With v across the diodes the source is at u = v + into (leak v + I (v)); this is the integral of v over u.
    const auto diodeIntegral = [into] (double v)
    {
        const auto e = std::exp (std::abs (v) / nVt), sinh = 0.5 * (e - 1 / e), cosh = 0.5 * (e + 1 / e);
        return 0.5 * v * v * (1 + into * leak) + into * twoIs * (std::abs (v) * sinh - nVt * (cosh - 1));
    };

    for (int i = 0; i < n; ++i)
    {
        const auto in = (double) x[i];
        const auto i47 = (in - cap47) / (47 + step / 2.2e-6), i560 = (in - cap560) / (560 + step / 4.7e-6);
        cap47 += i47 * step / 2.2e-6;
        cap560 += i560 * step / 4.7e-6;
        amplified = (i47 + i560 + amplified * feedbackC / step) / g;

        // The op-amp heads for its target, no faster than it can slew, until it meets the supply: 9 V, biased to the middle
        const auto from = (target - opamp) * follow;
        target = in + amplified;
        const auto to = (target - opamp) * follow;
        opamp += meanBetween (from, to, slewIntegral (from), slewIntegral (to), juce::jlimit (-slew, slew, 0.5 * (from + to)));
        opamp = juce::jlimit (-4.0, 4.0, opamp);

        const auto u0 = beforeDiodes, u1 = opamp - coupling;
        const auto v0 = diodePair (1 / into + leak, u0 / into), v1 = diodePair (1 / into + leak, u1 / into);
        const auto clipped = meanBetween (u0, u1, diodeIntegral (v0), diodeIntegral (v1), 0.5 * (v0 + v1));
        coupling += (u1 - v1) / into * step / couplingC;
        beforeDiodes = opamp - coupling;
        filtered += (clipped - filtered) * darkness;

        // 22 nF into the output transistor's 1 M, 1 uF into the 100 k volume pot: they keep what the clipping leaves on the 4.7 uF inside
        const auto gate = filtered - gateCap;
        gateCap += gate * gateStep;
        const auto out = gate - outputCap;
        outputCap += out * outputStep;
        x[i] = (float) out;
    }
}

//==============================================================================
SustainerBlock::SustainerBlock() : DriveBlock (BlockType::sustainer)
{
    first = &add ("sustain", "Sustain", 0, 10, 6, "");
    second = &add ("tone", "Tone", 0, 10, 5, "");
    level = &add ("level", "Level", -24, 24, 0, "dB");
    makeup = 0.6f;
}

void SustainerBlock::reset (double rate)
{
    step = 1 / rate;
    stages = {};
    toneStage.reset();
}

void SustainerBlock::turn (float sustainKnob, float toneKnob) noexcept
{
    sustain = 0.01 + 0.99 * audioTaper (sustainKnob);

    // 27 k into 10 nF on one side, 4.7 nF into 27 k on the other, and a pot from one to the other
    constexpr double r = 27e3, lowC = 10e-9, highC = 4.7e-9, p = 1 / 500e3;
    const double t = toneKnob;
    // Nodes: low (1/r + s lowC + p) - high p = in / r;  high (1/r + s highC + p) - low p = in s highC
    const auto q = 1 / r + p;
    toneStage.design (1 / step,
                      { (1 - t) * q / r + t * p / r, (1 - t) * (highC / r + p * highC) + t * q * highC, t * lowC * highC, 0 },
                      { q * q - p * p, q * (lowC + highC), lowC * highC, 0 });
}

double SustainerBlock::run (Stage& s, double in, double sourceR, double loadR, bool diodes) const noexcept
{
    // One transistor with 470 k and 470 pF from collector to base. About 0.1 mA flows through 47 k, and 100 ohms at
    // the emitter; its gain without the feedback is what is left of 47 k next to the load.
    constexpr double gm = 0.1e-3 / thermal, feedbackR = 470e3, feedbackC = 470e-12, couplingC = 1e-6, baseR = 58e3;
    const auto open = gm / (1 + gm * 100) / (1 / 47e3 + 1 / loadR);
    const auto into = sourceR + step / couplingC;
    const auto shunt = (1 / into + 1 / baseR) / (1 + open);

    // v is the voltage from base to collector; the base itself moves by v / (1 + open).
    const auto g = shunt + 1 / feedbackR + feedbackC / step;
    const auto current = (in - s.coupling) / into + s.across * feedbackC / step;
    s.across = diodes ? diodePair (g, current) : current / g;
    s.coupling += (in - s.coupling - s.across / (1 + open)) / into * step / couplingC;
    const auto out = -s.across * open / (1 + open);
    return diodes ? out : 4 * std::tanh (out / 4); // the battery's limit
}

void SustainerBlock::drive (float* x, int n) noexcept
{
    for (int i = 0; i < n; ++i)
    {
        auto v = run (stages[0], x[i], 39e3, 100e3, false) * sustain;
        v = run (stages[1], v, 10e3, 10e3, true);
        v = run (stages[2], v, 10e3, 27e3, true);
        x[i] = (float) toneStage.process (v);
    }
}

//==============================================================================
FuzzBlock::FuzzBlock() : DriveBlock (BlockType::fuzz)
{
    first = &add ("fuzz", "Fuzz", 0, 10, 8, "");
    level = &add ("level", "Level", -24, 24, 0, "dB");
    makeup = 0.5f;
}

void FuzzBlock::reset (double rate)
{
    nodes = { 0.6, 1.2, 0.6, 4.5 };
    inputCap = 0.6;
    emitterCap = 0.6;
    fuzz = first->get() / 10;
    step = 0.05; // huge steps first: the capacitors settle at the bias point
    for (int i = 0; i < 400; ++i)
        solve (0, true);
    lastIn = 0;
    lastOut = (9 - nodes[3]) * 470.0 / (470 + 8.2e3);
    outputCap = 9 - nodes[3];
    outputCap *= 470.0 / (470 + 8.2e3);
    step = 1 / rate;
}

void FuzzBlock::turn (float knob, float) noexcept { fuzz = knob; }

double FuzzBlock::solve (double in, bool charge) noexcept
{
    // Input - 10 k (a pickup) - 2.2 uF - base 1. Collector 1 - 33 k - 9 V, and straight into base 2.
    // Emitter 2 - 1 k pot - ground, its wiper to ground through 20 uF; 100 k from emitter 2 back to base 1.
    // Collector 2 - 8.2 k - 470 - 9 V, the output between the two.
    constexpr double supply = 9, pickup = 10e3, inC = 2.2e-6, r1 = 33e3, r2 = 8.2e3 + 470, back = 1 / 100e3, emitterC = 20e-6, pot = 1e3;
    const auto gIn = 1 / (pickup + step / inC);
    const auto upper = 1 / juce::jmax (1.0, pot * (1 - fuzz)), lower = 1 / juce::jmax (1.0, pot * fuzz), gCap = emitterC / step;
    const auto wiper = upper + lower + gCap;
    const auto gEmitter = upper * (lower + gCap) / wiper, iEmitter = upper * gCap * emitterCap / wiper; // seen from emitter 2

    struct Junction { double current, slope; };
    const auto junction = [] (double v) -> Junction
    {
        constexpr double is = 1e-14;
        const auto x = v / thermal;
        const auto e = std::exp (juce::jmin (x, 34.0));
        return x > 34 ? Junction { is * e * (x - 33), is * e / thermal } : Junction { is * (e - 1), is * e / thermal + 1e-12 };
    };
    constexpr double bf = 1.0 / 200, br = 1.0 / 4; // 1 / current gain, forwards and backwards

    auto [b1, c1, e2, c2] = nodes;
    for (int k = 0; k < 40; ++k) // a handful, except across a jump
    {
        // Ebers-Moll for both transistors
        const auto f1 = junction (b1), v1 = junction (b1 - c1), f2 = junction (c1 - e2), v2 = junction (c1 - c2);
        const auto ib1 = f1.current * bf + v1.current * br, ic1 = f1.current - v1.current * (1 + br);
        const auto ib2 = f2.current * bf + v2.current * br, ic2 = f2.current - v2.current * (1 + br);

        // Currents leaving each node, and how they change with every voltage
        double m[4][5] {
            { gIn + back + f1.slope * bf + v1.slope * br, -v1.slope * br, -back, 0, (b1 - in - inputCap) * gIn + (b1 - e2) * back + ib1 },
            { f1.slope - v1.slope * (1 + br), 1 / r1 + v1.slope * (1 + br) + f2.slope * bf + v2.slope * br, -f2.slope * bf, -v2.slope * br, (c1 - supply) / r1 + ic1 + ib2 },
            { -back, -(f2.slope * (1 + bf) - v2.slope), gEmitter + back + f2.slope * (1 + bf), -v2.slope, e2 * gEmitter - iEmitter + (e2 - b1) * back - ib2 - ic2 },
            { 0, f2.slope - v2.slope * (1 + br), -f2.slope, 1 / r2 + v2.slope * (1 + br), (c2 - supply) / r2 + ic2 } };

        for (int p = 0; p < 4; ++p) // elimination with partial pivoting
        {
            auto best = p;
            for (int row = p + 1; row < 4; ++row)
                if (std::abs (m[row][p]) > std::abs (m[best][p]))
                    best = row;
            if (best != p)
                std::swap_ranges (m[p], m[p] + 5, m[best]);
            for (int row = p + 1; row < 4; ++row)
            {
                const auto factor = m[row][p] / m[p][p];
                for (int col = p; col < 5; ++col)
                    m[row][col] -= factor * m[p][col];
            }
        }
        double d[4];
        for (int p = 4; --p >= 0;)
        {
            d[p] = m[p][4];
            for (int col = p + 1; col < 4; ++col)
                d[p] -= m[p][col] * d[col];
            d[p] /= m[p][p];
        }

        // Junctions are exponential, so big steps are taken in small ones
        const auto largest = juce::jmax (std::abs (d[0]), std::abs (d[1]), std::abs (d[2]), std::abs (d[3]) * 0.1);
        const auto scale = largest > 0.1 ? 0.1 / largest : 1.0;
        b1 -= scale * d[0];
        c1 -= scale * d[1];
        e2 -= scale * d[2];
        c2 -= scale * d[3];
        if (largest < 1e-6)
            break;
    }
    nodes = { b1, c1, e2, c2 };
    if (charge)
    {
        // The input capacitor carries the difference between base 1 and the input.
        inputCap += (b1 - in - inputCap) * gIn * step / inC;
        emitterCap = (upper * e2 + gCap * emitterCap) / wiper;
    }
    return (supply - c2) * 470 / r2;
}

// As in the distortion, what counts is the mean between two samples. The transistors have no integral to look up, so the
// stretch is halved around a jump until the pieces are small. The capacitors hardly move in that time.
double FuzzBlock::mean (double from, double outFrom, double to, double outTo, int depth) noexcept
{
    if (depth == 0 || std::abs (outTo - outFrom) < 0.05) // of the 0.5 V there are
        return 0.5 * (outFrom + outTo);
    const auto middle = 0.5 * (from + to), out = solve (middle, false);
    return 0.5 * (mean (from, outFrom, middle, out, depth - 1) + mean (middle, out, to, outTo, depth - 1));
}

void FuzzBlock::drive (float* x, int n) noexcept
{
    const auto k = 1 - std::exp (-step / (0.01e-6 * 500e3)); // 10 nF into the volume pot
    for (int i = 0; i < n; ++i)
    {
        const auto in = (double) x[i];
        auto now = solve (in, false);
        const auto out = mean (lastIn, lastOut, in, now, 7);
        now = solve (in, true);
        lastIn = in;
        lastOut = now;
        outputCap += (out - outputCap) * k;
        x[i] = (float) (outputCap - out); // a drop below 9 V, so upside down
    }
}

//==============================================================================
HighGainBlock::HighGainBlock() : DriveBlock (BlockType::highGain)
{
    first = &add ("gain", "Gain", 0, 10, 6, "");
    second = &add ("tight", "Tight", 0, 10, 5, "");
    bass = &add ("bass", "Bass", 0, 10, 5, "");
    mid = &add ("mid", "Mid", 0, 10, 5, "");
    treble = &add ("treble", "Treble", 0, 10, 5, "");
    level = &add ("level", "Level", -24, 24, 0, "dB");
    makeup = 0.13f;
}

void HighGainBlock::prepare()
{
    DriveBlock::prepare();
    tone = { 2.4f * (bass->get() - 5), 2.4f * (mid->get() - 5), 2.4f * (treble->get() - 5) };
    for (auto& f : bands)
        f.reset();
    designTone();
}

void HighGainBlock::designTone() noexcept
{
    const auto sr = currentSpec.sampleRate;
    bands[0].shelf (sr, 130, tone[0], false);
    bands[1].peak (sr, 750, 0.7, tone[1]);
    bands[2].shelf (sr, 2800, tone[2], true);
}

void HighGainBlock::process (juce::AudioBuffer<float>& b) noexcept
{
    DriveBlock::process (b);
    const std::array<float, 3> wanted { 2.4f * (bass->get() - 5), 2.4f * (mid->get() - 5), 2.4f * (treble->get() - 5) }; // 12 dB either way
    auto* x = b.getWritePointer (0);
    const auto total = b.getNumSamples();
    for (int start = 0; start < total; start += 8)
    {
        const auto n = juce::jmin (8, total - start);
        if (tone != wanted)
        {
            const auto k = 1.0f - std::exp (-(float) n / (0.015f * (float) currentSpec.sampleRate));
            for (size_t i = 0; i < 3; ++i)
            {
                tone[i] += (wanted[i] - tone[i]) * k;
                if (std::abs (wanted[i] - tone[i]) < 0.005f)
                    tone[i] = wanted[i];
            }
            designTone();
        }
        for (auto& f : bands)
            f.process (x + start, n, 0);
    }
    b.copyFrom (1, 0, b, 0, 0, total);
}

void HighGainBlock::reset (double rate)
{
    step = 1 / rate;
    last = low = blocked = {};
    last[0] = 0.25; // the first stage's resting point
    low[0] = blocked[0] = std::tanh (0.25);
    inputCap = 0;
    // What a speaker would not play anyway, second order at 6.5 kHz
    constexpr double w = 2 * juce::MathConstants<double>::pi * 6500;
    fizz.design (rate, { 1, 0, 0, 0 }, { 1, juce::MathConstants<double>::sqrt2 / w, 1 / (w * w), 0 });
    fizz.reset();
}

void HighGainBlock::turn (float gainKnob, float tightKnob) noexcept
{
    gain1 = 2 * std::pow (30.0, (double) gainKnob); // 6 to 36 dB
    gain2 = 2 * std::pow (15.0, (double) gainKnob); // 6 to 30 dB
    tight = 1 - std::exp (-2 * juce::MathConstants<double>::pi * 40 * std::pow (12.0, (double) tightKnob) * step); // 40 to 480 Hz
}

void HighGainBlock::drive (float* x, int n) noexcept
{
    const auto smooth = 1 - std::exp (-2 * juce::MathConstants<double>::pi * 7000 * step), block = 1 - std::exp (-2 * juce::MathConstants<double>::pi * 60 * step);
    // tanh, as the mean over the way from the last sample; its integral is ln cosh, written so that it can't overflow
    const auto integral = [] (double v) { const auto m = std::abs (v); return m + std::log1p (std::exp (-2 * m)); };
    const auto stage = [&] (size_t i, double v)
    {
        const auto before = std::exchange (last[i], v);
        const auto out = meanBetween (before, v, integral (before), integral (v), std::tanh (0.5 * (before + v)));
        low[i] += (out - low[i]) * smooth;
        blocked[i] += (low[i] - blocked[i]) * block; // takes out what the lopsided first stage leaves in the middle
        return low[i] - blocked[i];
    };
    for (int i = 0; i < n; ++i)
    {
        inputCap += (x[i] - inputCap) * tight;
        auto v = stage (0, gain1 * (x[i] - inputCap) + 0.25);
        v = stage (1, gain2 * v);
        v = stage (2, 3 * v);
        x[i] = (float) fizz.process (v);
    }
}
