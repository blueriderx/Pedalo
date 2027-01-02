// Black-box tests of the effect blocks, written from the contract (build/effects-spec.md) and from the
// circuits they are modelled on, not from their implementation. 1.0 in the signal is 1 V at the pedal.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include "session/Session.h"
#include "Harness.h"

namespace
{
constexpr double twoPi = juce::MathConstants<double>::twoPi;
using Cplx = std::complex<double>;
using Signal = std::vector<float>;
using Settings = std::vector<std::pair<const char*, float>>;

//============================================================================== the contract's table
struct Spec { const char* id; float lo, hi, def; bool toggle = false; };
struct Kind
{
    BlockType type;
    const char* name;
    BlockPtr (*make)();
    std::vector<Spec> params;
    bool isDrive = false;
};
template <class T> BlockPtr makeOf() { return std::make_shared<T>(); }

const Spec levelSpec { "level", -24, 24, 0 };

const Kind compressor { BlockType::compressor, "OTA Compressor", makeOf<CompressorBlock>, { { "sustain", 0, 10, 5 }, levelSpec } };
const Kind wah        { BlockType::wah, "Inductor Wah", makeOf<WahBlock>, { { "position", 0, 100, 10 }, { "auto", 0, 100, 60 }, levelSpec } };
const Kind fuzz       { BlockType::fuzz, "Round Fuzz", makeOf<FuzzBlock>, { { "fuzz", 0, 10, 8 }, levelSpec }, true };
const Kind overdrive  { BlockType::overdrive, "808 Overdrive", makeOf<OverdriveBlock>, { { "drive", 0, 10, 4 }, { "tone", 0, 10, 5 }, levelSpec }, true };
const Kind distortion { BlockType::distortion, "Op-Amp Distortion", makeOf<DistortionBlock>, { { "distortion", 0, 10, 5 }, { "filter", 0, 10, 3 }, levelSpec }, true };
const Kind sustainer  { BlockType::sustainer, "Sustain Fuzz", makeOf<SustainerBlock>, { { "sustain", 0, 10, 6 }, { "tone", 0, 10, 5 }, levelSpec }, true };
const Kind phaser     { BlockType::phaser, "Four-Stage Phaser", makeOf<PhaserBlock>, { { "rate", 0.05f, 8, 0.5f }, { "depth", 0, 100, 100 }, { "feedback", 0, 1, 1, true } } };
const Kind chorus     { BlockType::chorus, "BBD Chorus", makeOf<ChorusBlock>, { { "rate", 0.3f, 3.5f, 0.8f }, { "depth", 0, 100, 50 }, { "mix", 0, 100, 50 } } };
const Kind tremolo    { BlockType::tremolo, "Tremolo", makeOf<TremoloBlock>, { { "rate", 0.5f, 15, 5 }, { "depth", 0, 100, 60 }, { "shape", 0, 100, 0 }, { "stereo", 0, 1, 0, true } } };
const Kind delay      { BlockType::delay, "Analog Delay", makeOf<DelayBlock>, { { "time", 20, 1000, 350 }, { "note", 0, 8, 0 }, { "repeat", 0, 110, 35 }, { "mix", 0, 100, 35 } } };
const Kind reverb     { BlockType::reverb, "Plate Reverb", makeOf<ReverbBlock>, { { "preDelay", 0, 200, 10 }, { "decay", 0.3f, 10, 2 }, { "tone", 1000, 16000, 6000 }, { "mix", 0, 100, 30 } } };

const Kind studio     { BlockType::studioCompressor, "Studio Compressor", makeOf<StudioCompressorBlock>, { { "threshold", -60, 0, -30 }, { "ratio", 1, 20, 4 }, { "attack", 0.1f, 100, 10 }, { "release", 20, 1000, 150 }, { "blend", 0, 100, 100 }, levelSpec } };
const Kind highGain   { BlockType::highGain, "High-Gain Drive", makeOf<HighGainBlock>, { { "gain", 0, 10, 6 }, { "tight", 0, 10, 5 }, { "bass", 0, 10, 5 }, { "mid", 0, 10, 5 }, { "treble", 0, 10, 5 }, levelSpec }, true };
const Kind flanger    { BlockType::flanger, "BBD Flanger", makeOf<FlangerBlock>, { { "rate", 0.05f, 10, 0.25f }, { "depth", 0, 100, 80 }, { "manual", 0, 100, 50 }, { "feedback", 0, 90, 50 } } };
const Kind digital    { BlockType::digitalDelay, "Digital Delay", makeOf<DigitalDelayBlock>, { { "time", 20, 2000, 400 }, { "note", 0, 8, 0 }, { "repeat", 0, 100, 35 }, { "tone", 1000, 16000, 12000 }, { "mix", 0, 100, 30 }, { "pingPong", 0, 1, 0, true } } };

const Kind trebleBoost { BlockType::trebleBoost, "Treble Booster", makeOf<TrebleBoostBlock>, { { "boost", 0, 10, 7 }, levelSpec }, true };
const Kind transparent { BlockType::transparentDrive, "Transparent Drive", makeOf<TransparentDriveBlock>, { { "gain", 0, 10, 4 }, { "bass", 0, 10, 7 }, { "treble", 0, 10, 7 }, levelSpec }, true };
const Kind gold       { BlockType::goldDrive, "Clean Blend Drive", makeOf<GoldDriveBlock>, { { "gain", 0, 10, 4 }, { "treble", 0, 10, 5 }, levelSpec }, true };
const Kind blues      { BlockType::bluesDrive, "Blues Drive", makeOf<BluesDriveBlock>, { { "gain", 0, 10, 4 }, { "tone", 0, 10, 5 }, levelSpec }, true };
const Kind orange     { BlockType::orangeDistortion, "Transistor Distortion", makeOf<OrangeDistortionBlock>, { { "distortion", 0, 10, 5 }, { "tone", 0, 10, 4 }, levelSpec }, true };
const Kind opAmpFuzz  { BlockType::opAmpFuzz, "Op-Amp Fuzz", makeOf<OpAmpFuzzBlock>, { { "sustain", 0, 10, 6 }, { "tone", 0, 10, 5 }, levelSpec }, true };
const Kind boost      { BlockType::cleanBoost, "Clean Boost", makeOf<CleanBoostBlock>, { { "level", 0, 24, 6 }, { "bass", -12, 12, 0 }, { "treble", -12, 12, 0 } } };
const Kind graphic    { BlockType::graphicEq, "Graphic EQ", makeOf<GraphicEqBlock>, { { "b100", -12, 12, 0 }, { "b200", -12, 12, 0 }, { "b400", -12, 12, 0 }, { "b800", -12, 12, 0 }, { "b1600", -12, 12, 0 }, { "b3200", -12, 12, 0 }, { "b6400", -12, 12, 0 }, levelSpec } };
const Kind acoustic   { BlockType::acoustic, "Acoustic Simulator", makeOf<AcousticBlock>, { { "body", 0, 10, 5 }, { "top", 0, 10, 5 }, levelSpec } };
const Kind vibrato    { BlockType::vibrato, "Vibrato", makeOf<VibratoBlock>, { { "rate", 1, 12, 5 }, { "depth", 0, 100, 25 } } };
const Kind octaver    { BlockType::octaver, "Poly Octaver", makeOf<OctaverBlock>, { { "dry", 0, 100, 70 }, { "sub", 0, 100, 60 }, { "up", 0, 100, 0 } } };
const Kind pitch      { BlockType::pitch, "Pitch Pedal", makeOf<PitchBlock>, { { "position", 0, 100, 100 }, { "interval", 0, 7, 6 }, { "mix", 0, 100, 100 } } };
const Kind volume     { BlockType::volume, "Volume Pedal", makeOf<VolumeBlock>, { { "position", 0, 100, 100 }, { "minimum", 0, 100, 0 } } };

const Kind* const allKinds[] { &compressor, &wah, &fuzz, &overdrive, &distortion, &sustainer, &phaser, &chorus, &tremolo, &delay, &reverb, &studio, &highGain, &flanger, &digital,
                               &trebleBoost, &transparent, &gold, &blues, &orange, &opAmpFuzz, &boost, &graphic, &acoustic, &vibrato, &octaver, &pitch, &volume };

//============================================================================== helpers
juce::String str (double v, int places = 2) { return places > 0 ? juce::String (v, places) : juce::String (juce::roundToInt (v)); }
juce::String sci (double v) { return juce::String (v, 8); }

void set (Block& b, const char* id, float v)
{
    if (auto* p = b.param (id))
        p->set (v);
    else
        check (false, b.displayName() + " has a parameter \"" + id + "\"");
}

BlockPtr fresh (const Kind& k, double sr, const Settings& settings = {}, int maxBlock = 64)
{
    auto b = k.make();
    for (auto& [id, v] : settings)
        set (*b, id, v);
    b->prepareBlock ({ sr, maxBlock });
    return b;
}

Signal render (Block& b, const Signal& in, Signal* right = nullptr) { return run (b, in, 64, right); }

/** Different signals on the two sides. */
void renderStereo (Block& b, Signal& l, Signal& r, int block = 64)
{
    for (size_t pos = 0; pos < l.size(); pos += (size_t) block)
    {
        float* ch[] { l.data() + pos, r.data() + pos };
        juce::AudioBuffer<float> view (ch, 2, (int) juce::jmin ((size_t) block, l.size() - pos));
        b.processBlock (view);
    }
}

int samples (double seconds, double sr) { return (int) std::lround (seconds * sr); }
Signal silence (double seconds, double sr) { return Signal ((size_t) samples (seconds, sr), 0.0f); }

double rms (const Signal& x)
{
    double sum = 0;
    for (const auto v : x)
        sum += (double) v * v;
    return std::sqrt (sum / juce::jmax (1.0, (double) x.size()));
}
double peak (const Signal& x, size_t from = 0, size_t to = SIZE_MAX)
{
    double m = 0;
    for (size_t i = from; i < juce::jmin (to, x.size()); ++i)
        m = juce::jmax (m, (double) std::abs (x[i]));
    return m;
}
bool allFinite (const Signal& x)
{
    return std::all_of (x.begin(), x.end(), [] (float v) { return std::isfinite (v); });
}
double largestStep (const Signal& x, size_t from, size_t to)
{
    double m = 0;
    for (size_t i = juce::jmax ((size_t) 1, from); i < juce::jmin (to, x.size()); ++i)
        m = juce::jmax (m, (double) std::abs (x[i] - x[i - 1]));
    return m;
}
Signal slice (const Signal& x, size_t from, size_t count)
{
    return Signal (x.begin() + (std::ptrdiff_t) from, x.begin() + (std::ptrdiff_t) juce::jmin (x.size(), from + count));
}
double correlation (const Signal& a, const Signal& b)
{
    const auto n = juce::jmin (a.size(), b.size());
    double ma = 0, mb = 0;
    for (size_t i = 0; i < n; ++i) { ma += a[i]; mb += b[i]; }
    ma /= (double) n;
    mb /= (double) n;
    double ab = 0, aa = 0, bb = 0;
    for (size_t i = 0; i < n; ++i)
    {
        ab += (a[i] - ma) * (b[i] - mb);
        aa += (a[i] - ma) * (a[i] - ma);
        bb += (b[i] - mb) * (b[i] - mb);
    }
    return aa > 0 && bb > 0 ? ab / std::sqrt (aa * bb) : 0.0;
}

/** Output of a fresh block for a sine, after half a second to settle. Returns one second. */
Signal steadySine (const Kind& k, const Settings& settings, double f, float a, double sr = 48000)
{
    auto b = fresh (k, sr, settings);
    const auto out = render (*b, sine (f, sr, samples (1.5, sr), a));
    return slice (out, (size_t) samples (0.5, sr), (size_t) samples (1.0, sr));
}
/** Gain in dB at one frequency (f a whole number of hertz). */
double gainDbAt (const Kind& k, const Settings& settings, double f, float a, double sr = 48000)
{
    return dB (amplitude (steadySine (k, settings, f, a, sr), f, sr, (int) sr / 2) / a);
}

/** |H(f)| of an impulse response. */
double magnitude (const Signal& h, double f, double sr)
{
    const Cplx w = std::polar (1.0, -twoPi * f / sr);
    Cplx z = 1.0, sum = 0.0;
    for (const auto v : h)
    {
        sum += (double) v * z;
        z *= w;
    }
    return std::abs (sum);
}

void fft (std::vector<Cplx>& x)
{
    const auto n = x.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        auto bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap (x[i], x[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        for (size_t k = 0; k < len / 2; ++k)
        {
            const auto w = std::polar (1.0, -twoPi * (double) k / (double) len);
            for (size_t i = 0; i < n; i += len)
            {
                const auto u = x[i + k], v = x[i + k + len / 2] * w;
                x[i + k] = u + v;
                x[i + k + len / 2] = u - v;
            }
        }
    }
}

//============================================================================== contract
void testParameters()
{
    for (const auto* k : allKinds)
    {
        const auto b = k->make();
        juce::String wrong;
        if (b->type != k->type)
            wrong << " type";
        if (b->displayName() != k->name)
            wrong << " name=" << b->displayName();
        if (b->params.size() != k->params.size())
            wrong << " count=" << (int) b->params.size();
        for (size_t i = 0; i < juce::jmin (b->params.size(), k->params.size()); ++i)
        {
            const auto& p = *b->params[i];
            const auto& s = k->params[i];
            if (p.id != s.id || std::abs (p.min - s.lo) > 1e-4f || std::abs (p.max - s.hi) > 1e-3f
                || std::abs (p.defaultValue - s.def) > 1e-4f || p.toggle != s.toggle || std::abs (p.get() - s.def) > 1e-4f)
                wrong << " " << p.id << "(" << p.min << ".." << p.max << "=" << p.defaultValue << ")";
        }
        check (wrong.isEmpty(), juce::String (k->name) + ": parameters as in the contract" + wrong);
    }
    const auto d = delay.make();
    const juce::StringArray notes { "Off", "1/2", "1/4.", "1/4", "1/4T", "1/8.", "1/8", "1/8T", "1/16" };
    auto* note = d->param ("note");
    check (note != nullptr && note->choices == notes, "Delay note has the nine choices: " + (note != nullptr ? note->choices.joinIntoString (" ") : juce::String()));
}

//============================================================================== A. nothing blows up
void testRobustness()
{
    for (const auto* k : allKinds)
    {
        double worstPeak = 0, worstSilence = 0, worstSettle = 0;
        bool finite = true, faultFree = true;
        juce::String where;

        for (const auto sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
            for (int config = 0; config < 3; ++config) // defaults, all at minimum, all at maximum
            {
                auto b = k->make();
                for (auto& p : b->params)
                    if (config > 0)
                        p->set (config == 1 ? p->min : p->max);
                b->prepareBlock ({ sr, 64 });

                worstSilence = juce::jmax (worstSilence, peak (render (*b, silence (0.1, sr))));

                // The level knob may add up to 24 dB on top: the bound of 8 is for level <= 0 dB.
                const auto* level = b->param ("level");
                const auto allowed = level != nullptr ? juce::jmax (1.0, std::pow (10.0, level->get() / 20.0)) : 1.0;
                for (const auto& in : { noise (samples (0.15, sr), 0.9f), sine (100, sr, samples (0.15, sr), 1.0f) })
                {
                    Signal right;
                    const auto out = render (*b, in, &right);
                    finite = finite && allFinite (out) && allFinite (right);
                    const auto p = juce::jmax (peak (out), peak (right)) / allowed;
                    if (p > worstPeak)
                    {
                        worstPeak = p;
                        where = str (sr / 1000, 1) + " kHz, config " + juce::String (config);
                    }
                }

                // A delay or reverb rings for as long as it is told to: only its shortest setting dies in a second.
                if ((k != &delay && k != &digital && k != &reverb) || config == 1)
                {
                    const auto out = render (*b, silence (1.2, sr));
                    worstSettle = juce::jmax (worstSettle, peak (out, (size_t) samples (1.1, sr)) / allowed);
                }
                faultFree = faultFree && ! b->faulted.load();
            }

        const juce::String n (k->name);
        check (finite && faultFree, n + ": finite and never faulted at 44.1-192 kHz, knobs at default/min/max");
        check (worstPeak < 8, n + ": output stays below 8 (before level boost): peak " + str (worstPeak) + " at " + where);
        check (worstSilence < 1e-4, n + ": silence in, silence out on a fresh block: " + sci (worstSilence));
        check (worstSettle < 1e-4, n + ": silent again 1 s after loud input: " + sci (worstSettle));
    }
}

//============================================================================== B. audio thread
void testAllocations()
{
    for (const auto* k : allKinds)
    {
        std::atomic<float> bpm { 120.0f };
        auto b = k->make();
        b->tempo = &bpm;
        b->prepareBlock ({ 48000, 512 });

        const auto source = noise (512, 0.5f, 7);
        Signal l (512), r (512);
        juce::Random random (5);
        trackedAllocations = 0;
        for (int i = 0; i < 600; ++i)
        {
            const auto n = i % 3 == 0 ? 1 + random.nextInt (512) : 64;
            std::copy (source.begin(), source.end(), l.begin());
            std::copy (source.begin(), source.end(), r.begin());
            if (i > 100 && i % 5 == 0)
            {
                for (auto& p : b->params)
                    p->set (p->min + random.nextFloat() * (p->max - p->min));
                bpm = 40.0f + 200.0f * random.nextFloat();
            }
            if (i > 100 && i % 37 == 0)
                b->bypassed = ! b->bypassed.load();
            float* ch[] { l.data(), r.data() };
            juce::AudioBuffer<float> view (ch, 2, n);
            trackAllocations = true;
            b->processBlock (view);
            trackAllocations = false;
        }
        check (trackedAllocations == 0, juce::String (k->name) + ": no new/delete while playing, turning knobs and toggling bypass ("
                                            + juce::String (trackedAllocations.load()) + ")");
    }
}

//============================================================================== C. block size
void testBlockSizes()
{
    constexpr double sr = 48000;
    auto in = sine (220, sr, 48000, 0.2f);
    const auto hiss = noise (48000, 0.05f, 3);
    for (size_t i = 0; i < in.size(); ++i)
        in[i] += hiss[i];

    for (const auto* k : allKinds)
    {
        auto a = fresh (*k, sr, {}, 512), b = fresh (*k, sr, {}, 512);
        Signal rightA;
        const auto leftA = render (*a, in, &rightA);
        Signal leftB = in, rightB = in;
        juce::Random random (17);
        for (size_t pos = 0; pos < in.size();)
        {
            const auto n = juce::jmin (in.size() - pos, (size_t) random.nextInt ({ 1, 513 }));
            float* ch[] { leftB.data() + pos, rightB.data() + pos };
            juce::AudioBuffer<float> view (ch, 2, (int) n);
            b->processBlock (view);
            pos += n;
        }
        const auto d = juce::jmax (maxDifference (leftA, leftB), maxDifference (rightA, rightB));
        check (d < 1e-3, juce::String (k->name) + ": sound does not depend on the block size (largest difference " + sci (d) + ")");
    }
}

//============================================================================== D. knob jumps
void testKnobJumps()
{
    constexpr double sr = 48000;
    constexpr int before = 48000 + 60; // the jump lands on a crest of the 200 Hz sine
    const auto in = sine (200, sr, before + 48000, 0.2f);
    const Signal head (in.begin(), in.begin() + before), tail (in.begin() + before, in.end());

    for (const auto* k : allKinds)
        for (const auto& s : k->params)
        {
            if (s.toggle || juce::String (s.id) == "note" || juce::String (s.id) == "interval")
                continue;

            auto b = fresh (*k, sr, { { s.id, s.lo } });
            auto out = render (*b, head);
            const auto atMin = largestStep (out, before - 12000, before);
            set (*b, s.id, s.hi);
            const auto after = render (*b, tail);
            out.insert (out.end(), after.begin(), after.end());

            auto steady = fresh (*k, sr, { { s.id, s.hi } });
            const auto high = render (*steady, in);
            const auto atMax = largestStep (high, high.size() - 12000, high.size());

            const auto jump = largestStep (out, before, before + 12000);
            // Drives have steep edges anyway. A new delay time bends the pitch while it glides, which is not a click.
            const auto factor = k->isDrive ? 2.0 : ((k == &delay || k == &digital) && juce::String (s.id) == "time") ? 8.0 : 1.5;
            const auto limit = factor * juce::jmax (atMin, atMax) + (k->isDrive ? 0.05 : 0.02);
            check (jump <= limit, juce::String (k->name) + ": " + s.id + " from min to max does not click (step " + str (jump, 4)
                                      + ", steady " + str (atMin, 4) + " / " + str (atMax, 4) + ", limit " + str (limit, 4) + ")");
        }
}

//============================================================================== E. drives
void testOverdrive()
{
    // Non-inverting stage: gain = 1 + Zf / Zg; Zg = 4.7k + 47 nF, Zf = (51k + drive * 500k) || 51 pF.
    const auto stageGain = [] (double drive, double f)
    {
        const Cplx jw (0, twoPi * f);
        const auto r = 51e3 + drive * 500e3;
        return std::abs (1.0 + (r / (1.0 + jw * r * 51e-12)) / (4.7e3 + 1.0 / (jw * 47e-9)));
    };
    const auto expected = dB (stageGain (1, 1000) / stageGain (0, 1000));
    // 1 dB: the diodes' own leakage resistance (some megohms) across 551k takes up to about 0.5 dB at full drive.
    checkNear (gainDbAt (overdrive, { { "drive", 10 } }, 1000, 1e-4f) - gainDbAt (overdrive, { { "drive", 0 } }, 1000, 1e-4f),
               expected, 1.0, "808: drive 10 versus 0 at 1 kHz, from the part values (dB)");

    const auto soft = steadySine (overdrive, { { "drive", 10 } }, 1000, 0.3f);
    const auto hard = steadySine (overdrive, { { "drive", 10 } }, 1000, 1.2f);
    const auto h1 = amplitude (soft, 1000, 48000, 24000), h2 = amplitude (soft, 2000, 48000, 24000), h3 = amplitude (soft, 3000, 48000, 24000);
    const auto growth = dB (amplitude (hard, 1000, 48000, 24000) / h1);
    check (growth < 7, "808: full drive compresses, +12 dB in gives less than +7 dB out: " + str (growth) + " dB");
    check (dB (h2 / h1) < -40, "808: clips symmetrically, 2nd harmonic " + str (dB (h2 / h1), 1) + " dB (3rd " + str (dB (h3 / h1), 1) + " dB)");

    const auto tilt = [] (float tone)
    {
        return gainDbAt (overdrive, { { "drive", 0 }, { "tone", tone } }, 3000, 1e-4f) - gainDbAt (overdrive, { { "drive", 0 }, { "tone", tone } }, 200, 1e-4f);
    };
    const auto dark = tilt (0), bright = tilt (10);
    check (bright - dark > 6, "808: tone 10 is brighter than tone 0, 3 kHz over 200 Hz: " + str (dark) + " -> " + str (bright) + " dB");
}

void testDistortion()
{
    const auto quiet = [] (float dist, double f) { return gainDbAt (distortion, { { "distortion", dist }, { "filter", 0 } }, f, 1e-4f); };
    const auto low = quiet (0, 300), mid = quiet (0, 1000);
    check (std::abs (mid - low) < 3, "RAT: distortion 0 is a flat amplifier: " + str (low) + " dB at 300 Hz, " + str (mid) + " dB at 1 kHz");
    const auto clean = steadySine (distortion, { { "distortion", 0 }, { "filter", 0 } }, 300, 0.05f);
    const auto harmonics = std::hypot (amplitude (clean, 600, 48000, 24000), amplitude (clean, 900, 48000, 24000));
    const auto thd = dB (harmonics / amplitude (clean, 300, 48000, 24000));
    check (thd < -40, "RAT: distortion 0 is clean at 50 mV: harmonics " + str (thd, 1) + " dB");

    // Legs 47 ohm + 2.2 uF and 560 ohm + 4.7 uF under 100k: about 54 dB at 300 Hz.
    const auto added = quiet (10, 300) - low;
    check (added > 40, "RAT: distortion 10 adds more than 40 dB at 300 Hz: " + str (added) + " dB");

    const auto big = [] (float a) { return dB (amplitude (steadySine (distortion, { { "distortion", 10 }, { "filter", 0 } }, 300, a), 300, 48000, 24000)); };
    const auto growth = big (0.4f) - big (0.1f);
    check (growth < 1, "RAT: diodes to ground clip hard, 0.1 -> 0.4 V grows " + str (growth) + " dB");

    // Filter 10: 101.5k and 3.3 nF, corner 475 Hz: 4 kHz against 200 Hz falls by about 18 dB.
    const auto tilt = [] (float filter)
    {
        return gainDbAt (distortion, { { "distortion", 0 }, { "filter", filter } }, 4000, 1e-4f)
             - gainDbAt (distortion, { { "distortion", 0 }, { "filter", filter } }, 200, 1e-4f);
    };
    const auto fall = tilt (10) - tilt (0);
    check (fall < -14, "RAT: filter 10 is darker than 0, 4 kHz over 200 Hz changes by " + str (fall) + " dB");
}

void testSustainer()
{
    const auto quiet = [] (float s, float tone, double f) { return gainDbAt (sustainer, { { "sustain", s }, { "tone", tone } }, f, 1e-5f); };

    const auto raise = quiet (10, 5, 500) - quiet (0, 5, 500);
    check (raise > 20, "Muff: sustain raises the gain by more than 20 dB: " + str (raise) + " dB");

    // Tone is a blend of a low-pass and a high-pass which are out of phase: half way they partly cancel around 1 kHz.
    const auto t0 = quiet (2, 0, 1000), t5 = quiet (2, 5, 1000), t10 = quiet (2, 10, 1000);
    check (t5 < juce::jmin (t0, t10) - 3, "Muff: middle tone scoops 1 kHz below both ends: tone 0/5/10 = " + str (t0) + " / " + str (t5) + " / " + str (t10) + " dB");
    const auto swing = (quiet (2, 10, 4000) - quiet (2, 0, 4000)) - (quiet (2, 10, 100) - quiet (2, 0, 100));
    check (swing > 20, "Muff: tone goes from low-pass to high-pass, 4 kHz vs 100 Hz swings " + str (swing) + " dB");

    const auto clipped = steadySine (sustainer, { { "sustain", 10 } }, 1000, 0.05f);
    const auto even = dB (amplitude (clipped, 2000, 48000, 24000) / amplitude (clipped, 1000, 48000, 24000));
    check (even < -20, "Muff: clips nearly symmetrically, 2nd harmonic " + str (even, 1) + " dB");

    const auto loud = [] (float a) { return dB (amplitude (steadySine (sustainer, { { "sustain", 10 } }, 200, a), 200, 48000, 24000)); };
    const auto growth = loud (0.3f) - loud (0.03f);
    check (std::abs (growth) < 4, "Muff: at full sustain the level hardly follows the input (+20 dB in): " + str (growth) + " dB out");
}

void testFuzz()
{
    const auto quiet = [] (float f) { return gainDbAt (fuzz, { { "fuzz", f } }, 440, 1e-4f); };
    const auto raise = quiet (10) - quiet (0);
    check (raise > 10, "Fuzz Face: the knob raises the gain: " + str (raise) + " dB from 0 to 10");

    const auto moderate = steadySine (fuzz, {}, 440, 0.05f);
    const auto even = dB (amplitude (moderate, 880, 48000, 24000) / amplitude (moderate, 440, 48000, 24000));
    check (even > -30, "Fuzz Face: clips unevenly, 2nd harmonic " + str (even, 1) + " dB");

    const auto loud = [] (float a) { return steadySine (fuzz, {}, 440, a); };
    const auto soft = loud (0.1f), hard = loud (0.4f);
    const auto growth = dB (amplitude (hard, 440, 48000, 24000) / amplitude (soft, 440, 48000, 24000));
    check (growth < 4, "Fuzz Face: heavily compressed, +12 dB in gives " + str (growth) + " dB out");

    double mean = 0;
    for (const auto v : hard) // a whole number of periods
        mean += v;
    mean /= (double) hard.size();
    check (std::abs (mean) < 1e-3, "Fuzz Face: no DC at the output: " + sci (mean));
}

void testDriveCommon()
{
    for (const auto* k : { &fuzz, &overdrive, &distortion, &sustainer, &highGain, &trebleBoost, &transparent, &gold, &blues, &orange, &opAmpFuzz })
    {
        const juce::String n (k->name);
        // Mono: the sum of both sides / 2 on both outputs.
        {
            auto a = fresh (*k, 48000), b = fresh (*k, 48000);
            auto l = sine (330, 48000, 24000, 0.2f);
            Signal r (l.size(), 0.0f);
            renderStereo (*a, l, r);
            Signal right;
            const auto mono = render (*b, sine (330, 48000, 24000, 0.1f), &right);
            const auto d = juce::jmax (maxDifference (l, r), maxDifference (l, mono));
            check (d < 1e-5, n + ": sums to mono, both outputs equal (difference " + sci (d) + ")");
        }
        // Aliasing: an odd FFT bin near 5 kHz, so folded harmonics never land on true ones.
        {
            constexpr int size = 32768, bin = 3413;
            const auto f = bin * 48000.0 / size;
            const Settings settings = k == &fuzz ? Settings { { "fuzz", 10 } }
                                    : k == &overdrive ? Settings { { "drive", 10 }, { "tone", 10 } }
                                    : k == &distortion ? Settings { { "distortion", 10 }, { "filter", 0 } }
                                    : k == &highGain ? Settings { { "gain", 10 }, { "treble", 10 } }
                                    : k->params.size() > 1 && k != &sustainer ? Settings { { k->params[0].id, 10 }, { k->params[k->params.size() - 2].id, 10 } }
                                    : Settings { { "sustain", 10 }, { "tone", 10 } };
            auto b = fresh (*k, 48000, settings);
            const auto out = render (*b, sine (f, 48000, 24000 + size, 0.5f));
            std::vector<Cplx> x (size);
            for (int i = 0; i < size; ++i)
            {
                const auto t = twoPi * i / size; // Blackman-Harris: leakage below -90 dB
                const auto w = 0.35875 - 0.48829 * std::cos (t) + 0.14128 * std::cos (2 * t) - 0.01168 * std::cos (3 * t);
                x[(size_t) i] = w * (double) out[(size_t) (24000 + i)];
            }
            fft (x);
            double fundamental = 0, worst = 0;
            const auto audible = (int) (20000.0 * size / 48000); // above it the half-band filter is still falling
            int worstBin = 0;
            for (int i = 0; i < audible; ++i)
            {
                const auto m = std::abs (x[(size_t) i]);
                const auto nearest = (i + bin / 2) / bin * bin;
                if (std::abs (i - bin) <= 6)
                    fundamental = juce::jmax (fundamental, m);
                else if (i > 8 && std::abs (i - nearest) > 6 && m > worst)
                {
                    worst = m;
                    worstBin = i;
                }
            }
            const auto level = dB (worst / juce::jmax (1e-30, fundamental));
            check (level < -40, n + ": aliasing at full drive " + str (level, 1) + " dB (worst at " + str (worstBin * 48000.0 / size, 0) + " Hz)");
        }
    }
}

/** Delay in samples of the output against a quiet multi-sine: the peak of the cross-correlation. */
double measuredDelay (const Kind& k, const Settings& settings, double sr, int& reported)
{
    auto b = fresh (k, sr, settings);
    reported = b->latencySamples();
    const double freqs[] { 310, 470, 690, 930, 1270, 1630, 1910 }, phases[] { 0.3, 2.1, 4.4, 1.2, 5.6, 3.3, 0.9 };
    Signal in ((size_t) samples (0.8, sr));
    for (size_t i = 0; i < in.size(); ++i)
    {
        double v = 0;
        for (int h = 0; h < 7; ++h)
            v += std::sin (twoPi * freqs[h] * (double) i / sr + phases[h]);
        in[i] = (float) (1e-5 * v);
    }
    const auto out = render (*b, in);
    const auto scale = sr / 48000.0;
    const int first = -(int) (16 * scale), last = (int) (300 * scale), start = samples (0.5, sr), count = samples (0.25, sr);
    std::vector<double> c;
    for (int lag = first; lag <= last; ++lag)
    {
        double sum = 0;
        for (int i = start; i < start + count; ++i)
            sum += (double) out[(size_t) i] * in[(size_t) (i - lag)];
        c.push_back (std::abs (sum)); // a drive may invert
    }
    const auto best = (size_t) (std::max_element (c.begin(), c.end()) - c.begin());
    double fraction = 0;
    if (best > 0 && best + 1 < c.size())
    {
        const auto curve = c[best - 1] - 2 * c[best] + c[best + 1];
        if (curve < 0)
            fraction = 0.5 * (c[best - 1] - c[best + 1]) / curve;
    }
    return first + (double) best + fraction;
}

void testDriveLatency()
{
    for (const auto* k : { &fuzz, &overdrive, &distortion, &sustainer, &highGain, &trebleBoost, &transparent, &gold, &blues, &orange, &opAmpFuzz })
    {
        const Settings settings = k == &fuzz ? Settings { { "fuzz", 5 } }
                                : k == &overdrive ? Settings { { "drive", 0 }, { "tone", 10 } }
                                : k == &distortion ? Settings { { "distortion", 0 }, { "filter", 0 } }
                                : k == &highGain ? Settings { { "gain", 0 }, { "tight", 0 } }
                                : k == &trebleBoost ? Settings {}
                                : k != &sustainer ? Settings { { k->params[0].id, 0 }, { k->params[k->params.size() - 2].id, 10 } }
                                : Settings { { "sustain", 2 }, { "tone", 0 } };
        // The circuit's own filters delay by a fixed time, the oversampling by the samples it reports.
        // What is left after subtracting the report must therefore be the same time at 48 and 192 kHz.
        int l48 = 0, l192 = 0;
        const auto d48 = measuredDelay (*k, settings, 48000, l48);
        const auto d192 = measuredDelay (*k, settings, 192000, l192);
        const auto residual = (d48 - l48) - (d192 - l192) / 4.0;
        check (l48 >= 0 && l48 < 480 && std::abs (residual) <= 2.0,
               juce::String (k->name) + ": reported latency matches the measured delay: 48 kHz " + str (d48) + " vs " + juce::String (l48)
                   + " reported, 192 kHz " + str (d192) + " vs " + juce::String (l192) + " (unexplained " + str (residual) + " samples at 48 kHz)");
    }
}

//============================================================================== E. compressor and wah
void testCompressor()
{
    const auto level = [] (float sustain, float a) { return dB (amplitude (slice (steadySine (compressor, { { "sustain", sustain } }, 220, a), 0, 48000), 220, 48000, 24000)); };
    const auto change = level (10, 0.3f) - level (10, 0.03f);
    check (std::abs (change) < 4, "Compressor: 20 dB more in gives under 4 dB more out at sustain 10: " + str (change) + " dB");
    const auto low = level (0, 0.003f), high = level (10, 0.003f);
    check (high - low > 6, "Compressor: more sustain brings quiet notes up: " + str (high - low) + " dB more at sustain 10 than 0");

    // Recovery: a 1.5 s time constant has given back 86 % after 3 s.
    constexpr double sr = 48000;
    auto b = fresh (compressor, sr, { { "sustain", 10 } });
    render (*b, sine (220, sr, 48000, 0.5f));
    const auto after = render (*b, sine (220, sr, 48000 * 4, 0.003f));
    auto untouched = fresh (compressor, sr, { { "sustain", 10 } });
    const auto plain = render (*untouched, sine (220, sr, 48000 * 4, 0.003f));
    const auto at = [] (const Signal& x, double t) { return dB (amplitude (slice (x, (size_t) samples (t, 48000), 4800), 220, 48000, 4800)); };
    const auto early = at (after, 0.05) - at (plain, 3.0), late = at (after, 3.0) - at (plain, 3.0);
    check (early < -6, "Compressor: a quiet note right after a loud one is held down: " + str (early) + " dB");
    check (late > -3, "Compressor: the gain is back 3 s after a loud note: " + str (late) + " dB");
}

double wahPeak (double sr, float position)
{
    auto b = fresh (wah, sr, { { "position", position }, { "auto", 0 } });
    render (*b, silence (1.0, sr));
    auto impulse = silence (0.25, sr);
    impulse[0] = 0.01f;
    const auto h = render (*b, impulse);
    double best = 200, top = 0;
    for (double f = 200; f < 6000; f *= 1.01)
        if (const auto m = magnitude (h, f, sr); m > top)
        {
            top = m;
            best = f;
        }
    const auto centre = best;
    for (double f = centre / 1.01; f <= centre * 1.01; f *= 1.001)
        if (const auto m = magnitude (h, f, sr); m > top)
        {
            top = m;
            best = f;
        }
    return best;
}

/** Peak of |output / input| while noise of one loudness is playing. */
double wahPeakWhilePlaying (float automatic, float loudness)
{
    constexpr int size = 4096;
    auto b = fresh (wah, 48000, { { "position", 10 }, { "auto", automatic } });
    const auto in = noise (96000, loudness, 21);
    const auto out = render (*b, in);
    std::vector<double> px (size / 2), py (size / 2);
    for (size_t pos = 24000; pos + size <= in.size(); pos += size / 2)
    {
        std::vector<Cplx> x (size), y (size);
        for (int i = 0; i < size; ++i)
        {
            const auto w = 0.5 - 0.5 * std::cos (twoPi * i / size);
            x[(size_t) i] = w * (double) in[pos + (size_t) i];
            y[(size_t) i] = w * (double) out[pos + (size_t) i];
        }
        fft (x);
        fft (y);
        for (int i = 0; i < size / 2; ++i)
        {
            px[(size_t) i] += std::norm (x[(size_t) i]);
            py[(size_t) i] += std::norm (y[(size_t) i]);
        }
    }
    int best = 0;
    double top = 0;
    for (int i = 17; i < 512; ++i) // 200 Hz .. 6 kHz
    {
        double m = 0;
        for (int j = i - 2; j <= i + 2; ++j)
            m += py[(size_t) j] / juce::jmax (1e-30, px[(size_t) j]);
        if (m > top)
        {
            top = m;
            best = i;
        }
    }
    return best * 48000.0 / size;
}

void testWah()
{
    for (const float p : { 0.0f, 50.0f, 100.0f })
    {
        const auto expected = 450.0 * std::pow (2.0, 2.3 * p / 100.0);
        const auto at48 = wahPeak (48000, p), at44 = wahPeak (44100, p), at96 = wahPeak (96000, p);
        checkNear (at48, expected, expected * 0.05, "Wah: peak at position " + str (p, 0) + " (Hz)");
        check (std::abs (at44 / at96 - 1) < 0.02, "Wah: same peak at 44.1 and 96 kHz, position " + str (p, 0) + ": " + str (at44, 1) + " / " + str (at96, 1) + " Hz");
    }
    const auto soft = wahPeakWhilePlaying (100, 0.001f), loud = wahPeakWhilePlaying (100, 0.5f);
    check (loud > soft * 1.3, "Wah: auto 100 opens with loud playing: " + str (soft, 0) + " -> " + str (loud, 0) + " Hz");
}

//============================================================================== E. modulation
void testPhaser()
{
    constexpr double sr = 48000;
    {
        auto b = fresh (phaser, sr, { { "rate", 0.05f }, { "depth", 0 }, { "feedback", 0 } });
        render (*b, silence (0.2, sr));
        auto impulse = silence (0.3, sr);
        impulse[0] = 0.01f;
        const auto h = render (*b, impulse);
        std::vector<double> response, frequency;
        for (int i = 0; i <= 2500; ++i)
        {
            frequency.push_back (50.0 * std::pow (200.0, i / 2500.0));
            response.push_back (dB (magnitude (h, frequency.back(), sr) / 0.01));
        }
        const auto top = *std::max_element (response.begin(), response.end());
        juce::String notches;
        int count = 0;
        for (size_t i = 0; i < response.size();)
        {
            if (response[i] >= top - 20)
            {
                ++i;
                continue;
            }
            auto deepest = i;
            for (; i < response.size() && response[i] < top - 20; ++i)
                if (response[i] < response[deepest])
                    deepest = i;
            ++count;
            notches << " " << str (frequency[deepest], 0) << " Hz (" << str (response[deepest] - top, 1) << " dB)";
        }
        check (count == 2, "Phaser: four stages give two notches deeper than 20 dB: " + juce::String (count) + " found:" + notches);
    }
    {
        auto b = fresh (phaser, sr, { { "rate", 2 }, { "depth", 100 }, { "feedback", 0 } });
        const double freqs[] { 300, 600, 1200, 2400 };
        double widest = 0;
        for (const auto f : freqs)
        {
            const auto out = render (*b, sine (f, sr, 72000, 0.1f));
            double lo = 1e9, hi = 0;
            for (size_t i = 24000; i + 480 <= out.size(); i += 480) // 10 ms, whole periods
            {
                double e = 0;
                for (size_t j = i; j < i + 480; ++j)
                    e += (double) out[j] * out[j];
                e = std::sqrt (e / 480);
                lo = juce::jmin (lo, e);
                hi = juce::jmax (hi, e);
            }
            widest = juce::jmax (widest, dB (hi / juce::jmax (1e-9, lo)));
        }
        check (widest > 10, "Phaser: sweeps over time at depth 100: a tone's level moves " + str (widest, 1) + " dB");
    }
    {
        auto b = fresh (phaser, sr, { { "rate", 1 }, { "depth", 100 }, { "feedback", 1 } });
        const auto out = render (*b, noise (96000, 0.9f));
        check (allFinite (out) && peak (out) < 4, "Phaser: bounded with feedback on: peak " + str (peak (out)));
    }
}

void testChorus()
{
    constexpr double sr = 48000;
    {
        auto b = fresh (chorus, sr, { { "mix", 0 } });
        const auto in = noise (24000, 0.5f);
        Signal right;
        const auto out = render (*b, in, &right);
        const auto d = juce::jmax (maxDifference (out, in), maxDifference (right, in));
        check (d < 1e-6, "Chorus: mix 0 passes the input: difference " + sci (d));
    }
    {
        auto b = fresh (chorus, sr, { { "mix", 100 }, { "depth", 100 }, { "rate", 1 } });
        constexpr size_t period = 960; // an impulse every 20 ms
        auto in = silence (3.2, sr);
        for (size_t i = 0; i < in.size(); i += period)
            in[i] = 0.5f;
        const auto out = render (*b, in);
        double lo = 1e9, hi = 0, weakest = 1e9;
        for (size_t t = period * 10; t + period <= out.size(); t += period)
        {
            size_t best = 0;
            for (size_t i = 0; i < 720; ++i)
                if (std::abs (out[t + i]) > std::abs (out[t + best]))
                    best = i;
            weakest = juce::jmin (weakest, (double) std::abs (out[t + best]));
            const auto ms = 1000.0 * (double) best / sr;
            lo = juce::jmin (lo, ms);
            hi = juce::jmax (hi, ms);
        }
        // 0.1 ms under and 0.5 ms over are left for the group delay of the BBD's filters.
        check (weakest > 0.01 && lo >= 0.9 && hi <= 9.5, "Chorus: wet delay stays within 1-9 ms: " + str (lo) + " .. " + str (hi) + " ms");
        check (hi - lo > 0.5, "Chorus: the delay moves: by " + str (hi - lo) + " ms");
    }
    {
        auto b = fresh (chorus, sr);
        Signal right;
        const auto left = render (*b, sine (440, sr, 96000, 0.3f), &right);
        const auto d = maxDifference (left, right, 4800);
        check (d > 0.01, "Chorus: left differs from right: by " + str (d, 3));
    }
}

/** Level of a 1 kHz sine of amplitude 0.5 in 1 ms steps (one period each), after 1 s. */
std::pair<std::vector<double>, std::vector<double>> tremoloEnvelopes (const Settings& settings)
{
    auto b = fresh (tremolo, 48000, settings);
    Signal right;
    const auto left = render (*b, sine (1000, 48000, 48000 * 4, 0.5f), &right);
    const auto envelope = [] (const Signal& x)
    {
        std::vector<double> e;
        for (size_t i = 48000; i + 48 <= x.size(); i += 48)
        {
            double sum = 0;
            for (size_t j = i; j < i + 48; ++j)
                sum += (double) x[j] * x[j];
            e.push_back (std::sqrt (2 * sum / 48) / 0.5);
        }
        return e;
    };
    return { envelope (left), envelope (right) };
}

void testTremolo()
{
    for (const float rate : { 5.0f, 12.0f })
    {
        const auto e = tremoloEnvelopes ({ { "rate", rate }, { "depth", 60 } }).first;
        const auto lo = *std::min_element (e.begin(), e.end()), hi = *std::max_element (e.begin(), e.end());
        const auto middle = (lo + hi) / 2, margin = (hi - lo) / 4;
        std::vector<double> rises;
        bool low = false;
        for (size_t i = 0; i < e.size(); ++i)
        {
            if (e[i] < middle - margin)
                low = true;
            else if (low && e[i] > middle)
            {
                low = false;
                rises.push_back ((double) i - 1 + (middle - e[i - 1]) / juce::jmax (1e-12, e[i] - e[i - 1])); // in ms
            }
        }
        const auto period = rises.size() > 1 ? (rises.back() - rises.front()) / (double) (rises.size() - 1) : 0.0;
        checkNear (period, 1000.0 / rate, 2.0, "Tremolo: period at " + str (rate, 0) + " Hz (ms)");
        checkNear (lo, 0.4, 0.03, "Tremolo: quietest gain is 1 - depth at " + str (rate, 0) + " Hz");
        check (hi <= 1.5 && hi - lo > 0.4, "Tremolo: loudest gain " + str (hi, 3));
    }
    {
        const auto e = tremoloEnvelopes ({ { "depth", 100 }, { "shape", 100 } }).first;
        const auto lo = *std::min_element (e.begin(), e.end()), hi = *std::max_element (e.begin(), e.end());
        const auto atEnds = (double) std::count_if (e.begin(), e.end(), [&] (double v) { return v < lo + 0.1 * (hi - lo) || v > hi - 0.1 * (hi - lo); }) / (double) e.size();
        checkNear (lo, 0.0, 0.03, "Tremolo: depth 100 goes silent");
        check (atEnds > 0.7, "Tremolo: shape 100 is nearly square: " + str (100 * atEnds, 0) + " % of the time at the ends (a sine: 41 %)");
    }
    {
        auto b = fresh (tremolo, 48000, { { "depth", 0 } });
        const auto in = noise (48000, 0.5f);
        Signal right;
        const auto out = render (*b, in, &right);
        const auto d = juce::jmax (maxDifference (out, in), maxDifference (right, in));
        check (d < 1e-4, "Tremolo: depth 0 is transparent: difference " + sci (d));
    }
    {
        const auto mono = tremoloEnvelopes ({ { "stereo", 0 } }), stereo = tremoloEnvelopes ({ { "stereo", 1 } });
        const auto r = [] (const std::pair<std::vector<double>, std::vector<double>>& e)
        {
            return correlation (Signal (e.first.begin(), e.first.end()), Signal (e.second.begin(), e.second.end()));
        };
        check (r (mono) > 0.99, "Tremolo: mono moves both sides together: correlation " + str (r (mono), 3));
        check (r (stereo) < -0.9, "Tremolo: stereo puts the sides out of phase: correlation " + str (r (stereo), 3));
    }
}

//============================================================================== E. delay
/** 4 ms of 1 kHz under a Hann window. */
Signal burst (double sr, float a)
{
    Signal x ((size_t) samples (0.004, sr));
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = a * (float) ((0.5 - 0.5 * std::cos (twoPi * (double) i / (double) x.size())) * std::sin (twoPi * 1000.0 * (double) i / sr));
    return x;
}
struct Echo { double ms, gain; };
/** Where, between two times after the burst, the output looks most like it. */
Echo findEcho (const Signal& out, const Signal& shape, size_t start, double sr, double fromMs, double toMs)
{
    double own = 0, top = 0;
    size_t best = 0;
    for (const auto v : shape)
        own += (double) v * v;
    for (auto lag = (size_t) (fromMs * sr / 1000); lag < (size_t) (toMs * sr / 1000) && start + lag + shape.size() <= out.size(); ++lag)
    {
        double sum = 0;
        for (size_t i = 0; i < shape.size(); ++i)
            sum += (double) out[start + lag + i] * shape[i];
        if (std::abs (sum) > top)
        {
            top = std::abs (sum);
            best = lag;
        }
    }
    return { 1000.0 * (double) best / sr, top / own };
}
/** Settles on silence, plays a burst, returns what follows it (from the burst's first sample). */
Signal echoesOf (Block& b, double sr, double seconds)
{
    render (b, silence (1.5, sr));
    auto in = silence (seconds, sr);
    const auto shape = burst (sr, 0.25f);
    std::copy (shape.begin(), shape.end(), in.begin());
    return render (b, in);
}

void testDelay()
{
    for (const auto sr : { 44100.0, 96000.0 })
        for (const float time : { 100.0f, 350.0f })
        {
            auto b = fresh (delay, sr, { { "time", time }, { "repeat", 50 }, { "mix", 100 } });
            const auto out = echoesOf (*b, sr, 3.3 * time / 1000);
            const auto shape = burst (sr, 0.25f);
            const auto first = findEcho (out, shape, 0, sr, 8, 1.5 * time);
            const auto second = findEcho (out, shape, 0, sr, 1.5 * time, 2.5 * time);
            const auto where = str (time, 0) + " ms at " + str (sr / 1000, 1) + " kHz";
            checkNear (first.ms, time, 1.5, "Delay: first echo, " + where + " (ms)");
            // 50 % repeat is -6 dB; the loop's filter takes a little more each time round.
            const auto ratio = second.gain / juce::jmax (1e-9, first.gain);
            check (ratio > 0.25 && ratio < 0.6 && std::abs (second.ms - 2 * time) < 5,
                   "Delay: second echo about half the first, " + where + ": " + str (ratio, 3) + " at " + str (second.ms) + " ms");
        }

    {
        constexpr double sr = 48000;
        std::atomic<float> bpm { 120.0f };
        auto b = delay.make();
        set (*b, "note", 3);
        set (*b, "mix", 100);
        set (*b, "time", 200);
        b->tempo = &bpm;
        b->prepareBlock ({ sr, 64 });
        auto* d = dynamic_cast<DelayBlock*> (b.get());
        for (const float tempo : { 120.0f, 90.0f })
        {
            bpm = tempo;
            const auto expected = 60000.0 / tempo;
            const auto out = echoesOf (*b, sr, 0.9);
            checkNear (d->currentMs(), expected, 0.01, "Delay: 1/4 at " + str (tempo, 0) + " bpm is in effect (ms)");
            checkNear (findEcho (out, burst (sr, 0.25f), 0, sr, 8, 850).ms, expected, 1.5, "Delay: and is where the echo comes (ms)");
            render (*b, silence (3.0, sr));
        }
        const double beats[] { 0, 2, 1.5, 1, 2.0 / 3, 0.75, 0.5, 1.0 / 3, 0.25 };
        bpm = 100;
        juce::String wrong;
        for (int note = 0; note <= 8; ++note)
        {
            set (*b, "note", (float) note);
            render (*b, silence (0.05, sr));
            const auto expected = note == 0 ? 200.0 : juce::jlimit (20.0, 1000.0, beats[note] * 600.0);
            if (std::abs (d->currentMs() - expected) > 0.05)
                wrong << " " << note << ":" << d->currentMs();
        }
        check (wrong.isEmpty(), "Delay: every note value at 100 bpm gives its time, at most 1000 ms" + wrong);
        bpm = 300;
        set (*b, "note", 8);
        render (*b, silence (0.05, sr));
        checkNear (d->currentMs(), 50, 0.05, "Delay: 1/16 at 300 bpm (ms)");
    }
    {
        auto b = fresh (delay, 48000, { { "time", 120 }, { "repeat", 110 }, { "mix", 100 } });
        double top = peak (render (*b, noise (48000, 0.9f)));
        for (int s = 1; s < 30; ++s)
            top = juce::jmax (top, peak (render (*b, silence (1.0, 48000))));
        check (top < 2 && ! b->faulted.load(), "Delay: repeat 110 stays bounded for 30 s: peak " + str (top, 3));
    }
    {
        auto b = fresh (delay, 48000, { { "mix", 0 }, { "time", 50 }, { "repeat", 80 } });
        const auto in = noise (48000, 0.5f);
        Signal right;
        const auto out = render (*b, in, &right);
        const auto d = juce::jmax (maxDifference (out, in), maxDifference (right, in));
        check (d < 1e-6, "Delay: mix 0 is transparent: difference " + sci (d));
    }
    {
        auto b = fresh (delay, 48000, { { "time", 500 }, { "repeat", 90 }, { "mix", 100 } });
        render (*b, noise (48000, 0.5f));
        b->bypassed = true;
        render (*b, silence (0.1, 48000));
        b->bypassed = false;
        const auto after = peak (render (*b, silence (2.0, 48000)));
        check (after < 1e-4, "Delay: off and on again plays no old echoes: " + sci (after));
    }
}

//============================================================================== E. the second set of pedals
void testStudioCompressor()
{
    const auto level = [] (const Settings& settings, float a) { return dB (amplitude (steadySine (studio, settings, 1000, a), 1000, 48000, 24000)); };
    // Far above the threshold, 20 dB more in gives 20 / ratio more out. A long release keeps the ripple out of it.
    for (const float ratio : { 2.0f, 4.0f, 10.0f })
    {
        const Settings settings { { "threshold", -50 }, { "ratio", ratio }, { "attack", 1 }, { "release", 1000 } };
        checkNear (level (settings, 0.5f) - level (settings, 0.05f), 20.0 / ratio, 0.3, "Studio compressor: 20 dB more in at " + str (ratio, 0) + ":1 (dB out)");
    }
    checkNear (gainDbAt (studio, { { "threshold", -30 }, { "ratio", 20 } }, 1000, 0.01f), 0, 0.01, "Studio compressor: below the threshold nothing happens (dB)");
    checkNear (gainDbAt (studio, { { "threshold", -60 }, { "ratio", 20 }, { "blend", 0 } }, 1000, 0.5f), 0, 0.01, "Studio compressor: blend 0 is dry (dB)");

    // The attack: how long until 63 % of the final reduction is reached after a step
    constexpr double sr = 48000;
    for (const float attack : { 5.0f, 50.0f })
    {
        auto b = fresh (studio, sr, { { "threshold", -40 }, { "ratio", 4 }, { "attack", attack }, { "release", 1000 } });
        const auto out = render (*b, Signal (48000, 0.5f));
        const auto last = dB (out.back() / 0.5);
        size_t at = 0;
        while (at < out.size() && dB (out[at] / 0.5) > last * 0.632)
            ++at;
        checkNear (1000.0 * (double) at / sr, attack, attack * 0.05, "Studio compressor: attack " + str (attack, 0) + " ms (ms)");
        check (std::abs (dynamic_cast<StudioCompressorBlock&> (*b).gainDb.load() - last) < 0.05, "... and it reports its gain: " + str (last) + " dB");
    }
}

void testHighGain()
{
    const auto thd = [] (float gain, float a)
    {
        const auto out = steadySine (highGain, { { "gain", gain } }, 220, a);
        double sum = 0;
        for (int h = 2; h < 20; ++h)
            sum += juce::square (amplitude (out, 220.0 * h, 48000, 24000));
        return 100 * std::sqrt (sum) / amplitude (out, 220, 48000, 24000);
    };
    const auto low = thd (0, 0.01f), usual = thd (6, 0.01f), full = thd (10, 0.01f);
    check (low < 5 && usual > 20 && full >= usual, "High gain: quiet notes distort more with gain: " + str (low, 1) + " / " + str (usual, 1) + " / " + str (full, 1) + " %");
    const auto more = [] (float gain) { return gainDbAt (highGain, { { "gain", gain } }, 1000, 1e-5f); };
    checkNear (more (10) - more (0), 20 * std::log10 (30.0 * 15.0), 0.5, "High gain: the knob covers what its two stages have (dB)");
    const auto sweep = [] (const char* id, double f) { return gainDbAt (highGain, { { "gain", 0 }, { id, 10 } }, f, 1e-4f) - gainDbAt (highGain, { { "gain", 0 }, { id, 0 } }, f, 1e-4f); };
    const auto bass = sweep ("bass", 60), mid = sweep ("mid", 750), treble = sweep ("treble", 8000), aside = sweep ("bass", 3000);
    check (bass > 18 && mid > 23 && treble > 18 && std::abs (aside) < 1, "High gain: bass, mid and treble move " + str (bass, 1) + ", " + str (mid, 1) + " and " + str (treble, 1) + " dB, each in its place");
    const auto tight = [] (float t) { return gainDbAt (highGain, { { "gain", 0 }, { "tight", t } }, 82, 1e-4f); };
    check (tight (10) - tight (0) < -12, "High gain: tight takes out the lows in front: " + str (tight (10) - tight (0), 1) + " dB at 82 Hz");
    const auto loud = [] (const Kind& k) { return dB (rms (steadySine (k, {}, 220, 0.2f))); };
    check (std::abs (loud (highGain) - loud (distortion)) < 3, "High gain: about as loud as the distortion: " + str (loud (highGain), 1) + " / " + str (loud (distortion), 1) + " dB");
}

//============================================================================== The second set of pedals
double distortionOf (const Signal& out, double f)
{
    double sum = 0;
    for (int h = 2; h < 20 && h * f < 20000; ++h)
        sum += juce::square (amplitude (out, f * h, 48000, 24000));
    return 100 * std::sqrt (sum) / amplitude (out, f, 48000, 24000);
}

void testMoreDrives()
{
    const Cplx j (0, 1);
    const auto parallel = [] (Cplx a, Cplx b) { return a * b / (a + b); };
    {
        // Gain from the part values: 1 + feedback / (3.3k + (39 nF || (bass + 1 uF)))
        const auto expected = [&] (double rf, double bass, double f)
        {
            const auto s = j * twoPi * f;
            return std::abs (1.0 + parallel (rf, 1.0 / (s * 100e-12)) / (3.3e3 + parallel (1.0 / (s * 39e-9), bass + 1.0 / (s * 1e-6))));
        };
        const auto at = [] (float gain, float bass, double f) { return gainDbAt (transparent, { { "gain", gain }, { "bass", bass }, { "treble", 10 } }, f, 1e-5f); };
        checkNear (at (10, 10, 1000) - at (0, 10, 1000), dB (expected (1e6, 1, 1000) / expected (3289, 1, 1000)), 0.8, "Transparent: gain 10 versus 0 at 1 kHz, from the part values (dB)");
        checkNear (at (10, 0, 100) - at (10, 10, 100), dB (expected (1e6, 50e3, 100) / expected (1e6, 1, 100)), 0.8, "Transparent: bass 0 versus 10 at 100 Hz, in front of the clipping (dB)");
        const auto treble = [] (float t) { return gainDbAt (transparent, { { "gain", 0 }, { "treble", t } }, 4000, 1e-4f); };
        checkNear (treble (0) - treble (10), dB (std::abs ((1.0 + j * twoPi * 4000.0 * 1e-5) / (1.0 + j * twoPi * 4000.0 * 51e3 * 1e-8))), 0.5, "Transparent: treble 0 versus 10 at 4 kHz (dB)");
    }
    {
        // The tone stage's transfer function, worked out by hand
        const auto tone = [&] (double t, double f)
        {
            const auto sc = j * twoPi * f * 3.9e-9;
            const auto g1 = 1 / (1.8e3 + 10e3 * (1 - t)), g2 = 1 / (4.7e3 + 10e3 * t);
            return dB (std::abs ((1e-5 + sc * g1 / (g1 + g2 + sc)) / (1e-5 + sc * g2 / (g1 + g2 + sc))));
        };
        const auto at = [] (float t, double f) { return gainDbAt (gold, { { "gain", 0 }, { "treble", t } }, f, 1e-4f); };
        for (const auto f : { 200.0, 1000.0, 4000.0 })
            checkNear (at (10, f) - at (0, f), tone (1, f) - tone (0, f), 0.5, "Clean blend: treble 10 versus 0 at " + str (f, 0) + " Hz (dB)");
        const auto clean = distortionOf (steadySine (gold, { { "gain", 0 } }, 220, 0.2f), 220), dirty = distortionOf (steadySine (gold, { { "gain", 10 } }, 220, 0.2f), 220);
        check (clean < 1 && dirty > 5, "Clean blend: clean at gain 0, distorted at 10: " + str (clean) + " / " + str (dirty, 1) + " %");
        const auto loud = [] (float a) { return dB (amplitude (steadySine (gold, { { "gain", 5 } }, 220, a), 220, 48000, 24000)); };
        check (loud (0.8f) - loud (0.4f) > 2, "Clean blend: the clean path keeps growing when the diodes have stopped: " + str (loud (0.8f) - loud (0.4f)) + " dB for 6");
    }
    {
        double top = -200, where = 0;
        for (double f = 80; f <= 200; f += 4)
            if (const auto g = gainDbAt (blues, { { "gain", 0 } }, f, 1e-4f); g > top) { top = g; where = f; }
        check (where >= 112 && where <= 132, "Blues: lifts the lows around 120 Hz: " + str (where, 0) + " Hz, " + str (top - gainDbAt (blues, { { "gain", 0 } }, 60, 1e-4f), 1) + " dB over 60 Hz");
        const auto touch = [] (float a) { return distortionOf (steadySine (blues, { { "gain", 2 } }, 330, a), 330); };
        check (touch (0.02f) < 3 && touch (0.4f) > 10, "Blues: cleans up when played softly: " + str (touch (0.02f)) + " / " + str (touch (0.4f), 1) + " %");
        const auto dark = [] (float t) { return gainDbAt (blues, { { "gain", 0 }, { "tone", t } }, 4000, 1e-4f) - gainDbAt (blues, { { "gain", 0 }, { "tone", t } }, 300, 1e-4f); };
        check (dark (10) - dark (0) > 4, "Blues: tone brightens by " + str (dark (10) - dark (0), 1) + " dB");
    }
    {
        // 1 + 100 k / (4.7 k + 1 uF), 250 pF across
        const auto s = j * twoPi * 1000.0;
        const auto full = dB (std::abs (1.0 + parallel (1e5, 1.0 / (s * 250e-12)) / (4.7e3 + 1.0 / (s * 1e-6))));
        const auto at = [] (float d) { return gainDbAt (orange, { { "distortion", d } }, 1000, 1e-5f); };
        checkNear (at (10) - at (0), full, 0.8, "Transistor distortion: the knob's range at 1 kHz (dB)");
        const auto tone = [] (float t, double f) { return gainDbAt (orange, { { "distortion", 0 }, { "tone", t } }, f, 1e-5f); };
        check (tone (0, 4000) - tone (10, 4000) < -12 && tone (0, 100) - tone (10, 100) > 12, "Transistor distortion: tone goes from dark to bright: 4 kHz " + str (tone (0, 4000), 1) + " to " + str (tone (10, 4000), 1) + ", 100 Hz " + str (tone (0, 100), 1) + " to " + str (tone (10, 100), 1) + " dB");
        const auto out = steadySine (orange, {}, 220, 0.1f);
        check (distortionOf (out, 220) > 15, "Transistor distortion: distorts at the default: " + str (distortionOf (out, 220), 1) + " %");
    }
    {
        const auto at = [] (float s, float t, double f) { return gainDbAt (opAmpFuzz, { { "sustain", s }, { "tone", t } }, f, 1e-5f); };
        check (at (10, 5, 500) - at (0, 5, 500) > 35, "Op-amp fuzz: sustain adds " + str (at (10, 5, 500) - at (0, 5, 500), 1) + " dB");
        const auto middle = at (3, 5, 800), sides = juce::jmin (at (3, 0, 800), at (3, 10, 800));
        check (middle < sides, "Op-amp fuzz: the middle of the tone knob scoops: " + str (middle, 1) + " under " + str (sides, 1) + " dB");
        const auto loud = [] (float a) { return dB (amplitude (steadySine (opAmpFuzz, { { "sustain", 10 } }, 200, a), 200, 48000, 24000)); };
        check (std::abs (loud (0.3f) - loud (0.03f)) < 3, "Op-amp fuzz: at full sustain the level hardly follows the input (+20 dB in): " + str (loud (0.3f) - loud (0.03f)) + " dB out");
    }
    {
        const auto at = [] (double f) { return gainDbAt (trebleBoost, { { "boost", 10 } }, f, 1e-5f); };
        check (at (4000) - at (100) > 18, "Treble booster: 4 kHz is " + str (at (4000) - at (100), 1) + " dB over 100 Hz");
        const auto volts = at (5000) + 7.96; // without the 0.4 that evens out the loudness
        check (volts > 27 && volts < 40, "Treble booster: gain at 5 kHz behind a pickup's 10 k: " + str (volts, 1) + " dB");
        const auto out = steadySine (trebleBoost, { { "boost", 10 } }, 1000, 0.05f);
        const auto second = dB (amplitude (out, 2000, 48000, 24000) / amplitude (out, 1000, 48000, 24000));
        check (second > -30, "Treble booster: clips unevenly, 2nd harmonic " + str (second, 1) + " dB");
    }
    const auto loud = [] (const Kind& k) { return dB (rms (steadySine (k, {}, 220, 0.2f))); };
    for (const auto* k : { &transparent, &gold, &blues, &orange, &opAmpFuzz })
        check (std::abs (loud (*k) - loud (distortion)) < 3, juce::String (k->name) + ": about as loud as the op-amp distortion: " + str (loud (*k), 1) + " / " + str (loud (distortion), 1) + " dB");
    std::cout << "  treble booster " << loud (trebleBoost) << " dB, 808 " << loud (overdrive) << " dB\n";
}

void testTonePedals()
{
    checkNear (gainDbAt (boost, { { "level", 24 } }, 1000, 0.05f), 24, 0.05, "Clean boost: 24 is 24 dB");
    check (distortionOf (steadySine (boost, { { "level", 24 }, { "bass", 12 } }, 220, 0.5f), 220) < 0.01, "Clean boost: does not distort");
    check (gainDbAt (boost, { { "level", 0 }, { "bass", 12 } }, 60, 0.05f) > 10 && gainDbAt (boost, { { "level", 0 }, { "treble", -12 } }, 8000, 0.05f) < -10, "Clean boost: bass and treble work");
    for (size_t i = 0; i < 7; ++i)
    {
        const auto f = GraphicEqBlock::centres[i];
        const auto* id = graphic.params[i].id;
        const auto up = gainDbAt (graphic, { { id, 12 } }, f, 0.05f), down = gainDbAt (graphic, { { id, -12 } }, f, 0.05f), aside = gainDbAt (graphic, { { id, 12 } }, i < 4 ? f * 8 : f / 8, 0.05f);
        check (std::abs (up - 12) < 0.2 && std::abs (down + 12) < 0.2 && std::abs (aside) < 1, "Graphic EQ " + str (f, 0) + " Hz: " + str (up) + " / " + str (down) + " dB, three octaves away " + str (aside) + " dB");
    }
    const auto at = [] (float body, float top, double f) { return gainDbAt (acoustic, { { "body", body }, { "top", top } }, f, 0.05f); };
    check (at (5, 5, 750) < at (5, 5, 105) - 8 && at (10, 5, 105) - at (0, 5, 105) > 6 && at (5, 10, 9000) - at (5, 0, 9000) > 10, "Acoustic: less middle, body and top lift the ends");
    checkNear (gainDbAt (volume, {}, 1000, 0.1f), 0, 0.01, "Volume pedal: all the way down leaves the sound alone (dB)");
    check (rms (steadySine (volume, { { "position", 0 } }, 1000, 0.5f)) < 1e-6, "Volume pedal: up is silence");
    checkNear (gainDbAt (volume, { { "position", 50 } }, 1000, 0.1f), -18.06, 0.1, "Volume pedal: half way (dB)");
}

/** The strongest frequency near f, and how much is there. */
std::pair<double, double> strongest (const Signal& x, double f, double range = 0.03)
{
    double best = f, top = 0;
    for (double g = f * (1 - range); g <= f * (1 + range); g += 0.5)
    {
        Cplx sum = 0;
        for (size_t i = 0; i < 24000; ++i)
            sum += (double) x[i] * (0.5 - 0.5 * std::cos (twoPi * (double) i / 24000)) * std::polar (1.0, -twoPi * g * (double) i / 48000);
        if (std::abs (sum) > top) { top = std::abs (sum); best = g; }
    }
    return { best, top / 6000 };
}

Signal chord (std::initializer_list<double> notes, int n, float a)
{
    Signal x ((size_t) n, 0.0f);
    for (const auto f : notes)
    {
        const auto one = sine (f, 48000, n, a);
        for (size_t i = 0; i < x.size(); ++i)
            x[i] += one[i];
    }
    return x;
}

void testPitchPedals()
{
    {
        // Count the instantaneous frequency from zero crossings of a 1 kHz sine
        const auto out = steadySine (vibrato, { { "rate", 4 }, { "depth", 50 } }, 1000, 0.5f);
        double low = 1e9, high = 0, last = -1;
        std::vector<double> crossings;
        for (size_t i = 1; i < out.size(); ++i)
            if (out[i - 1] < 0 && out[i] >= 0)
                crossings.push_back ((double) i - out[i] / (out[i] - out[i - 1]));
        for (size_t i = 10; i < crossings.size(); ++i)
        {
            last = 10 * 48000 / (crossings[i] - crossings[i - 10]);
            low = juce::jmin (low, last);
            high = juce::jmax (high, last);
        }
        checkNear (1200 * std::log2 (high / 1000), 50, 3, "Vibrato: up by the depth (cents)");
        checkNear (1200 * std::log2 (low / 1000), -50, 3, "Vibrato: and down (cents)");
        check (rms (steadySine (vibrato, { { "depth", 0 } }, 1000, 0.5f)) > 0.35, "Vibrato: depth 0 leaves the sound");
    }
    for (const auto notes : { std::vector<double> { 110 }, { 330 }, { 880 }, { 110, 165, 220, 277 }, { 196, 247, 294, 392 } })
    {
        Signal in (72000, 0.0f);
        for (const auto f : notes)
        {
            const auto one = sine (f, 48000, 72000, 0.1f);
            for (size_t i = 0; i < in.size(); ++i) in[i] += one[i];
        }
        for (const auto* id : { "sub", "up" })
        {
            const auto factor = juce::String (id) == "sub" ? 0.5 : 2.0;
            auto b = fresh (octaver, 48000, { { "dry", 0 }, { "sub", 0 }, { "up", 0 }, { id, 100 } });
            const auto out = slice (render (*b, in), 24000, 48000);
            juce::String found;
            bool good = true;
            double wanted = 0;
            for (const auto f : notes)
            {
                const auto a = amplitude (out, f * factor, 48000, 48000);
                found << " " << str (dB (a / 0.1), 1);
                good = good && dB (a / 0.1) > -7 && dB (a / 0.1) < 5;
                wanted += a * a / 2;
            }
            const auto rest = dB (std::sqrt (juce::jmax (1e-20, rms (out) * rms (out) - wanted)) / std::sqrt (wanted));
            check (good && rest < (notes.size() == 1 ? -20 : -8), "Octaver " + juce::String (id) + ", " + juce::String ((int) notes.size()) + " notes from " + str (notes[0], 0) + " Hz: each an octave away at" + found + " dB, everything else " + str (rest, 1) + " dB");
        }
    }
    {
        // How soon the octave below is there
        auto b = fresh (octaver, 48000, { { "dry", 0 }, { "sub", 100 } });
        render (*b, silence (0.2, 48000));
        const auto out = render (*b, sine (165, 48000, 24000, 0.2f));
        const auto full = peak (out, 12000);
        size_t at = 0;
        while (at < out.size() && std::abs (out[at]) < full / 2) ++at;
        check (at < 48 * 25, "Octaver: half as loud as it gets after " + str ((double) at / 48, 1) + " ms");
    }
    for (int i = 0; i < 8; ++i)
    {
        const auto ratio = std::pow (2.0, PitchBlock::semitones[(size_t) i] / 12.0);
        juce::String found;
        bool good = true;
        for (const auto f : { 110.0, 440.0, 1000.0 })
        {
            auto b = fresh (pitch, 48000, { { "interval", (float) i } });
            const auto out = slice (render (*b, sine (f, 48000, 72000, 0.3f)), 24000, 48000);
            const auto [g, a] = strongest (out, f * ratio);
            const auto cents = 1200 * std::log2 (g / (f * ratio));
            found << " " << str (cents, 0) << "c " << str (dB (a / 0.3), 1) << "dB";
            good = good && std::abs (cents) < 15 && dB (a / 0.3) > -3;
        }
        check (good, "Pitch pedal " + PitchBlock().param ("interval")->choices[i] + ", 110/440/1000 Hz:" + found);
    }
    for (const auto interval : { 6.0f, 1.0f, 5.0f })
    {
        const auto ratio = std::pow (2.0, PitchBlock::semitones[(size_t) interval] / 12.0);
        auto b = fresh (pitch, 48000, { { "interval", interval } });
        const auto out = slice (render (*b, chord ({ 110, 165, 220, 277 }, 72000, 0.1f)), 24000, 48000);
        juce::String found;
        bool good = true;
        for (const auto f : { 110.0, 165.0, 220.0, 277.0 })
        {
            const auto a = dB (strongest (out, f * ratio).second / 0.1);
            found << " " << str (a, 1);
            good = good && a > -9;
        }
        check (good, "Pitch pedal " + PitchBlock().param ("interval")->choices[(int) interval] + ", a chord: every note arrives," + found + " dB");
    }
    {
        auto b = fresh (pitch, 48000, { { "position", 0 } });
        const auto in = noise (4800, 0.3f, 9);
        check (maxDifference (render (*b, in), in) < 1e-6, "Pitch pedal: at rest it is the sound itself, without delay");
        auto c = fresh (pitch, 48000, {});
        render (*c, silence (0.2, 48000));
        const auto out = render (*c, sine (440, 48000, 9600, 0.3f));
        size_t at = 0;
        while (at < out.size() && std::abs (out[at]) < 0.15f) ++at;
        check (at < 48 * 25, "Pitch pedal: an octave up starts after " + str ((double) at / 48, 1) + " ms");
    }
}

void testFlanger()
{
    constexpr double sr = 48000;
    // Standing still, dry and delayed cancel where the delay is half a period
    for (auto [manual, ms] : { std::pair { 0.0f, 10.0 }, { 100.0f, 0.5 } })
    {
        auto b = fresh (flanger, sr, { { "depth", 0 }, { "manual", manual }, { "feedback", 0 } });
        auto in = silence (0.1, sr);
        in[0] = 0.01f;
        const auto h = render (*b, in);
        const auto notch = 500.0 / ms;
        double deepest = 1e9, at = 0;
        for (double f = notch * 0.7; f < notch * 1.3; f *= 1.001)
            if (const auto m = magnitude (h, f, sr); m < deepest)
            {
                deepest = m;
                at = f;
            }
        check (std::abs (at / notch - 1) < 0.02 && dB (deepest / magnitude (h, 2 * notch, sr)) < -25,
               "Flanger: manual " + str (manual, 0) + " puts the first notch at " + str (at, 1) + " Hz, as " + str (ms, 1) + " ms should");
    }
    const auto resonant = [] (float feedback) { return gainDbAt (flanger, { { "depth", 0 }, { "manual", 100 }, { "feedback", feedback } }, 2000, 0.001f) - gainDbAt (flanger, { { "depth", 0 }, { "manual", 100 }, { "feedback", feedback } }, 1000, 0.001f); };
    check (resonant (80) - gainDbAt (flanger, { { "depth", 0 }, { "manual", 100 }, { "feedback", 0 } }, 2000, 0.001f) > 5, "Flanger: feedback sharpens the peaks");
    auto b = fresh (flanger, sr, { { "rate", 2 }, { "depth", 100 } });
    const auto out = render (*b, sine (1000, sr, 72000, 0.1f));
    double lo = 1e9, hi = 0;
    for (size_t i = 24000; i + 480 <= out.size(); i += 480)
    {
        const auto e = rms (slice (out, i, 480));
        lo = juce::jmin (lo, e);
        hi = juce::jmax (hi, e);
    }
    check (dB (hi / juce::jmax (1e-9, lo)) > 10, "Flanger: the comb moves: a tone's level by " + str (dB (hi / juce::jmax (1e-9, lo)), 1) + " dB");
}

void testDigitalDelay()
{
    for (const auto sr : { 44100.0, 96000.0 })
    {
        auto b = fresh (digital, sr, { { "time", 1500 }, { "repeat", 50 }, { "mix", 100 }, { "tone", 16000 } });
        const auto out = echoesOf (*b, sr, 3.3);
        const auto first = findEcho (out, burst (sr, 0.25f), 0, sr, 8, 2200), second = findEcho (out, burst (sr, 0.25f), 0, sr, 2300, 3200);
        checkNear (first.ms, 1500, 0.1, "Digital delay: first echo at " + str (sr / 1000, 1) + " kHz (ms)");
        check (std::abs (first.gain - 2 * 0.5) < 0.03 && std::abs (second.gain / first.gain - 0.5) < 0.02 && std::abs (second.ms - 3000) < 0.2,
               "Digital delay: the echoes keep their sound: " + str (first.gain, 3) + ", then " + str (second.gain, 3));
    }
    {
        constexpr double sr = 48000;
        auto b = fresh (digital, sr, { { "time", 200 }, { "repeat", 60 }, { "mix", 100 }, { "pingPong", 1 } });
        render (*b, silence (0.1, sr));
        auto in = silence (0.9, sr);
        const auto shape = burst (sr, 0.25f);
        std::copy (shape.begin(), shape.end(), in.begin());
        Signal right;
        const auto left = render (*b, in, &right);
        const auto around = [] (const Signal& x, double ms) { return peak (x, (size_t) samples ((ms - 5) / 1000, 48000), (size_t) samples ((ms + 10) / 1000, 48000)); };
        check (around (left, 200) > 0.1 && around (right, 200) < 1e-4 && around (right, 400) > 0.06 && around (left, 400) < 1e-4 && around (left, 600) > 0.03,
               "Digital delay: ping-pong goes left, right, left");
    }
    {
        std::atomic<float> bpm { 60.0f };
        auto b = digital.make();
        set (*b, "note", 1);
        b->tempo = &bpm;
        b->prepareBlock ({ 48000, 64 });
        checkNear (dynamic_cast<DigitalDelayBlock&> (*b).currentMs(), 2000, 0.01, "Digital delay: 1/2 at 60 bpm fits (ms)");
    }
    {
        auto b = fresh (digital, 48000, { { "time", 120 }, { "repeat", 100 }, { "mix", 100 }, { "tone", 16000 } });
        double top = peak (render (*b, noise (96000, 0.9f)));
        for (int s = 1; s < 20; ++s)
            top = juce::jmax (top, peak (render (*b, silence (1.0, 48000))));
        check (top <= 2 && ! b->faulted.load(), "Digital delay: repeat 100 stays bounded: peak " + str (top, 3));
        b->bypassed = true;
        render (*b, silence (0.1, 48000));
        b->bypassed = false;
        const auto after = peak (render (*b, silence (0.5, 48000)));
        check (after < 1e-4, "Digital delay: off and on again plays no old echoes: " + sci (after));
    }
    {
        auto b = fresh (digital, 48000, { { "mix", 0 }, { "pingPong", 1 } });
        const auto in = noise (48000, 0.5f);
        Signal right;
        const auto out = render (*b, in, &right);
        check (juce::jmax (maxDifference (out, in), maxDifference (right, in)) < 1e-6, "Digital delay: mix 0 is transparent");
    }
}

//============================================================================== E. reverb
void bandPass (Signal& x, double f, double sr)
{
    const auto w = twoPi * f / sr, alpha = std::sin (w) / 4.0; // Q = 2
    const auto a0 = 1 + alpha, a1 = -2 * std::cos (w), a2 = 1 - alpha;
    for (int pass = 0; pass < 2; ++pass)
    {
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        for (auto& v : x)
        {
            const auto in = (double) v;
            const auto out = (alpha * (in - x2) - a1 * y1 - a2 * y2) / a0;
            x2 = x1;
            x1 = in;
            y2 = y1;
            y1 = out;
            v = (float) out;
        }
    }
}
/** RT60 in one band: Schroeder's backward integration, the slope from -5 to -35 dB. 0 if it never gets there. */
double rt60 (Signal l, Signal r, double band, double sr)
{
    bandPass (l, band, sr);
    bandPass (r, band, sr);
    std::vector<double> energy (l.size() + 1, 0.0);
    for (size_t i = l.size(); i-- > 0;)
        energy[i] = energy[i + 1] + (double) l[i] * l[i] + (double) r[i] * r[i];
    if (energy[0] <= 0)
        return 0;
    size_t from = 0, to = 0;
    for (size_t i = 0; i < l.size() && to == 0; ++i)
    {
        const auto level = 10 * std::log10 (juce::jmax (1e-30, energy[i] / energy[0]));
        if (from == 0 && level < -5)
            from = i;
        if (level < -35)
            to = i;
    }
    return to > from ? 2.0 * (double) (to - from) / sr : 0.0;
}
std::pair<Signal, Signal> reverbImpulse (double sr, float decay, float tone, double seconds)
{
    auto b = fresh (reverb, sr, { { "decay", decay }, { "tone", tone }, { "mix", 100 }, { "preDelay", 0 } });
    render (*b, silence (0.3, sr));
    auto in = silence (seconds, sr);
    in[0] = 0.5f;
    Signal right;
    auto left = render (*b, in, &right);
    return { std::move (left), std::move (right) };
}

void testReverb()
{
    for (const auto sr : { 48000.0, 96000.0 })
        for (const float decay : { 1.0f, 2.0f, 5.0f })
        {
            const auto h = reverbImpulse (sr, decay, 6000, 1.5 * decay + 0.5);
            checkNear (rt60 (h.first, h.second, 500, sr), decay, 0.25 * decay, "Reverb: RT60 at 500 Hz, " + str (sr / 1000, 0) + " kHz (s)");
        }
    {
        const auto dull = reverbImpulse (48000, 3, 2000, 5), bright = reverbImpulse (48000, 3, 12000, 5);
        const auto a = rt60 (dull.first, dull.second, 6000, 48000), b = rt60 (bright.first, bright.second, 6000, 48000);
        check (a > 0 && a < 0.75 * b, "Reverb: a lower tone makes 6 kHz die sooner: " + str (a) + " s at tone 2000, " + str (b) + " s at 12000");

        const auto r = correlation (slice (bright.first, 4800, 67200), slice (bright.second, 4800, 67200));
        check (std::abs (r) < 0.5 && peak (bright.first, 4800) > 1e-5, "Reverb: left and right are decorrelated: " + str (r, 3));
    }
    {
        auto b = fresh (reverb, 48000, { { "mix", 0 } });
        const auto in = noise (48000, 0.5f);
        Signal right;
        const auto out = render (*b, in, &right);
        const auto d = juce::jmax (maxDifference (out, in), maxDifference (right, in));
        check (d < 1e-6, "Reverb: mix 0 is transparent: difference " + sci (d));
    }
    {
        auto b = fresh (reverb, 48000, { { "decay", 10 }, { "mix", 100 }, { "preDelay", 200 } });
        render (*b, noise (48000, 0.5f));
        b->bypassed = true;
        render (*b, silence (0.1, 48000));
        b->bypassed = false;
        const auto after = peak (render (*b, silence (2.0, 48000)));
        check (after < 1e-4, "Reverb: off and on again leaves no old tail: " + sci (after));
    }
    {
        auto b = fresh (reverb, 48000, { { "decay", 10 }, { "mix", 100 } });
        double top = 0, middle = 0, end = 0;
        for (int s = 0; s < 30; ++s)
        {
            const auto p = peak (render (*b, noise (48000, 0.9f, 100 + s)));
            top = juce::jmax (top, p);
            if (s >= 15 && s < 20)
                middle = juce::jmax (middle, p);
            if (s >= 25)
                end = juce::jmax (end, p);
        }
        check (top < 8 && end < 1.5 * middle && ! b->faulted.load(),
               "Reverb: 30 s of loud noise at decay 10 stays bounded: peak " + str (top) + ", 15-20 s " + str (middle) + ", 25-30 s " + str (end));
    }
}

//============================================================================== F. session
void testEffectSession()
{
    Engine e;
    e.start ({ 48000, 64 });
    {
        Session s (e);
        loadFileChain (s);

        const auto od = s.add (BlockType::overdrive, s.usualPlace (BlockType::overdrive));
        const auto echo = s.add (BlockType::delay, s.usualPlace (BlockType::delay));
        check (s.blocks().size() == 6 && s.indexOf (od) == 1 && s.blocks()[2]->type == BlockType::nam,
               "An overdrive usually goes in front of the amp: index " + juce::String (s.indexOf (od)) + " of gate, drive, NAM, EQ, IR");
        check (s.indexOf (echo) == 5, "A delay usually goes at the end: index " + juce::String (s.indexOf (echo)));
        int amp = -1;
        for (size_t i = 0; i < s.blocks().size() && amp < 0; ++i)
            if (s.blocks()[i]->type == BlockType::nam)
                amp = (int) i;
        for (const auto* k : allKinds)
        {
            const auto place = s.usualPlace (k->type);
            const auto inFront = k == &compressor || k == &studio || k == &wah || k->isDrive || k == &boost || k == &acoustic || k == &octaver || k == &pitch || k == &volume;
            check (place == (inFront ? amp : -1), juce::String (k->name) + ": usual place " + juce::String (place));
        }

        auto* drive = s.find (od).get();
        check (s.chainLatencySamples() == drive->latencySamples(), "An overdrive's latency is counted: " + juce::String (s.chainLatencySamples())
                                                                       + " = " + juce::String (drive->latencySamples()) + " samples");
        s.remove (od);
        s.remove (echo);

        std::map<BlockType, std::vector<float>> wanted;
        int added = 0;
        for (const auto* k : allKinds)
        {
            const auto uid = s.add (k->type);
            auto b = s.find (uid);
            if (b != nullptr && b->type == k->type && b->displayName() == k->name)
                ++added;
            s.move (uid, 0);
            check (s.indexOf (uid) == 0, juce::String (k->name) + ": is added and can be moved");
            for (auto& p : b->params)
            {
                const auto v = p->toggle ? 1.0f - p->defaultValue
                             : p->id == "note" ? 5.0f
                             : p->min + 0.73f * (p->max - p->min);
                p->set (v);
                wanted[k->type].push_back (v);
            }
            if (k == &phaser)
                s.setBypassed (uid, true);
        }
        check (added == (int) std::size (allKinds), "All types can be added: " + juce::String (added));

        const auto saved = s.toTree();
        loadFileChain (s);
        check (s.fromTree (saved) && s.toTree().isEquivalentTo (saved), "A chain with every effect round-trips through toTree / fromTree");
        for (const auto* k : allKinds)
        {
            BlockPtr found;
            for (auto& b : s.blocks())
                if (b->type == k->type)
                    found = b;
            bool same = found != nullptr && found->params.size() == wanted[k->type].size() && found->bypassed.load() == (k == &phaser);
            for (size_t i = 0; same && i < found->params.size(); ++i)
                same = std::abs (found->params[i]->get() - wanted[k->type][i]) < 1e-4f;
            check (same, juce::String (k->name) + ": parameter values are restored");
        }

        // Two lanes: the one without the drive waits for the other.
        loadFileChain (s);
        const auto mix = s.split();
        const auto inA = s.add (BlockType::overdrive, s.usualPlace (BlockType::overdrive, Lane::a), Lane::a);
        const auto latency = s.find (inA)->latencySamples();
        const auto m = s.mixer();
        check (m != nullptr && m->uid == mix && m->delayOf (0) == 0 && m->delayOf (1) == latency,
               "A drive in lane A holds lane B back by its latency: " + juce::String (m != nullptr ? m->delayOf (1) : -1) + " = " + juce::String (latency));
        check (s.chainLatencySamples() == latency, "... and it counts once in the chain: " + juce::String (s.chainLatencySamples()));
        s.remove (inA);
        const auto inB = s.add (BlockType::overdrive, s.usualPlace (BlockType::overdrive, Lane::b), Lane::b);
        check (m != nullptr && m->delayOf (0) == s.find (inB)->latencySamples() && m->delayOf (1) == 0, "A drive in lane B holds lane A back");
        s.setBypassed (inB, true);
        check (m != nullptr && m->delayOf (0) == 0 && s.chainLatencySamples() == 0, "Switched off, it adds no latency");
    }
    e.stop();
}

//============================================================================== G. CPU
void testCpu()
{
    constexpr double sr = 48000;
    constexpr int block = 64;
    auto in = sine (196, sr, block * 1500, 0.2f);
    const auto hiss = noise ((int) in.size(), 0.02f, 4);
    for (size_t i = 0; i < in.size(); ++i)
        in[i] += hiss[i];

    for (const auto* k : allKinds)
    {
        auto b = fresh (*k, sr);
        if (k->isDrive) // the hardest setting
            b->params[0]->set (b->params[0]->max);
        Signal l = in, r = in;
        std::vector<double> times;
        times.reserve (in.size() / block);
        for (size_t pos = 0; pos + block <= in.size(); pos += block)
        {
            float* ch[] { l.data() + pos, r.data() + pos };
            juce::AudioBuffer<float> view (ch, 2, block);
            const auto start = juce::Time::getHighResolutionTicks();
            b->processBlock (view);
            times.push_back (juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - start));
        }
        std::sort (times.begin(), times.end());
        const auto budget = block / sr;
        const auto median = 100 * times[times.size() / 2] / budget;
        const auto p999 = 100 * times[(size_t) ((double) times.size() * 0.999)] / budget;
        check (median < 15, juce::String (k->name).paddedRight (' ', 20) + "48 kHz / 64: median " + str (median) + " %, 99.9th percentile " + str (p999) + " % of real time");
    }
}
} // namespace

void testEffects()
{
    testParameters();
    testRobustness();
    testAllocations();
    testBlockSizes();
    testKnobJumps();
    testOverdrive();
    testDistortion();
    testSustainer();
    testFuzz();
    testDriveCommon();
    testDriveLatency();
    testCompressor();
    testWah();
    testPhaser();
    testChorus();
    testTremolo();
    testDelay();
    testStudioCompressor();
    testHighGain();
    testMoreDrives();
    testTonePedals();
    testPitchPedals();
    testFlanger();
    testDigitalDelay();
    testReverb();
    testEffectSession();
    testCpu();
}
