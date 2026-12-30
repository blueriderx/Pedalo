// The built-in amps and cabinets, measured from outside.
#include "Harness.h"
#include "engine/Amps.h"
#include "engine/Engine.h"
#include "session/Session.h"
#include "session/FactoryPresets.h"

namespace
{
using Signal = std::vector<float>;
using Settings = std::vector<std::pair<const char*, float>>;
constexpr double twoPi = juce::MathConstants<double>::twoPi;

juce::String str (double v, int digits = 1) { return juce::String (v, digits); }

double rms (const Signal& x, size_t from = 0)
{
    double e = 0;
    for (size_t i = from; i < x.size(); ++i)
        e += (double) x[i] * x[i];
    return std::sqrt (e / (double) std::max<size_t> (1, x.size() - from));
}
double peak (const Signal& x, size_t from = 0)
{
    double p = 0;
    for (size_t i = from; i < x.size(); ++i)
        p = juce::jmax (p, (double) std::abs (x[i]));
    return p;
}

template <typename B>
std::shared_ptr<B> fresh (const Settings& settings, double sr = 48000, int block = 64)
{
    auto b = std::make_shared<B>();
    for (auto& [id, v] : settings)
        b->param (id)->set (v);
    b->prepareBlock ({ sr, block });
    return b;
}

/** An open E chord, plucked (Karplus-Strong) twice a second; peaks at the given level. */
Signal guitar (double sr, double seconds, float level)
{
    Signal out ((size_t) (sr * seconds));
    int seed = 1;
    for (double start = 0; start < seconds; start += 0.5)
        for (auto f : { 82.41, 123.47, 164.81, 207.65, 246.94, 329.63 })
        {
            const auto period = (size_t) (sr / f);
            auto string = noise ((int) period, 1.0f, ++seed);
            for (size_t i = (size_t) (start * sr), k = 0; i < juce::jmin (out.size(), (size_t) ((start + 0.5) * sr)); ++i, k = (k + 1) % period)
            {
                out[i] += string[k];
                string[k] = 0.498f * (string[k] + string[(k + 1) % period]);
            }
        }
    const auto p = (float) peak (out);
    for (auto& x : out)
        x *= level / p;
    return out;
}

double thd (const Signal& x, double f, double sr, int tail)
{
    const auto one = amplitude (x, f, sr, tail);
    double sum = 0;
    for (int h = 2; h * f < 20000; ++h)
        sum += juce::square (amplitude (x, h * f, sr, tail));
    return std::sqrt (sum) / one;
}

/** The tone stack solved node by node, without the closed formula that the amp uses. */
std::complex<double> toneStack (double f, double t, double m, double l, double r1, double r2, double r3, double r4, double c1, double c2, double c3)
{
    using C = std::complex<double>;
    const C s (0, twoPi * f);
    const auto wire = 1e-3;
    // Nodes: 0 top of the treble pot, 1 behind the slope resistor, 2 treble pot to bass pot, 3 bass pot to mid pot, 4 wiper of the mid pot, 5 output
    std::array<std::array<C, 7>, 6> a {};
    const auto join = [&a] (int p, int q, C y) { a[(size_t) p][(size_t) p] += y; a[(size_t) q][(size_t) q] += y; a[(size_t) p][(size_t) q] -= y; a[(size_t) q][(size_t) p] -= y; };
    const auto toInput = [&a] (int p, C y) { a[(size_t) p][(size_t) p] += y; a[(size_t) p][6] += y; };
    toInput (0, s * c1);
    toInput (1, 1 / r4);
    join (1, 2, s * c2);
    join (1, 4, s * c3);
    join (0, 5, 1 / juce::jmax (wire, (1 - t) * r1));
    join (5, 2, 1 / juce::jmax (wire, t * r1));
    join (2, 3, 1 / juce::jmax (wire, l * r2));
    join (3, 4, 1 / juce::jmax (wire, (1 - m) * r3));
    a[4][4] += 1 / juce::jmax (wire, m * r3);
    for (size_t p = 0; p < 6; ++p)
        for (size_t row = 0; row < 6; ++row)
            if (row != p)
            {
                const auto k = a[row][p] / a[p][p];
                for (size_t c = p; c < 7; ++c)
                    a[row][c] -= k * a[p][c];
            }
    return a[5][6] / a[5][5];
}

const juce::StringArray& ampNames() { static const auto n = AmpBlock().param ("model")->choices; return n; }

void testAmps()
{
    check (ampNames().size() == AmpBlock::numModels, "Amps: " + ampNames().joinIntoString (", "));
    const auto playing = guitar (48000, 3, 0.3f);

    for (int m = 0; m < AmpBlock::numModels; ++m)
    {
        const auto name = ampNames()[m];
        const auto model = (float) m;

        // Survival
        {
            bool fine = true;
            double loudest = 0, left = 0, idle = 0;
            for (auto sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
                for (int config = 0; config < 3; ++config)
                {
                    auto b = std::make_shared<AmpBlock>();
                    for (auto& p : b->params)
                        if (config > 0 && p->id != "level")
                            p->set (config == 1 ? p->min : p->max);
                    b->param ("model")->set (model);
                    b->prepareBlock ({ sr, 64 });
                    idle = juce::jmax (idle, peak (run (*b, Signal ((size_t) (sr * 0.2)), 64)));
                    for (auto& in : { noise ((int) (sr * 0.3), 1.0f), sine (100, sr, (int) (sr * 0.3), 1.0f) })
                    {
                        const auto out = run (*b, in, 64);
                        loudest = juce::jmax (loudest, peak (out));
                        for (auto x : out)
                            fine = fine && std::isfinite (x);
                    }
                    left = juce::jmax (left, peak (run (*b, Signal ((size_t) (sr * 1.5)), 64), (size_t) (sr * 1.4)));
                    fine = fine && ! b->faulted;
                }
            check (fine && loudest < 4, name + ": finite at 44.1-192 kHz with every knob at default, 0 and 10; peak " + str (loudest, 2));
            check (idle < 1e-4 && left < 1e-3, name + ": silent without input (" + juce::String (idle, 7) + ") and again 1.4 s after loud input (" + juce::String (left, 7) + ")");
        }

        // Loudness, as normalised NAM models have it
        {
            auto amp = fresh<AmpBlock> ({ { "model", model } });
            checkNear (dB (rms (run (*amp, playing, 64), 24000)), -18, 1.5, name + ": as loud as a normalised NAM model, dB RMS");
        }

        // Distortion
        {
            const auto measure = [&] (float gain, float level)
            { return 100 * thd (run (*fresh<AmpBlock> ({ { "model", model }, { "gain", gain } }), sine (220, 48000, 48000, level), 64), 220, 48000, 24000); };
            const auto soft = measure (2, 0.05f), usual = measure (5, 0.2f), full = measure (10, 0.3f);
            check (soft < usual && usual < full, name + ": distortion grows with gain and playing: " + str (soft, 2) + " / " + str (usual, 2) + " / " + str (full, 2) + " %");
            if (m == 0)
                check (soft < 1.5 && usual < 8, name + " is clean at its usual setting");
            if (m == 1)
                check (usual > 4 && usual < 25, name + " breaks up at its usual setting");
            check (measure (2, 0.002f) < 0.5, name + ": very soft playing stays clean: " + str (measure (2, 0.002f), 2) + " %");
            if (m == 2 || m == 4)
                check (usual > 15, name + " distorts at its usual setting");
            if (m == 3 || m == 5)
                check (soft < 5 && usual > (m == 3 ? 1.5 : 10) && usual < 30, name + " is clean when played softly and breaks up when played hard");
            if (m == 6)
                check (measure (5, 0.02f) > 10, name + " still distorts when played softly: " + str (measure (5, 0.02f), 1) + " %");
        }

        // Tone controls against the circuit, by the change that they make
        {
            struct Parts { double r1, r2, r3, r4, c1, c2, c3; };
            const Parts stacks[] { { 250e3, 250e3, 10e3, 100e3, 120e-12, 100e-9, 47e-9 }, { 250e3, 1e6, 25e3, 56e3, 250e-12, 20e-9, 20e-9 }, { 220e3, 1e6, 22e3, 33e3, 470e-12, 22e-9, 22e-9 },
                                   { 250e3, 250e3, 13.6e3, 100e3, 250e-12, 100e-9, 47e-9 }, { 250e3, 1e6, 25e3, 33e3, 500e-12, 22e-9, 22e-9 },
                                   { 1e6, 1e6, 20e3, 100e3, 50e-12, 22e-9, 22e-9 }, { 250e3, 1e6, 25e3, 47e3, 470e-12, 20e-9, 20e-9 } };
            static_assert (std::size (stacks) == AmpBlock::numModels);
            const auto& s = stacks[m];
            const auto response = [&] (double f, float bass, float mid, float treble)
            {
                auto amp = fresh<AmpBlock> ({ { "model", model }, { "gain", 2 }, { "master", 2 }, { "bass", bass }, { "mid", mid }, { "treble", treble } });
                return dB (amplitude (run (*amp, sine (f, 48000, 48000, 0.0005f), 64), f, 48000, 24000));
            };
            const auto circuit = [&] (double f, double bass, double mid, double treble)
            { return dB (std::abs (toneStack (f, treble / 10, mid / 10, std::exp (3.4 * (bass / 10 - 1)), s.r1, s.r2, s.r3, s.r4, s.c1, s.c2, s.c3))); };
            double worst = 0;
            for (auto f : { 60.0, 150.0, 500.0, 1200.0, 4000.0 })
                for (auto& [b, md, t] : { std::array { 0.0f, 5.0f, 5.0f }, { 10, 5, 5 }, { 5, 0, 5 }, { 5, 10, 5 }, { 5, 5, 0 }, { 5, 5, 10 }, { 8, 3, 7 } })
                    worst = juce::jmax (worst, std::abs (response (f, b, md, t) - response (f, 5, 5, 5) - circuit (f, b, md, t) + circuit (f, 5, 5, 5)));
            check (worst < 0.5, name + ": tone controls do what the circuit does, within " + str (worst, 2) + " dB");
        }

        // Aliasing: 5 kHz at full gain, everything that is no harmonic
        {
            constexpr int size = 32768, bin = 3413;
            const auto f = bin * 48000.0 / size;
            const auto out = run (*fresh<AmpBlock> ({ { "model", model }, { "gain", 10 }, { "master", 10 } }), sine (f, 48000, 24000 + size, 0.3f), 64);
            juce::dsp::FFT fft (15);
            std::vector<float> x ((size_t) size * 2);
            for (int i = 0; i < size; ++i)
            {
                const auto t = twoPi * i / size;
                x[(size_t) i] = out[(size_t) (24000 + i)] * (float) (0.35875 - 0.48829 * std::cos (t) + 0.14128 * std::cos (2 * t) - 0.01168 * std::cos (3 * t));
            }
            fft.performFrequencyOnlyForwardTransform (x.data());
            double one = 0, worst = 0;
            int at = 0;
            for (int i = 40; i < (int) (20000.0 * size / 48000); ++i)
            {
                if (std::abs (i - bin) <= 6)
                    one = juce::jmax (one, (double) x[(size_t) i]);
                else if (std::abs (i - (i + bin / 2) / bin * bin) > 6 && x[(size_t) i] > worst)
                    worst = x[(size_t) (at = i)];
            }
            check (dB (worst / one) < -40, name + ": aliasing at full gain " + str (dB (worst / one)) + " dB (at " + str (at * 48000.0 / size, 0) + " Hz)");
        }

        // Block size
        {
            auto a = fresh<AmpBlock> ({ { "model", model } }, 48000, 512), b = fresh<AmpBlock> ({ { "model", model } }, 48000, 512);
            const auto x = run (*a, playing, 512), y = run (*b, playing, 96);
            check (maxDifference (x, y) < 1e-3, name + ": the block size doesn't matter (" + juce::String (maxDifference (x, y), 6) + ")");
        }

        // Real time
        {
            auto amp = fresh<AmpBlock> ({ { "model", model }, { "gain", 8 } });
            juce::AudioBuffer<float> buffer (2, 64);
            std::vector<double> times;
            trackedAllocations = 0;
            for (size_t pos = 0; pos + 64 <= playing.size(); pos += 64)
            {
                for (int ch = 0; ch < 2; ++ch)
                    buffer.copyFrom (ch, 0, playing.data() + pos, 64);
                amp->param ("gain")->set (pos % 1000 < 500 ? 3.0f : 8.0f); // also while a knob is turning
                amp->param ("model")->set ((float) ((m + (int) (pos / 20000)) % AmpBlock::numModels));
                const auto start = juce::Time::getHighResolutionTicks();
                trackAllocations = true;
                amp->processBlock (buffer);
                trackAllocations = false;
                times.push_back (juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - start) / (64 / 48000.0));
            }
            std::sort (times.begin(), times.end());
            check (trackedAllocations == 0, name + ": no allocation on the audio thread, also when turning knobs and changing the model");
            check (times[times.size() / 2] < 0.15, name + ": 48 kHz / 64: median " + str (100 * times[times.size() / 2], 2) + " %, 99th percentile " + str (100 * times[times.size() * 99 / 100], 2) + " % of real time");
        }
    }

    // Changing the model while playing
    {
        const auto tone = sine (220, 48000, 96000, 0.1f);
        auto amp = fresh<AmpBlock> ({ { "model", 0 } });
        auto out = run (*amp, Signal (tone.begin(), tone.begin() + 48000), 64);
        const auto before = out;
        amp->param ("model")->set (2);
        const auto after = run (*amp, Signal (tone.begin() + 48000, tone.end()), 64);
        const auto steady = run (*fresh<AmpBlock> ({ { "model", 2 } }), tone, 64);
        out.insert (out.end(), after.begin(), after.end());
        const auto step = [] (const Signal& x, size_t from, size_t to) { double s = 0; for (auto i = from + 1; i < to; ++i) s = juce::jmax (s, (double) std::abs (x[i] - x[i - 1])); return s; };
        const auto jump = step (out, 47990, 50000), usual = juce::jmax (step (before, 24000, 48000), step (steady, 72000, 96000));
        check (jump < 1.5 * usual + 0.02, "Changing the amp doesn't click (step " + str (jump, 4) + ", steady " + str (usual, 4) + ")");
        checkNear (dB (rms (after, 24000) / rms (steady, 72000)), 0, 0.2, "... and ends up at the new amp's sound, dB");
    }
}

void testCabinets()
{
    const auto names = CabinetBlock().param ("model")->choices;
    check (names.size() == CabinetBlock::numModels, "Cabinets: " + names.joinIntoString (", "));
    for (int m = 0; m < CabinetBlock::numModels; ++m)
    {
        const auto model = (float) m;
        Signal click (48000);
        click[0] = 1;
        const auto response = [&] (const Settings& extra, double f, double sr = 48000)
        {
            auto s = extra;
            s.push_back ({ "model", model });
            const auto out = run (*fresh<CabinetBlock> (s, sr), click, 64);
            std::complex<double> sum = 0;
            for (size_t i = 0; i < 24000; ++i)
                sum += (double) out[i] * std::polar (1.0, -twoPi * f * (double) i / sr);
            return dB (std::abs (sum));
        };
        double worst = 0, rates = 0;
        const auto shown = fresh<CabinetBlock> ({ { "model", model } });
        for (auto f : { 60.0, 110.0, 400.0, 1000.0, 2500.0, 4000.0, 6000.0, 9000.0 })
        {
            worst = juce::jmax (worst, std::abs (response ({}, f) - dB (shown->magnitudeAt (f))));
            if (f < 5000)
                rates = juce::jmax (rates, std::abs (response ({}, f) - response ({}, f, 96000)));
        }
        check (worst < 0.1 && rates < 0.7, names[m] + ": plays the curve it shows (" + str (worst, 3) + " dB), at any sample rate (" + str (rates, 2) + " dB)");
        const auto middle = response ({}, 1000);
        const auto drawn = m < CabinetBlock::numDrawn;
        check (response ({}, 10000) < middle - 20 && response ({}, 30) < juce::jmax (response ({}, 100), response ({}, 150)) - 10 && response ({}, 2600) > middle,
               names[m] + ": a guitar speaker's range: 30 Hz " + str (response ({}, 30) - middle) + ", 2.6 kHz " + str (response ({}, 2600) - middle) + ", 10 kHz " + str (response ({}, 10000) - middle) + " dB against 1 kHz");
        check (response ({ { "mic", 100 } }, 4000) < response ({ { "mic", 0 } }, 4000) - 5, names[m] + ": the microphone at the edge is darker");
        checkNear (dB (rms (run (*fresh<CabinetBlock> ({ { "model", model }, { "mic", drawn ? 0.0f : 30.0f } }), noise (96000, 0.3f), 64), 4800) / rms (noise (96000, 0.3f))), 0, 0.5, names[m] + ": white noise keeps its level, dB");
        if (! drawn)
        {
            const auto& ir = cabinetIrs[(size_t) (m - CabinetBlock::numDrawn)];
            const auto out = run (*fresh<CabinetBlock> ({ { "model", model } }), click, 64);
            double energy = 0, error = 0;
            for (int i = 0; i < ir.length; ++i)
                energy += juce::square ((double) ir.samples[i]);
            for (auto f : { 200.0, 1000.0, 3000.0, 5000.0 })
            {
                std::complex<double> sum = 0;
                for (int i = 0; i < ir.length; ++i)
                    sum += (double) ir.samples[i] * std::polar (1.0, -twoPi * f * i / 48000);
                error = juce::jmax (error, std::abs (response ({}, f) - dB (std::abs (sum) / std::sqrt (energy))));
            }
            const auto first = std::find_if (out.begin(), out.end(), [] (float x) { return std::abs (x) > 1e-3f; }) - out.begin();
            const auto expected = std::find_if (ir.samples, ir.samples + ir.length, [&] (float x) { return std::abs (x) / std::sqrt (energy) > 1e-3; }) - ir.samples;
            check (error < 0.3 && std::abs (first - expected) <= 1, names[m] + ": at its usual setting as in the data (" + str (error, 2) + " dB), without delay (" + juce::String (first) + " / " + juce::String (expected) + ")");
        }
    }

    // Every model in turn while playing: no click, no allocation, little work
    {
        for (auto size : { 64, 512 })
        {
            const auto tone = sine (220, 48000, 96000, 0.3f);
            auto cab = fresh<CabinetBlock> ({}, 48000, size);
            juce::AudioBuffer<float> buffer (2, size);
            double jump = 0, quietest = 1;
            std::vector<double> times;
            float last = 0;
            trackedAllocations = 0;
            for (int m = 0; m < CabinetBlock::numModels; ++m)
            {
                cab->param ("model")->set ((float) m);
                double loud = 0;
                for (int block = 0; block < 9600 / size; ++block)
                {
                    const auto pos = (m * (9600 / size) + block) * size;
                    for (int ch = 0; ch < 2; ++ch)
                        buffer.copyFrom (ch, 0, tone.data() + pos, size);
                    const auto start = juce::Time::getHighResolutionTicks();
                    trackAllocations = true;
                    cab->processBlock (buffer);
                    trackAllocations = false;
                    times.push_back (juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - start) / (size / 48000.0));
                    for (int i = 0; i < size; ++i)
                    {
                        const auto x = buffer.getSample (0, i);
                        jump = juce::jmax (jump, (double) std::abs (x - last));
                        last = x;
                    }
                    if (block > 9600 / size / 2)
                        loud = juce::jmax (loud, (double) buffer.getMagnitude (0, size));
                }
                quietest = juce::jmin (quietest, loud);
            }
            std::sort (times.begin(), times.end());
            check (jump < 0.06 && quietest > 0.1, "Going through the cabinets doesn't click at " + juce::String (size) + " samples (step " + str (jump, 3) + "), and each one sounds (" + str (quietest, 2) + ")");
            check (trackedAllocations == 0 && times[times.size() / 2] < 0.05, "... without allocating; median " + str (100 * times[times.size() / 2], 2) + " %, 99th percentile " + str (100 * times[times.size() * 99 / 100], 2) + " % of real time");
        }
        const auto start = juce::Time::getMillisecondCounterHiRes();
        fresh<CabinetBlock> ({}, 96000);
        const auto ms = juce::Time::getMillisecondCounterHiRes() - start;
        check (ms < 300, "A cabinet is ready after " + str (ms, 0) + " ms");
    }
}

void testChain()
{
    Engine e;
    e.start ({ 48000, 64 });
    {
        Session s (e);
        s.loadDefault();
        juce::StringArray order;
        for (auto& b : s.blocks())
            order.add (b->displayName());
        check (order.joinIntoString (", ") == "Noise Gate, Amp, Cabinet" && ! s.isLoading(), "The app starts with an amp and a cabinet: " + order.joinIntoString (", "));

        const auto in = guitar (48000, 2, 0.3f);
        Signal l (in.size()), r (in.size());
        for (size_t pos = 0; pos + 64 <= in.size(); pos += 64)
        {
            const float* i[] { in.data() + pos };
            float* o[] { l.data() + pos, r.data() + pos };
            e.process (i, 1, o, 2, 64);
        }
        const auto level = dB (rms (l, 48000));
        check (level > -24 && level < -8 && peak (l) < 1, "... and sounds at once, without any file: " + str (level) + " dB RMS, peak " + str (peak (l), 2));

        s.blocks()[1]->param ("model")->set (2);
        s.blocks()[2]->param ("model")->set (3);
        s.blocks()[2]->param ("mic")->set (70);
        const auto saved = s.toTree();
        s.loadDefault();
        check (s.fromTree (saved) && s.toTree().isEquivalentTo (saved) && s.blocks()[1]->param ("model")->get() == 2 && s.blocks()[2]->param ("mic")->get() == 70, "Models and knobs are saved in the preset");

        check (s.usualPlace (BlockType::overdrive) == 1 && s.usualPlace (BlockType::cabinet) == 2 && s.usualPlace (BlockType::amp) == 2, "Pedals go in front of the built-in amp, a cabinet behind it, an amp in front of the cabinet");
        s.split();
        check (s.blocks()[0]->lane == Lane::main && s.blocks()[1]->lane == Lane::a && s.blocks()[2]->lane == Lane::a, "Splitting takes them into lane A");
    }
    e.stop();
}

void testFactoryPresets()
{
    const auto names = factory::presetNames();
    std::set<int> amps;
    for (int n = 0; n < names.size(); ++n)
        for (auto part : factory::preset (n))
            if (part["type"] == "amp")
                amps.insert (part["model"]);
    check ((int) amps.size() == AmpBlock::numModels, "Comes with " + juce::String (names.size()) + " presets, and every amp is in one of them");
    for (int n = 0; n < names.size(); ++n)
    {
        Engine e;
        e.start ({ 48000, 64 });
        {
            Session s (e);
            e.outputGainDb = -6;
            const auto wanted = factory::preset (n);
            auto same = s.fromTree (wanted) && ! s.isLoading();
            const auto loaded = s.toTree();
            same = same && loaded.getNumChildren() == wanted.getNumChildren() && loaded["version"] == wanted["version"];
            for (int i = 0; same && i < wanted.getNumChildren(); ++i)
                for (int k = 0; k < wanted.getChild (i).getNumProperties(); ++k)
                {
                    const auto id = wanted.getChild (i).getPropertyName (k);
                    const auto a = wanted.getChild (i)[id], b = loaded.getChild (i)[id];
                    same = same && (a.isString() ? a.toString() == b.toString() : loaded.getChild (i).hasProperty (id) && std::abs ((double) a - (double) b) < 1e-4);
                }
            check (same, names[n] + ": every block and setting in it exists");
            check (e.outputGainDb == -6, names[n] + ": leaves the player's output volume alone");
            e.outputGainDb = 0;

            const auto sound = [&e] (const Signal& in)
            {
                Signal l (in.size()), r (in.size());
                for (size_t pos = 0; pos + 64 <= in.size(); pos += 64)
                {
                    const float* i[] { in.data() + pos };
                    float* o[] { l.data() + pos, r.data() + pos };
                    e.process (i, 1, o, 2, 64);
                }
                return std::pair { l, r };
            };
            const auto [l, r] = sound (guitar (48000, 4, 0.3f));
            const auto level = dB (std::sqrt ((juce::square (rms (l, 48000)) + juce::square (rms (r, 48000))) / 2));
            checkNear (level, -21, 1, names[n] + ": as loud as the others, dB RMS");
            const auto [hotL, hotR] = sound (guitar (48000, 2, 0.9f));
            check (juce::jmax (peak (hotL), peak (hotR)) < 1, names[n] + ": a hot guitar doesn't clip the output, peak " + str (juce::jmax (peak (hotL), peak (hotR)), 2));
        }
        e.stop();
    }
}
}

void testBuiltInRigs()
{
    testAmps();
    testCabinets();
    testChain();
    testFactoryPresets();
}
