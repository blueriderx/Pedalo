#include <juce_audio_utils/juce_audio_utils.h>
#include <iostream>
#include <new>
#include "engine/PluginReaper.h"
#include "session/FactoryPresets.h"
#include "ui/MainComponent.h"
#include "ui/PracticeParts.h"
#include <juce_cryptography/juce_cryptography.h>

#include "Harness.h"
#include "Platform.h"
#include <set>
#include <thread>
#if JUCE_WINDOWS
 #include <dbghelp.h>
 #include <tlhelp32.h>
#endif

std::vector<float> renderNamReference (const std::filesystem::path&, std::vector<float>, int block);

//============================================================================== allocation tracking
static void* allocate (std::size_t n)
{
    if (trackAllocations)
        ++trackedAllocations;
    if (auto* p = std::malloc (n == 0 ? 1 : n))
        return p;
    throw std::bad_alloc();
}
void* operator new (std::size_t n) { return allocate (n); }
void* operator new[] (std::size_t n) { return allocate (n); }
void operator delete (void* p) noexcept { if (trackAllocations) ++trackedAllocations; std::free (p); }
void operator delete[] (void* p) noexcept { if (trackAllocations) ++trackedAllocations; std::free (p); }
void operator delete (void* p, std::size_t) noexcept { if (trackAllocations) ++trackedAllocations; std::free (p); }
void operator delete[] (void* p, std::size_t) noexcept { if (trackAllocations) ++trackedAllocations; std::free (p); }

//============================================================================== harness
static bool pumpUntil (std::function<bool()> done, int timeoutMs)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
    while (! done())
    {
        dispatchPendingMessages();
        if (juce::Time::getMillisecondCounter() > end)
            return false;
        juce::Thread::sleep (2);
    }
    return true;
}
static void pump (int ms) { pumpUntil ([] { return false; }, ms); }

static const juce::File models { juce::String (TEST_MODEL_DIR) };
static const juce::File fixture { juce::String (TEST_FIXTURE_VST3) };

struct TempFolder
{
    TempFolder() { folder.createDirectory(); }
    ~TempFolder() { folder.deleteRecursively(); }
    juce::File folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (juce::String (u8"Pedalo 테스트 ") + juce::Uuid().toString());
};

static std::vector<float> run (Engine& e, const std::vector<float>& in, int block)
{
    std::vector<float> l (in.size()), r (in.size());
    for (size_t pos = 0; pos < in.size(); pos += (size_t) block)
    {
        const float* i[] { in.data() + pos };
        float* o[] { l.data() + pos, r.data() + pos };
        e.process (i, 1, o, 2, (int) juce::jmin ((size_t) block, in.size() - pos));
    }
    return l;
}
/** Plays until every pending chain swap has gone through (the message thread collects old chains at 20 Hz). */
static void settle (Engine& e)
{
    for (int i = 0; i < 4; ++i)
    {
        run (e, std::vector<float> (4800), 64);
        pump (70);
    }
}
static bool writeWav (const juce::File& f, const juce::AudioBuffer<float>& b, double sr)
{
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = f.createOutputStream();
    auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (b.getNumChannels()).withBitsPerSample (32)
                                                                      .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    return writer != nullptr && writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}
static std::filesystem::path toPath (const juce::File& f) { return f.getFullPathName().toWideCharPointer(); }

//==============================================================================
/** What a guitar with single coils gives while nobody plays: mains hum with its harmonics, and hiss. */
static std::vector<float> pickupNoise (double sr, double seconds, float level, int seed)
{
    auto v = noise ((int) (sr * seconds), 0.3f * level, seed);
    for (size_t i = 0; i < v.size(); ++i)
        for (auto [harmonic, a] : { std::pair { 1, 0.4 }, { 3, 0.3 }, { 5, 0.2 }, { 9, 0.1 } })
            v[i] += (float) (level * a * std::sin (juce::MathConstants<double>::twoPi * 60 * harmonic * (double) i / sr + harmonic));
    return v;
}

static void testNoiseReducer()
{
    const auto make = [] (double sr, int block, float reduction = 18) { auto r = std::make_unique<NoiseReducerBlock>(); r->param ("reduction")->set (reduction); r->prepareBlock ({ sr, block }); return r; };
    const auto rms = [] (const std::vector<float>& v, double sr, double from, double to)
    {
        double sum = 0;
        for (auto i = (size_t) (from * sr); i < (size_t) (to * sr); ++i)
            sum += (double) v[i] * v[i];
        return dB (std::sqrt (sum / ((to - from) * sr)));
    };
    // What lies above a frequency: where the hiss is, and hardly any of the string
    const auto above = [] (std::vector<float> v, double hz, double sr)
    {
        const auto k = (float) std::exp (-juce::MathConstants<double>::twoPi * hz / sr);
        for (int pass = 0; pass < 4; ++pass)
        {
            float x1 = 0, y = 0;
            for (auto& x : v)
            {
                y = k * (y + x - x1);
                x1 = std::exchange (x, y);
            }
        }
        return v;
    };
    // A plucked string: harmonics that fall off, the higher ones faster
    const auto addNote = [] (std::vector<float>& v, double sr, double at, float level, double halfLife)
    {
        for (auto i = (size_t) (at * sr); i < v.size(); ++i)
        {
            const auto t = (double) i / sr - at;
            for (int h = 1; h <= 6; ++h)
                v[i] += (float) (level / h * std::pow (0.5, t * std::sqrt (h) / halfLife) * std::sin (juce::MathConstants<double>::twoPi * 196 * h * t));
        }
    };
    for (auto [sr, block] : { std::pair { 48000.0, 64 }, { 44100.0, 480 }, { 96000.0, 32 } })
        for (auto level : { 0.0003f, 0.001f, 0.004f })
        {
            const auto name = juce::String (juce::Decibels::gainToDecibels (level), 0) + " dB of noise at " + juce::String (sr / 1000, 1) + " kHz";
            auto reducer = make (sr, block);
            const auto first = pickupNoise (sr, 3, level, 1);
            const auto before = run (*reducer, first, block);
            check (maxDifference (std::vector<float> (before.begin(), before.begin() + (int) (1.9 * sr)), std::vector<float> (first.begin(), first.begin() + (int) (1.9 * sr))) < 1e-6f && reducer->knowsNoise, "Noise reducer leaves everything alone until it knows the noise: " + name);
            const auto pause = pickupNoise (sr, 3, level, 2);
            checkNear (rms (run (*reducer, pause, block), sr, 1, 3) - rms (pause, sr, 1, 3), -18, 1.5, "... takes it down in a pause (dB)");

            auto in = pickupNoise (sr, 4, level, 3);
            addNote (in, sr, 1, level * 60, 1.5);
            const auto out = run (*reducer, in, block);
            const auto slice = [sr = sr] (const std::vector<float>& v, double from, double to) { return std::vector<float> (v.begin() + (int) (from * sr), v.begin() + (int) (to * sr)); };
            checkNear (rms (out, sr, 1, 1.02) - rms (in, sr, 1, 1.02), 0, 0.3, "... keeps the attack of a note (dB)");
            checkNear (dB (amplitude (slice (out, 1, 2), 196, sr, (int) (sr / 2))) - dB (amplitude (slice (in, 1, 2), 196, sr, (int) (sr / 2))), 0, 0.2, "... and the note (dB)");
            checkNear (dB (amplitude (slice (out, 1, 2), 588, sr, (int) (sr / 2))) - dB (amplitude (slice (in, 1, 2), 588, sr, (int) (sr / 2))), 0, 0.5, "... with its harmonics (dB)");
            const auto hiss = rms (above (out, 9000, sr), sr, 2, 4) - rms (above (in, 9000, sr), sr, 2, 4);
            check (hiss < -5, "... while the hiss is down during the note: " + juce::String (hiss, 1) + " dB");
        }
    constexpr double sr = 48000;
    {
        // A note that dies away into the noise goes down with it, and not before
        auto reducer = make (sr, 64);
        run (*reducer, pickupNoise (sr, 3, 0.001f, 1), 64);
        auto in = pickupNoise (sr, 6, 0.001f, 2);
        addNote (in, sr, 0.5, 0.1f, 0.5);
        const auto out = run (*reducer, in, 64);
        juce::String lost;
        auto good = true;
        for (auto t = 1.0; t < 3.0; t += 0.5) // down to 12 dB over the noise
        {
            const auto of = [t] (const std::vector<float>& v) { return dB (amplitude (std::vector<float> (v.begin(), v.begin() + (int) ((t + 0.1) * sr)), 196, sr, 9600)); };
            const auto d = of (out) - of (in);
            good = good && std::abs (d) < 1.0;
            lost << juce::String (d, 2) << " ";
        }
        check (good, "Noise reducer leaves a note its decay (dB at 1, 1.5, 2, 2.5 s): " + lost);
        const auto known = reducer->noiseDb.load();
        in = pickupNoise (sr, 12, 0.001f, 3);
        for (int i = 0; i < 12; ++i)
            addNote (in, sr, i, 0.006f, 1.0); // soft, and never a pause
        run (*reducer, in, 64);
        checkNear (reducer->noiseDb.load(), known, 1.5, "Noise reducer doesn't take soft playing for noise (dB)");
        run (*reducer, pickupNoise (sr, 3, 0.004f, 4), 64);
        checkNear (reducer->noiseDb.load() - known, 12, 2, "Noise reducer follows noise that grows (dB)");
        run (*reducer, pickupNoise (sr, 1.5, 0.001f, 5), 64);
        checkNear (reducer->noiseDb.load(), known, 2, "... and that goes away again (dB)");
    }
    {
        auto reducer = make (sr, 64, 0);
        const auto in = pickupNoise (sr, 5, 0.001f, 1);
        check (reducer->latencySamples() == 0 && maxDifference (run (*reducer, in, 64), in) < 1e-6f, "Noise reducer at 0 dB changes nothing, and it is never late");
        // The size of the blocks makes no difference
        auto one = make (sr, 64), other = make (sr, 480);
        auto played = pickupNoise (sr, 5, 0.001f, 1);
        addNote (played, sr, 3, 0.2f, 0.5);
        check (maxDifference (run (*one, played, 64), run (*other, played, 480)) < 1e-6f, "Noise reducer sounds the same with any block size");
        juce::AudioBuffer<float> b (2, 64);
        trackedAllocations = 0;
        trackAllocations = true;
        const auto start = juce::Time::getHighResolutionTicks();
        for (int i = 0; i < 7500; ++i) // ten seconds
            one->processBlock (b);
        const auto seconds = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - start);
        trackAllocations = false;
        check (trackedAllocations == 0 && seconds < 0.3, "Noise reducer takes no memory on the audio thread, and " + juce::String (seconds * 10, 2) + " % of real time");
    }
}

static void testAutomaticGate()
{
    const auto peakOf = [] (const std::vector<float>& v, size_t from, size_t to) { float p = 0; for (auto i = from; i < to; ++i) p = juce::jmax (p, std::abs (v[i])); return p; };
    const auto addNote = [] (std::vector<float>& v, double sr, double at, double until, float level, double halfLife)
    {
        for (auto i = (size_t) (at * sr); i < juce::jmin (v.size(), (size_t) (until * sr)); ++i)
        {
            const auto t = (double) i / sr - at;
            v[i] += (float) (level * std::pow (0.5, t / halfLife) * std::sin (juce::MathConstants<double>::twoPi * 196 * t));
        }
    };
    const auto make = [] (double sr, int block) { auto g = std::make_unique<GateBlock>(); g->param ("auto")->set (1); g->prepareBlock ({ sr, block }); return g; };
    for (auto [sr, block] : { std::pair { 48000.0, 64 }, { 44100.0, 480 }, { 96000.0, 32 } })
        for (auto level : { 0.0003f, 0.001f, 0.004f }) // about -70, -60 and -48 dBFS
        {
            const auto name = juce::String (juce::Decibels::gainToDecibels (level), 0) + " dB of noise at " + juce::String (sr / 1000, 1) + " kHz";
            auto gate = make (sr, block);
            run (*gate, pickupNoise (sr, 3, level, 1), block);
            check (gate->knowsNoise(), "Auto gate knows the noise after a pause: " + name + ", threshold " + juce::String (gate->param ("threshold")->get(), 1) + " dB");
            const auto later = run (*gate, pickupNoise (sr, 10, level, 2), block);
            check (peakOf (later, (size_t) sr, later.size()) < 1e-5f, "... and keeps it out");
            // A note 20 dB over the noise comes through, rings for two seconds, and after it the gate closes again
            auto in = pickupNoise (sr, 6, level, 3);
            addNote (in, sr, 1, 6, level * 10, 0.4);
            const auto out = run (*gate, in, block);
            check (maxDifference (std::vector<float> (out.begin() + (int) (1.1 * sr), out.begin() + (int) (1.9 * sr)), std::vector<float> (in.begin() + (int) (1.1 * sr), in.begin() + (int) (1.9 * sr))) < level * 0.02f
                       && peakOf (out, (size_t) (5.5 * sr), out.size()) < 1e-5f, "... but not a note: " + name);
        }

    constexpr double sr = 48000;
    {
        // More noise (another pick-up), then less
        auto gate = make (sr, 64);
        run (*gate, pickupNoise (sr, 3, 0.0005f, 1), 64);
        const auto quiet = gate->param ("threshold")->get();
        run (*gate, pickupNoise (sr, 3, 0.003f, 2), 64);
        const auto loud = gate->param ("threshold")->get();
        run (*gate, pickupNoise (sr, 1.5, 0.0005f, 3), 64);
        checkNear (loud - quiet, 15.6, 2.5, "Auto gate follows noise that grows (dB)");
        checkNear (gate->param ("threshold")->get(), quiet, 2, "... and that goes away again (dB)");
    }
    {
        // Long soft notes that die away slowly are not noise: the threshold stays where the noise put it
        auto gate = make (sr, 64);
        run (*gate, pickupNoise (sr, 3, 0.0005f, 1), 64);
        const auto before = gate->param ("threshold")->get();
        for (auto halfLife : { 1.0, 2.5, 4.0 }) // 6, 2.4 and 1.5 dB a second
        {
            auto in = pickupNoise (sr, 8, 0.0005f, 2);
            addNote (in, sr, 0, 8, 0.06f, halfLife);
            run (*gate, in, 64);
            checkNear (gate->param ("threshold")->get(), before, 1.5, "Auto gate doesn't take a ringing string for noise, half-life " + juce::String (halfLife, 1) + " s (dB)");
        }
    }
    {
        // Nothing connected; and off, it leaves the knob alone
        auto gate = make (sr, 64);
        run (*gate, std::vector<float> (48000 * 4), 64);
        check (! gate->knowsNoise() && juce::exactlyEqual (gate->param ("threshold")->get(), gate->param ("threshold")->defaultValue), "Auto gate: silence teaches it nothing");
        gate->param ("auto")->set (0);
        gate->param ("threshold")->set (-37);
        run (*gate, pickupNoise (sr, 4, 0.001f, 1), 64);
        check (juce::exactlyEqual (gate->param ("threshold")->get(), -37.0f), "Auto off: the threshold is the knob's");
        gate->param ("auto")->set (1);
        const auto again = pickupNoise (sr, 4, 0.001f, 1);
        std::vector<float> l (64), r (64);
        float* ch[] { l.data(), r.data() };
        trackedAllocations = 0;
        for (size_t pos = 0; pos + 64 <= again.size(); pos += 64)
        {
            std::copy_n (again.data() + pos, 64, l.data());
            r = l;
            juce::AudioBuffer<float> view (ch, 2, 64);
            trackAllocations = true;
            gate->processBlock (view);
            trackAllocations = false;
        }
        check (gate->knowsNoise() && trackedAllocations == 0, "Auto gate takes no memory on the audio thread");
    }
}

static void testInputPitch()
{
    constexpr double sr = 48000;
    Engine e;
    e.limiterOn = false;
    e.start ({ sr, 64 });
    const auto in = sine (220, sr, 96000, 0.2f);
    run (e, in, 64); // the output fades in
    check (maxDifference (run (e, in, 64), in) < 1e-6, "Input pitch at 0 leaves the sound as it is");
    for (auto semitones : { -2, -1, 3, 12 })
    {
        e.inputSemitones = (float) semitones;
        run (e, in, 64);
        const auto out = run (e, in, 64);
        const auto wanted = 220 * std::pow (2.0, semitones / 12.0);
        check (amplitude (out, wanted, sr, 48000) > 0.15 && amplitude (out, 220, sr, 48000) < 0.03, "Input pitch " + juce::String (semitones) + ": the guitar sounds at " + juce::String (wanted, 1) + " Hz");
    }
    e.tunerListening = true;
    run (e, in, 64);
    std::vector<float> window;
    e.readTunerWindow (window);
    checkNear (PitchDetector::detect (window.data(), (int) window.size(), sr).value_or (0.0f), 220, 0.5, "... while the tuner has it as it is played (Hz)");
    e.inputSemitones = 0;
    run (e, in, 64);
    check (maxDifference (run (e, in, 64), in) < 1e-6, "... and back at 0 it is untouched again");
    e.stop();
}

static void testDsp()
{
    constexpr double sr = 48000;
    {
        EqBlock eq;
        eq.param ("bass")->set (6);
        eq.param ("mid")->set (-9);
        eq.param ("midFreq")->set (800);
        eq.param ("treble")->set (4);
        eq.param ("presence")->set (3);
        eq.prepareBlock ({ sr, 64 });
        for (auto f : { 50.0, 800.0, 2600.0, 9000.0 })
            checkNear (dB (amplitude (run (eq, sine (f, sr, 48000), 64), f, sr, 24000) / 0.3), dB (eq.magnitudeAt (f)), 0.05, "EQ measured vs drawn curve at " + juce::String (f) + " Hz (dB)");
        for (auto& p : eq.params)
            p->set (p->defaultValue);
        checkNear (dB (eq.magnitudeAt (100)) + dB (eq.magnitudeAt (3000)), 0, 0.001, "EQ is flat by default");
    }
    {
        EqBlock eq;
        eq.param ("bass")->set (15);
        eq.prepareBlock ({ sr, 64 });
        checkNear (dB (eq.magnitudeAt (20)), 15, 0.7, "Bass shelf reaches its gain (dB)");
        eq.param ("bass")->set (0);
        eq.param ("presence")->set (15);
        checkNear (dB (eq.magnitudeAt (18000)), 15, 0.7, "Presence shelf reaches its gain (dB)");
    }
    {
        GateBlock gate;
        gate.param ("threshold")->set (-50);
        gate.prepareBlock ({ sr, 64 });
        auto in = sine (200, sr, 96000, 0.2f);
        const auto hiss = noise (96000, 0.001f); // -60 dBFS
        for (size_t i = 0; i < in.size(); ++i)
            in[i] = i < 48000 ? in[i] : hiss[i];
        const auto out = run (gate, in, 64);
        checkNear (amplitude (std::vector<float> (out.begin(), out.begin() + 48000), 200, sr, 24000), 0.2, 0.0005, "Gate leaves playing untouched");
        float residue = 0;
        for (size_t i = 86000; i < 96000; ++i)
            residue = juce::jmax (residue, std::abs (out[i]));
        check (residue < 1e-6f, "Gate silences hiss below the threshold");
    }
    testAutomaticGate();
    testNoiseReducer();
    testInputPitch();
    {
        EqBlock eq;
        eq.param ("level")->set (12);
        eq.prepareBlock ({ sr, 64 });
        const auto in = sine (100, sr, 4800, 0.2f);
        run (eq, in, 64);
        eq.bypassed = true;
        const auto out = run (eq, in, 64);
        float jump = 0;
        for (size_t i = 1; i < out.size(); ++i)
            jump = juce::jmax (jump, std::abs (out[i] - out[i - 1]));
        check (jump < 0.02f, "Bypass is click-free (largest step " + juce::String (jump, 4) + ")");
        check (maxDifference (out, in, 1000) == 0, "A bypassed block is bit-transparent");
    }
}

static void testNam()
{
    const auto in = noise (24000, 0.25f);
    for (auto* name : { "wavenet.nam", "lstm.nam", "wavenet_a1_standard.nam", "A2.nam", "slimmable_container.nam", "wavenet_a2_feature_test.nam", "wavenet_condition_dsp.nam" })
    {
        const auto f = models.getChildFile (name);
        std::string error;
        auto m = NamModel::load (toPath (f), error);
        check (m != nullptr, juce::String (name) + " loads " + error.c_str());
        if (m == nullptr)
            continue;
        const auto reference = renderNamReference (toPath (f), in, 64);
        m->prepare (m->info().sampleRate, 64);
        std::vector<float> out (in.size());
        for (size_t pos = 0; pos < in.size(); pos += 64)
            m->process (in.data() + pos, out.data() + pos, 64);
        checkNear (maxDifference (out, reference), 0, 0, juce::String (name) + " matches NeuralAmpModelerCore exactly");

        // Odd and changing block sizes must not change the sound
        m->prepare (m->info().sampleRate, 512);
        juce::Random r (3);
        for (size_t pos = 0; pos < in.size();)
        {
            const auto n = juce::jmin (in.size() - pos, (size_t) r.nextInt ({ 1, 513 }));
            m->process (in.data() + pos, out.data() + pos, (int) n);
            pos += n;
        }
        checkNear (maxDifference (out, reference), 0, 2e-4, juce::String (name) + " is independent of the block size");
    }

    // The smaller model inside an A2 file
    for (auto* name : { "A2.nam", "slimmable_container.nam", "slimmable_wavenet.nam", "wavenet_a1_standard.nam" })
    {
        std::vector<float> outs[3];
        double ms[3] {};
        bool light = false, has = false;
        for (int k = 0; k < 3; ++k) // full, light, light after another device was chosen
        {
            std::string error;
            auto m = NamModel::load (toPath (models.getChildFile (name)), error);
            if (m == nullptr)
                break;
            m->setLight (k > 0);
            if (k == 2)
                m->prepare (m->info().sampleRate, 512);
            m->prepare (m->info().sampleRate, 64);
            light = m->isLight();
            has = m->info().hasLight;
            outs[k].resize (in.size());
            for (size_t pos = 0; pos < in.size(); pos += 64)
                m->process (in.data() + pos, outs[k].data() + pos, 64);
            ms[k] = 1e9;
            std::vector<float> again (in.size());
            for (int pass = 0; pass < 5; ++pass) // the quickest: other programs run as well
            {
                const auto start = juce::Time::getMillisecondCounterHiRes();
                for (size_t pos = 0; pos < in.size(); pos += 64)
                    m->process (in.data() + pos, again.data() + pos, 64);
                ms[k] = juce::jmin (ms[k], juce::Time::getMillisecondCounterHiRes() - start);
            }
        }
        const auto finite = ! outs[1].empty() && std::all_of (outs[1].begin(), outs[1].end(), [] (float x) { return std::isfinite (x); });
        const auto difference = maxDifference (outs[0], outs[1]);
        if (juce::String (name) == "wavenet_a1_standard.nam")
            check (! has && ! light && difference == 0, juce::String (name) + " has no light version and stays as it is");
        else
            check (has && light && finite && difference > 1e-5, juce::String (name) + " has a light version: " + juce::String (ms[0], 1) + " ms becomes " + juce::String (ms[1], 1));
        checkNear (maxDifference (outs[1], outs[2]), 0, 1e-5, juce::String (name) + " light sounds the same after the device changed");
        if (juce::String (name) == "A2.nam")
            check (ms[1] < ms[0] * 0.7, "A2 LIGHT takes clearly less time than FULL");
    }

    // At other device rates the model must still sound the same: compare harmonics against 48 kHz.
    const auto harmonics = [] (double sr)
    {
        NamBlock b;
        juce::String error;
        b.loadFile (models.getChildFile ("wavenet_a1_standard.nam"), error);
        b.prepareBlock ({ sr, 128 });
        const auto out = run (b, sine (440, sr, (int) sr, 0.2f), 128);
        std::vector<double> a;
        for (int h = 1; h <= 4; ++h)
            a.push_back (dB (amplitude (out, 440.0 * h, sr, (int) sr / 2)));
        return a;
    };
    const auto at48 = harmonics (48000);
    for (auto sr : { 44100.0, 88200.0, 96000.0 })
    {
        const auto a = harmonics (sr);
        for (size_t h = 0; h < a.size(); ++h)
            if (at48[h] > at48[0] - 60)
                checkNear (a[h], at48[h], 0.25, juce::String (sr / 1000, 1) + " kHz device, harmonic " + juce::String (h + 1) + " (dB)");
    }

    TempFolder t;
    std::string error;
    const auto korean = t.folder.getChildFile (juce::String (u8"마샬 크런치.nam"));
    models.getChildFile ("wavenet.nam").copyFileTo (korean);
    check (NamModel::load (toPath (korean), error) != nullptr, "Loads from a Korean path");
    for (auto* content : { "", "not json", "{}", "{\"version\":\"0.5.4\",\"architecture\":\"WaveNet\",\"config\":{},\"weights\":[]}", "{\"version\":\"9.9.9\",\"architecture\":\"Alien\",\"config\":{},\"weights\":[1]}" })
    {
        const auto bad = t.folder.getChildFile ("bad.nam");
        bad.replaceWithText (content);
        error.clear();
        check (NamModel::load (toPath (bad), error) == nullptr && ! error.empty(), "Rejects a damaged file: " + juce::String (error).substring (0, 70));
    }
}

static void testIr()
{
    TempFolder t;
    const auto file = t.folder.getChildFile (juce::String (u8"캐비닛.wav"));
    juce::Random r (5);
    juce::AudioBuffer<float> ir (2, 2000);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < 2000; ++i)
            ir.setSample (ch, i, (r.nextFloat() - 0.5f) * std::exp (-i / 250.0f));

    const auto in = noise (12000, 0.3f);
    const auto direct = [&] (int ch, int length)
    {
        std::vector<float> out (in.size());
        for (int n = 0; n < (int) in.size(); ++n)
        {
            double s = 0;
            for (int k = 0; k <= juce::jmin (n, length - 1); ++k)
                s += (double) ir.getSample (ch, k) * in[(size_t) (n - k)];
            out[(size_t) n] = (float) s;
        }
        return out;
    };

    check (writeWav (file, ir, 48000), "Writes the test IR");
    for (auto block : { 32, 100, 512 })
    {
        IrBlock b;
        juce::String error;
        check (b.loadFile (file, error), "Loads a stereo IR " + error);
        b.param ("normalise")->set (0);
        b.prepareBlock ({ 48000, block });
        std::vector<float> right;
        const auto left = run (b, in, block, &right);
        checkNear (maxDifference (left, direct (0, 2000)), 0, 2e-4, "Left = direct convolution, block " + juce::String (block) + ", from sample 0");
        checkNear (maxDifference (right, direct (1, 2000)), 0, 2e-4, "Right = direct convolution, block " + juce::String (block));
    }

    // A real cabinet-like IR played at another rate keeps its frequency response
    for (auto [fileRate, leadIn] : { std::pair { 44100.0, 0.0 }, { 96000.0, 0.0 }, { 44100.0, 0.001 }, { 96000.0, 0.001 } })
    {
        // An IR that starts at full level on its very first sample loses the part of the resampling
        // filter that would come before it: keeping that would cost latency. With any lead-in it's exact.
        const auto tolerance = leadIn > 0 ? 0.03 : 0.25;
        juce::AudioBuffer<float> cab (1, (int) (fileRate * 0.05));
        cab.clear();
        cab.setSample (0, (int) (leadIn * fileRate), 1.0f);
        dsputil::Biquad hp, lp, pk;
        hp.highPass (fileRate, 90, 0.9);
        lp.lowPass (fileRate, 5000, 0.8);
        pk.peak (fileRate, 2500, 1.0, 6);
        for (auto* q : { &hp, &lp, &pk })
            q->process (cab.getWritePointer (0), cab.getNumSamples(), 0);
        writeWav (file, cab, fileRate);
        IrBlock b;
        juce::String error;
        b.loadFile (file, error);
        b.param ("normalise")->set (0);
        b.prepareBlock ({ 48000, 64 });
        for (auto f : { 100.0, 1000.0, 2500.0, 8000.0, 15000.0 })
            checkNear (dB (amplitude (run (b, sine (f, 48000, 24000), 64), f, 48000, 16000) / 0.3),
                       dB (hp.magnitude (f, fileRate) * lp.magnitude (f, fileRate) * pk.magnitude (f, fileRate)), tolerance,
                       juce::String (fileRate / 1000, 1) + (leadIn > 0 ? " kHz IR with lead-in" : " kHz IR") + " on a 48 kHz device at " + juce::String (f) + " Hz (dB)");
        checkNear (dB (b.magnitudeAt (1000)), dB (hp.magnitude (1000, fileRate) * lp.magnitude (1000, fileRate) * pk.magnitude (1000, fileRate)), 0.3, "Drawn curve is right (dB)");
        b.param ("normalise")->set (1);
        run (b, noise (9600, 0.1f), 64);
        double inPower = 0, outPower = 0;
        const auto x = noise (48000, 0.1f, 9);
        const auto y = run (b, x, 64);
        for (size_t i = 0; i < x.size(); ++i) { inPower += x[i] * x[i]; outPower += y[i] * y[i]; }
        checkNear (10 * std::log10 (outPower / inPower), 0, 0.3, "Normalize gives unity gain for noise (dB)");
    }

    juce::AudioBuffer<float> lengthy (1, 48000 * 3);
    lengthy.clear();
    lengthy.setSample (0, 0, 1.0f);
    writeWav (file, lengthy, 48000);
    IrBlock b;
    juce::String error;
    check (b.loadFile (file, error) && b.wasTruncated() && std::abs (b.lengthMs() - 2000) < 1, "Long IRs are cut to 2 s, and flagged");
    lengthy.clear();
    writeWav (file, lengthy, 48000);
    check (! IrBlock().loadFile (file, error), "Rejects a silent IR: " + error);
    file.replaceWithText ("RIFFgarbage");
    check (! IrBlock().loadFile (file, error), "Rejects a damaged IR: " + error);
}

static void testEngine()
{
    Engine e;
    e.start ({ 48000, 64 });
    const auto in = sine (100, 48000, 48000, 0.25f);
    checkNear (amplitude (run (e, in, 64), 100, 48000, 24000), 0.25, 1e-4, "An empty chain passes audio");
    {
        const auto out = run (e, in, 1000);
        checkNear (maxDifference (out, in), 0, 1e-6, "Blocks bigger than announced are handled");
    }

    // Swap chains while playing; largest step of a clean 100 Hz sine at 0.5 is 0.0065.
    auto loud = std::make_shared<EqBlock>();
    loud->param ("level")->set (6.02f);
    float jump = 0, last = in.back();
    trackedAllocations = 0;
    for (int pass = 0; pass < 20; ++pass)
    {
        e.setChain (pass % 2 == 0 ? Engine::Blocks { loud } : Engine::Blocks {});
        std::vector<float> l (4800), r (4800);
        for (size_t pos = 0; pos < 4800; pos += 64)
        {
            const float* i[] { in.data() + pos };
            float* o[] { l.data() + pos, r.data() + pos };
            trackAllocations = true;
            e.process (i, 1, o, 2, (int) juce::jmin ((size_t) 64, 4800 - pos));
            trackAllocations = false;
        }
        for (auto x : l) { jump = juce::jmax (jump, std::abs (x - last)); last = x; }
        e.collectGarbage();
    }
    check (jump < 0.01f, "20 chain swaps while playing without a click (largest step " + juce::String (jump, 4) + ")");
    check (trackedAllocations == 0, "No new/delete on the audio thread during swaps (" + juce::String (trackedAllocations.load()) + ")");
    check (loud.use_count() == 1, "Removed blocks are released");

    // Every built-in block type together
    auto nam = std::make_shared<NamBlock>();
    auto ir = std::make_shared<IrBlock>();
    juce::String error;
    TempFolder t;
    juce::AudioBuffer<float> cab (1, 2048);
    for (int i = 0; i < 2048; ++i)
        cab.setSample (0, i, std::exp (-i / 100.0f) * std::cos (i * 0.3f));
    writeWav (t.folder.getChildFile ("cab.wav"), cab, 44100);
    nam->loadFile (models.getChildFile ("wavenet_a1_standard.nam"), error);
    ir->loadFile (t.folder.getChildFile ("cab.wav"), error);
    e.setChain ({ std::make_shared<GateBlock>(), nam, std::make_shared<EqBlock>(), ir });
    run (e, in, 64);
    std::vector<float> l (64), r (64);
    const float* i[] { in.data() };
    float* o[] { l.data(), r.data() };
    trackedAllocations = 0;
    trackAllocations = true;
    for (int k = 0; k < 500; ++k)
        e.process (i, 1, o, 2, 64);
    trackAllocations = false;
    check (trackedAllocations == 0, "No new/delete on the audio thread with gate+NAM+EQ+IR (" + juce::String (trackedAllocations.load()) + ")");

    // Concurrent stress: one thread plays, this one keeps rebuilding the chain
    std::atomic<bool> stopPlaying { false }, sane { true };
    std::thread player ([&]
    {
        std::vector<float> a (64), b (64);
        float* outs[] { a.data(), b.data() };
        while (! stopPlaying)
        {
            e.process (i, 1, outs, 2, 64);
            for (auto x : a)
                if (! (std::abs (x) <= 1.0f))
                    sane = false;
        }
    });
    juce::Random random (11);
    for (int k = 0; k < 1500; ++k)
    {
        Engine::Blocks c;
        for (int n = random.nextInt (4); n > 0; --n)
            c.push_back (random.nextBool() ? BlockPtr (std::make_shared<EqBlock>()) : BlockPtr (std::make_shared<GateBlock>()));
        if (random.nextBool())
            c.push_back (nam);
        if (random.nextBool())
        {
            for (auto& b : c)
                b->lane = (Lane) random.nextInt (3);
            c.push_back (std::make_shared<MixBlock>());
            c.push_back (std::make_shared<EqBlock>());
        }
        e.setChain (std::move (c));
        e.collectGarbage();
        if (k % 8 == 0)
            juce::Thread::sleep (1);
    }
    stopPlaying = true;
    player.join();
    check (sane, "1500 chain edits during playback: output stays finite and within full scale");

    e.stop();
    e.start ({ 44100, 256 });
    checkNear (run (e, in, 256).size(), in.size(), 0, "Restarts at another rate and buffer size");
    std::vector<float> nan (4800, std::numeric_limits<float>::quiet_NaN());
    e.setChain ({});
    run (e, nan, 256);
    checkNear (amplitude (run (e, in, 256), 100, 48000, 24000), 0.25, 1e-3, "Recovers from NaN input");
    e.muted = true;
    run (e, in, 256);
    checkNear (maxDifference (run (e, in, 256), std::vector<float> (in.size())), 0, 0, "Mute is silent");
    e.stop();
    e.setChain ({});
}

/** Lanes A and B. The reference is always arithmetic: what the sum of two known signals has to be. */
static void testLanes()
{
    const auto in = sine (1000, 48000, 24000, 0.25f);
    TempFolder t;
    const auto eq = [] (Lane lane, float level)
    {
        auto b = std::make_shared<EqBlock>();
        b->lane = lane;
        b->param ("level")->set (level);
        return b;
    };
    {
        Engine e;
        e.start ({ 48000, 64 });
        auto mix = std::make_shared<MixBlock>();
        const auto level = [&] { e.collectGarbage(); run (e, in, 64); return amplitude (run (e, in, 64), 1000, 48000, 12000); };

        e.setChain ({ mix });
        run (e, in, 64);
        checkNear (maxDifference (run (e, in, 64), in), 0, 1e-6, "Two empty lanes change nothing");
        mix->param ("invertB")->set (1);
        checkNear (level(), 0, 1e-6, "Equal lanes cancel when one is inverted");
        mix->param ("invertB")->set (0);

        e.setChain ({ eq (Lane::main, -6.0206f), eq (Lane::a, 6.0206f), eq (Lane::b, -6.0206f), mix, eq (Lane::main, 6.0206f) });
        checkNear (level(), 0.25 * (0.5 * 2 + 0.5 * 0.5), 1e-4, "Blocks before, in A, in B and after the split are each heard once");
        mix->param ("balance")->set (-100);
        checkNear (level(), 0.5, 1e-4, "Balance all the way to A");
        mix->param ("balance")->set (100);
        checkNear (level(), 0.125, 1e-4, "Balance all the way to B");
        mix->param ("balance")->set (0);
        mix->param ("panA")->set (100);
        checkNear (level(), 0.0625, 1e-4, "A panned right leaves only B on the left");
        mix->param ("panA")->set (0);
        mix->param ("levelB")->set (-60);
        checkNear (level(), 0.25, 1e-4, "Level B at minimum is silent");
        mix->param ("levelB")->set (0);
        mix->bypassed = true;
        checkNear (level(), 0.5, 1e-4, "Switched off, only A is heard");
        mix->bypassed = false;
        level();

        // Delays: exact, for odd block sizes and across the end of the ring; then changed while playing
        std::vector<float> ramp (200000);
        for (size_t i = 0; i < ramp.size(); ++i)
            ramp[i] = 0.4f * (float) std::sin ((double) i * (double) i * 1e-6);
        e.collectGarbage();
        e.setChain ({ mix });
        mix->param ("balance")->set (100);
        mix->setDelays (0, 1000);
        run (e, in, 64);
        const auto late = run (e, ramp, 37);
        float worst = 0;
        for (size_t i = 1000; i < ramp.size(); ++i)
            worst = juce::jmax (worst, std::abs (late[i] - ramp[i - 1000]));
        checkNear (worst, 0, 1e-6, "A lane is held back by exactly the samples asked for");

        const auto slow = sine (100, 48000, 48000, 0.25f);
        float jump = 0, last = run (e, slow, 64).back();
        trackedAllocations = 0;
        for (int k = 0; k < 20; ++k)
        {
            mix->setDelays (0, k * 37 % 500);
            mix->param ("invertA")->set ((float) (k % 2));
            mix->param ("balance")->set ((float) (k * 40 % 200 - 100));
            std::vector<float> l (4800), r (4800);
            for (size_t pos = 0; pos < 4800; pos += 64)
            {
                const float* i[] { slow.data() + pos };
                float* o[] { l.data() + pos, r.data() + pos };
                trackAllocations = true;
                e.process (i, 1, o, 2, (int) juce::jmin ((size_t) 64, 4800 - pos));
                trackAllocations = false;
            }
            for (auto x : l) { jump = juce::jmax (jump, std::abs (x - last)); last = x; }
        }
        check (jump < 0.01f, "Moving delay, polarity and balance while playing doesn't click (largest step " + juce::String (jump, 4) + ")");
        check (trackedAllocations == 0, "No new/delete on the audio thread with two lanes");
        mix->param ("invertA")->set (0);
        mix->param ("balance")->set (0);
        mix->setDelays (0, 0);

        // Blending two cabinets must equal one cabinet made of their average
        juce::AudioBuffer<float> one (1, 1500), two (1, 1500), both (1, 1500);
        for (int i = 0; i < 1500; ++i)
        {
            one.setSample (0, i, 0.3f * std::exp (-i / 90.0f) * std::cos (i * 0.31f));
            two.setSample (0, i, 0.3f * std::exp (-i / 200.0f) * std::sin (i * 0.12f));
            both.setSample (0, i, 0.5f * (one.getSample (0, i) + two.getSample (0, i)));
        }
        const auto cab = [&] (const char* name, juce::AudioBuffer<float>& data, Lane lane)
        {
            writeWav (t.folder.getChildFile (name), data, 48000);
            auto b = std::make_shared<IrBlock>();
            juce::String error;
            b->loadFile (t.folder.getChildFile (name), error);
            b->param ("normalise")->set (0);
            b->lane = lane;
            return b;
        };
        const auto hiss = noise (24000, 0.2f);
        const auto render = [&] (Engine::Blocks blocks) { e.collectGarbage(); e.setChain (std::move (blocks)); run (e, in, 64); run (e, std::vector<float> (24000), 64); return run (e, hiss, 64); };
        const auto blended = render ({ cab ("1.wav", one, Lane::a), cab ("2.wav", two, Lane::b), mix });
        const auto single = render ({ cab ("12.wav", both, Lane::main) });
        checkNear (maxDifference (blended, single), 0, 2e-5, "Blending two IRs equals the IR of their average");
        e.stop();
        e.setChain ({});
    }
    {
        Engine e;
        e.start ({ 48000, 64 });
        {
            Session s (e);
            const auto order = [&]
            {
                juce::String text;
                for (auto& b : s.blocks())
                    text << (b->type == BlockType::mix ? "|" : b->displayName().substring (0, 1)) << (b->lane == Lane::a ? "a " : b->lane == Lane::b ? "b " : " ");
                return text.trim();
            };
            loadFileChain (s);
            const auto plain = s.toTree();
            check ((int) plain["version"] == 1, "A preset without lanes still opens in older versions");
            const auto mix = s.split();
            const auto reverb = s.add (BlockType::eq);
            const auto other = s.add (BlockType::nam, -1, Lane::b);
            check (s.split() == mix && order() == "N Na Ea Ca Nb | E", "The amp and cabinet become lane A: " + order());
            s.step (reverb, -1);
            check (order() == "N E Na Ea Ca Nb |", "Left of the mix means in front of the split: " + order());
            s.step (reverb, 1);
            check (order() == "N Na Ea Ca Nb | E", "... and back: " + order());
            s.move (reverb, 0, Lane::b);
            check (order() == "N Na Ea Ca Eb Nb |", "Into the start of lane B: " + order());
            s.step (reverb, 1);
            check (order() == "N Na Ea Ca Nb Eb |", "Within a lane: " + order());
            s.step (reverb, 1);
            check (order() == "N Na Ea Ca Nb | E", "Out of its end: " + order());

            s.find (mix)->param ("balance")->set (30);
            s.find (mix)->param ("panB")->set (-70);
            s.find (mix)->param ("invertB")->set (1);
            const auto split = s.toTree();
            check ((int) split["version"] == 2, "Older versions refuse a preset with lanes instead of playing it wrong");
            check (s.fromTree (plain) && s.mixer() == nullptr && s.toTree().isEquivalentTo (plain), "An old preset opens as before");
            check (s.fromTree (split) && s.toTree().isEquivalentTo (split) && order() == "N Na Ea Ca Nb | E", "A preset with lanes round-trips");

            s.unsplit (Lane::b);
            check (order() == "N N E", "Keep only B: " + order());
            s.fromTree (split);
            s.remove (s.mixer()->uid);
            check (order() == "N N E C N E" && s.mixer() == nullptr, "Removing the mix keeps every block: " + order());
            juce::ignoreUnused (other);

            juce::ValueTree odd ("PEDALO");
            for (auto [type, lane] : { std::pair { "mix", "a" }, { "eq", "b" }, { "mix", "" }, { "gate", "a" }, { "eq", "zzz" } })
                odd.appendChild (juce::ValueTree ("BLOCK", { { "type", type }, { "lane", lane } }), nullptr);
            check (s.fromTree (odd) && order() == "Na Eb | E", "A preset in the wrong order is put right: " + order());
        }
        e.stop();
    }
}

static void testSession()
{
    TempFolder t;
    Engine e;
    e.start ({ 48000, 64 });
    {
        Session s (e);
        for (int i : { 1, 2, 10 })
            models.getChildFile ("wavenet.nam").copyFileTo (t.folder.getChildFile ("amp " + juce::String (i) + ".nam"));
        juce::AudioBuffer<float> cab (1, 512);
        cab.clear();
        cab.setSample (0, 0, 0.5f);
        writeWav (t.folder.getChildFile ("cab.wav"), cab, 48000);

        const auto amp = s.addFile (t.folder.getChildFile ("amp 2.nam"));
        const auto cabId = s.addFile (t.folder.getChildFile ("cab.wav"));
        const auto eq = s.add (BlockType::eq, 1);
        check (s.addFile (t.folder.getChildFile ("notes.txt")) == 0, "Ignores unrelated files");
        check (pumpUntil ([&] { return ! s.isLoading(); }, 10000), "Loads in the background");
        check (s.find (amp)->error.isEmpty() && s.find (cabId)->error.isEmpty(), "No errors");
        s.find (eq)->param ("mid")->set (-4.5f);
        s.find (amp)->param ("output")->set (-3);
        s.setBypassed (cabId, true);

        s.stepFile (amp, 1);
        s.stepFile (amp, 1); // before the first has finished
        pumpUntil ([&] { return ! s.isLoading(); }, 10000);
        check (s.find (amp)->file.getFileName() == "amp 1.nam", "Next file twice: 2 -> 10 -> 1, in natural order: " + s.find (amp)->file.getFileName());
        checkNear (s.find (amp)->param ("output")->get(), -3, 0, "Knobs survive a model change");

        t.folder.getChildFile ("broken.nam").replaceWithText ("{}");
        s.loadFile (amp, t.folder.getChildFile ("broken.nam"));
        pumpUntil ([&] { return ! s.isLoading(); }, 10000);
        check (s.find (amp)->error.isNotEmpty() && dynamic_cast<NamBlock&> (*s.find (amp)).getModel() != nullptr && s.find (amp)->file.getFileName() == "amp 1.nam", "A failed load keeps the old model and says why");

        s.move (eq, 0);
        check (s.indexOf (eq) == 0 && s.indexOf (amp) == 1, "Reorders");
        e.inputGainDb = 3.5f;
        const auto preset = t.folder.getChildFile (juce::String (u8"프리셋.pedalo"));
        check (s.savePreset (preset), "Saves a preset");
        const auto before = s.toTree();
        loadFileChain (s);
        e.inputGainDb = 0;
        check (s.loadPreset (preset) && pumpUntil ([&] { return ! s.isLoading(); }, 10000), "Loads it back");
        check (s.toTree().isEquivalentTo (before), "Preset round trip is lossless");
        checkNear (e.inputGainDb, 3.5, 0, "Global gain is restored");

        // Missing files are remembered, so moving a folder back repairs the preset
        t.folder.getChildFile ("amp 1.nam").deleteFile();
        s.loadPreset (preset);
        pumpUntil ([&] { return ! s.isLoading(); }, 10000);
        check (s.blocks()[1]->error.isNotEmpty() && s.toTree().isEquivalentTo (before), "A missing model is reported, and kept in the preset");

        t.folder.getChildFile ("bad.pedalo").replaceWithText ("<PEDALO version=\"1\"><BLOCK type=\"eq\" mid=\"nan\" bass=\"9999\"/><BLOCK type=\"future\"/></PEDALO>");
        check (s.loadPreset (t.folder.getChildFile ("bad.pedalo")) && s.blocks().size() == 1 && s.blocks()[0]->param ("bass")->get() == 15.0f && std::isfinite (s.blocks()[0]->param ("mid")->get()), "Out-of-range values are tamed");
        t.folder.getChildFile ("bad.pedalo").replaceWithText ("garbage");
        check (! s.loadPreset (t.folder.getChildFile ("bad.pedalo")) && s.blocks().size() == 1, "A damaged preset is refused and changes nothing");

        {
            const auto a2 = s.addFile (models.getChildFile ("A2.nam"));
            const auto isLight = [&] { const auto b = std::dynamic_pointer_cast<NamBlock> (s.find (a2)); return b != nullptr && b->getModel() != nullptr && b->getModel()->isLight(); };
            s.setLightNam (true); // while it is loading
            pumpUntil ([&] { return ! s.isLoading() && isLight(); }, 20000);
            check (isLight(), "NAM LIGHT reaches a model that was still loading");
            s.find (a2)->param ("input")->set (3);
            s.setLightNam (false);
            pumpUntil ([&] { return ! s.isLoading(); }, 20000);
            check (! isLight() && s.find (a2)->param ("input")->get() == 3.0f, "Back to FULL, with its settings kept");
            s.remove (a2);
        }
        s.addFile (models.getChildFile ("A2.nam")); // left loading on purpose: shutting down must cope
    }
    pump (50);
    e.stop();
}

static void testMidi()
{
    using Kind = MidiTrigger::Kind;
    using M = juce::MidiMessage;
    TempFolder t;
    style::LookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel (&look);
    Engine e;
    e.start ({ 48000, 64 });
    {
        juce::AudioDeviceManager devices;
        juce::KnownPluginList list;
        PluginScanner scanner (list, {});
        Session s (e);
        MidiController midi (s);
        const AppFolders folders { t.folder };

        // Three presets: 1 has CC 20 on its EQ, 2 doesn't, 10 sorts last
        const auto eq = s.add (BlockType::eq);
        const auto gate = s.add (BlockType::gate);
        s.find (eq)->param ("bass")->set (1);
        s.find (eq)->midi = { Kind::cc, 1, 20 };
        s.savePreset (folders.presets().getChildFile ("1 clean.pedalo"));
        s.find (eq)->midi = {};
        s.find (eq)->param ("bass")->set (2);
        s.savePreset (folders.presets().getChildFile ("2 crunch.pedalo"));
        s.find (eq)->param ("bass")->set (10);
        s.savePreset (folders.presets().getChildFile ("10 lead.pedalo"));

        MainComponent m (s, devices, list, scanner, midi, folders);
        // Sent from another thread, as a driver would
        const auto send = [&] (std::initializer_list<M> messages, int gap = 60)
        {
            std::thread ([&] { for (auto& x : messages) { midi.handleIncomingMidiMessage (nullptr, x); juce::Thread::sleep (gap); } }).join();
            pump (30);
        };
        const auto cc = [] (int n, int v, int ch = 1) { return M::controllerEvent (ch, n, v); };
        const auto bass = [&] { return s.blocks()[0]->param ("bass")->get(); };
        const auto off = [&] (int i) { return s.blocks()[(size_t) i]->bypassed.load(); };

        send ({ M::programChange (1, 1) });
        checkNear (bass(), 2, 0, "PC 1 selects preset 2");
        send ({ M::programChange (1, 0) });
        checkNear (bass(), 1, 0, "PC 0 selects preset 1");
        send ({ M::programChange (1, 99) });
        checkNear (bass(), 1, 0, "A PC without a preset changes nothing");

        send ({ cc (20, 127), cc (20, 0) });
        check (off (0) && ! off (1), "A momentary press (127, 0) switches the block off");
        send ({ cc (20, 127), cc (20, 0) });
        check (! off (0), "... and the next one on again");
        send ({ cc (20, 127), cc (20, 127) });
        check (! off (0), "Switches that only ever send 127 toggle on each press");
        send ({ cc (20, 127), cc (20, 127), cc (20, 127) }, 5);
        check (off (0), "Contact bounce counts as one press");
        send ({});
        send ({ cc (20, 127), cc (20, 0), cc (20, 127), cc (20, 0), cc (20, 127), cc (20, 0) }, 3);
        const auto onAgain = ! off (0);
        juce::Thread::sleep (60);
        send ({ cc (20, 127), cc (20, 0), cc (20, 127), cc (20, 0) }, 3);
        check (onAgain && off (0), "... also when it bounces between on and off");
        send ({ cc (20, 127, 2), cc (21, 127) });
        check (off (0), "Other channels and controllers are ignored");
        send ({ cc (20, 0) });
        s.setBypassed (s.blocks()[0]->uid, false);

        midi.latching = true;
        send ({ cc (20, 0) });
        const auto afterOff = off (0);
        send ({ cc (20, 127) });
        check (afterOff && ! off (0), "Latching switches: 0 is off, 127 is on");
        juce::Thread::sleep (60);
        send ({ cc (20, 127), cc (20, 0), cc (20, 127), cc (20, 0) }, 3);
        check (off (0), "... and a bouncing one ends in its final state");
        send ({ cc (20, 127) });
        midi.latching = false;

        midi.learn ({ false, MidiController::nextPreset });
        send ({ cc (30, 0), cc (30, 127), cc (30, 0) });
        check (midi.getTrigger (MidiController::nextPreset) == MidiTrigger { Kind::cc, 1, 30 } && ! midi.learning(), "Learns a switch");
        checkNear (bass(), 1, 0, "Learning doesn't trigger the action");
        midi.learn ({ false, MidiController::previousPreset });
        send ({ M::noteOn (3, 60, (juce::uint8) 20), M::noteOff (3, 60) });
        send ({ cc (30, 127), cc (30, 0) });
        checkNear (bass(), 2, 0, "Next preset");
        send ({ cc (30, 127), cc (30, 0) });
        checkNear (bass(), 10, 0, "Next preset, in natural order");
        send ({ cc (30, 127), cc (30, 0) });
        checkNear (bass(), 1, 0, "Next preset wraps round");
        send ({ M::noteOn (3, 60, (juce::uint8) 20), M::noteOff (3, 60) });
        checkNear (bass(), 10, 0, "Previous preset, by a soft note");

        midi.learn ({ true, s.blocks()[1]->uid });
        send ({ cc (30, 127), cc (30, 0) });
        check (s.blocks()[1]->midi.number == 30 && ! midi.getTrigger (MidiController::nextPreset), "Reassigning a switch takes it from its old job");
        midi.learn ({ false, MidiController::mute });
        send ({ M::programChange (1, 5) });
        send ({ M::programChange (1, 5) });
        check (e.muted, "An assigned PC does its job instead of choosing a preset");
        send ({ M::programChange (1, 5) });
        check (! e.muted, "... and toggles");
        midi.learn ({ false, MidiController::tuner });
        send ({ cc (40, 127), cc (40, 0) });
        send ({ cc (40, 127), cc (40, 0) });
        check (e.tunerActive, "Tuner");
        send ({ cc (40, 127), cc (40, 0) });
        check (! e.tunerActive, "Tuner off");

        // Assignments live with the block: through moves, reloads and presets
        const auto id = s.blocks()[1]->uid;
        s.move (id, 0);
        send ({ cc (30, 127), cc (30, 0) });
        check (off (0) && ! off (1), "The switch follows its block when the chain is reordered");
        s.reload (id);
        check (s.find (id)->midi.number == 30, "... and survives a reload");
        const auto saved = s.toTree();
        loadFileChain (s);
        s.fromTree (saved);
        check (s.blocks()[0]->midi == MidiTrigger { Kind::cc, 1, 30 } && s.toTree().isEquivalentTo (saved), "... and is saved in the preset");

        MidiController other (s);
        midi.latching = true;
        midi.setTrigger (MidiController::nextPreset, { Kind::note, 16, 127 });
        other.fromXml (*midi.toXml());
        check (other.latching && other.getTrigger (MidiController::nextPreset) == MidiTrigger { Kind::note, 16, 127 } && other.toXml()->isEquivalentTo (midi.toXml().get(), true), "Settings round trip");
        pump (50);
        check (folders.midi().existsAsFile(), "Settings are written to disk");
        midi.latching = false;
        for (auto* bad : { "", "1:2", "9:1:1", "1:0:5", "1:17:5", "1:1:128", "x:y:z" })
            check (! MidiTrigger::fromString (bad), juce::String ("Refuses the trigger '") + bad + "'");

        // Ports: after replugging, Windows may hand out another identifier
        using D = juce::MidiDeviceInfo;
        const auto found = MidiController::match ({ D ("Pedal", "a"), D ("Pedal", "b"), D ("Gone", "z") }, { D ("Synth", "s"), D ("Pedal", "b"), D ("Pedal", "c") });
        check (found.size() == 2 && found[0].identifier == "b" && found[1].identifier == "c", "Finds replugged ports by name, without opening one twice");

        // An expression pedal flooding us must not hold up the switches or the UI
        const auto start = juce::Time::getMillisecondCounterHiRes();
        send ({});
        for (int k = 0; k < 20000; ++k)
            midi.handleIncomingMidiMessage (nullptr, cc (11, k % 128));
        pump (60);
        send ({ cc (30, 127) });
        check (juce::Time::getMillisecondCounterHiRes() - start < 1000, "20000 pedal messages are handled in " + juce::String (juce::Time::getMillisecondCounterHiRes() - start, 0) + " ms");

        // With an amp loading in the background, stepping quickly must end on the last one asked for
        s.addFile (models.getChildFile ("wavenet_a1_standard.nam"));
        pumpUntil ([&] { return ! s.isLoading(); }, 10000);
        s.savePreset (folders.presets().getChildFile ("2 crunch.pedalo"));
        for (int k : { 0, 1, 2, 1, 0 })
            midi.handleIncomingMidiMessage (nullptr, M::programChange (1, k));
        pumpUntil ([&] { return ! s.isLoading(); }, 10000);
        pump (60);
        check (! s.isLoading() && s.blocks().size() == 2 && bass() == 1.0f && m.getCurrentPreset().getFileName() == "1 clean.pedalo", "Fast preset changes end on the last one");

        // The presets that come with the app are listed before the player's own
        factory::writePresets (folders.factoryPresets());
        MainComponent withFactory (s, devices, list, scanner, midi, folders);
        const auto builtIn = factory::presetNames();
        withFactory.selectPresetNumber (0);
        const auto first = withFactory.getCurrentPreset();
        withFactory.selectPresetNumber (builtIn.size());
        check (first == folders.factoryPresets().getChildFile (builtIn[0] + ".pedalo") && withFactory.getCurrentPreset().getFileName() == "1 clean.pedalo", "Built-in presets come before the player's own");
        withFactory.stepPreset (-1);
        check (withFactory.getCurrentPreset().getFileNameWithoutExtension() == builtIn[builtIn.size() - 1], "... and can be stepped through with them");
        check (folders.presets().getNumberOfChildFiles (juce::File::findFiles) == 3, "... without adding files to the player's folder");
        pumpUntil ([&] { return ! s.isLoading(); }, 10000);
        juce::ignoreUnused (gate);

        MidiPanel panel (midi, s);
        pump (50);
        for (int k = 0; k < 10; ++k)
        {
            midi.learn ({ true, s.blocks()[0]->uid });
            pump (5);
            send ({ cc (50 + k, 127), cc (50 + k, 0) }, 2);
        }
        check (s.blocks()[0]->midi.number == 59, "The settings window follows along");

        // Assignments saved before the practice actions existed still load, and the new ones stay free
        {
            juce::XmlElement old ("MIDI");
            old.setAttribute ("next", MidiTrigger { Kind::cc, 1, 70 }.toString());
            old.setAttribute ("previous", MidiTrigger { Kind::cc, 1, 71 }.toString());
            old.setAttribute ("tuner", MidiTrigger { Kind::note, 2, 72 }.toString());
            old.setAttribute ("mute", MidiTrigger { Kind::program, 1, 73 }.toString());
            MidiController loaded (s);
            loaded.fromXml (old);
            auto free = true;
            for (int a = MidiController::looperPress; a < MidiController::numActions; ++a)
                free = free && ! loaded.getTrigger ((MidiController::Action) a);
            check (loaded.getTrigger (MidiController::nextPreset) == MidiTrigger { Kind::cc, 1, 70 } && loaded.getTrigger (MidiController::previousPreset) == MidiTrigger { Kind::cc, 1, 71 }
                       && loaded.getTrigger (MidiController::tuner) == MidiTrigger { Kind::note, 2, 72 } && loaded.getTrigger (MidiController::mute) == MidiTrigger { Kind::program, 1, 73 } && free,
                   "Old saved assignments still load");
            loaded.setTrigger (MidiController::record, { Kind::cc, 3, 9 });
            MidiController again (s);
            again.fromXml (*loaded.toXml());
            check (again.getTrigger (MidiController::record) == MidiTrigger { Kind::cc, 3, 9 } && again.getTrigger (MidiController::nextPreset) == MidiTrigger { Kind::cc, 1, 70 }, "... and the new ones are saved too");
        }

        // The practice actions
        {
            auto& p = e.practice;
            int takes = 0;
            withFactory.practice().newTake = [&] { return t.folder.getChildFile ("take " + juce::String (++takes)); };
            const auto process = [&] { run (e, std::vector<float> (640), 64); };
            midi.setTrigger (MidiController::looperPress, { Kind::cc, 1, 60 });
            midi.setTrigger (MidiController::looperStop, { Kind::cc, 1, 61 });
            midi.setTrigger (MidiController::rhythmPlay, { Kind::cc, 1, 62 });
            midi.setTrigger (MidiController::backingPlay, { Kind::cc, 1, 63 });
            midi.setTrigger (MidiController::record, { Kind::cc, 1, 64 });
            send ({ cc (60, 127), cc (60, 0) });
            process();
            check (p.looper.state() == Looper::State::recording, "Looper press: records");
            send ({ cc (60, 127), cc (60, 127), cc (60, 0) }, 5);
            process();
            check (p.looper.state() == Looper::State::playing, "... a bouncing press counts once");
            send ({ cc (61, 127), cc (61, 0) });
            process();
            check (p.looper.state() == Looper::State::stopped, "Looper stop");
            send ({ cc (62, 127), cc (62, 0) });
            const auto started = p.rhythm.isRunning();
            send ({ cc (62, 127), cc (62, 0) });
            check (started && ! p.rhythm.isRunning(), "Rhythm start and stop");
            send ({ cc (63, 127), cc (63, 0) });
            check (! p.player.isPlaying(), "Backing play without a song does nothing");
            send ({ cc (64, 127), cc (64, 0) });
            const auto recording = p.recorder.isRecording();
            process();
            send ({ cc (64, 127), cc (64, 0) });
            check (recording && pumpUntil ([&] { return ! p.recorder.isRecording() && ! withFactory.practice().isStopping(); }, 10000)
                       && t.folder.getChildFile ("take 1").getChildFile ("Mix.wav").existsAsFile(), "Record start and stop");

            midi.latching = true; // each message is a press for the looper; toggles follow the state
            send ({ cc (60, 127) });
            send ({ cc (60, 0) });
            process();
            check (p.looper.state() == Looper::State::overdubbing, "Latching: each message presses the looper (stopped, play, overdub)");
            send ({ cc (62, 0) });
            const auto stillStopped = ! p.rhythm.isRunning();
            send ({ cc (62, 127) });
            const auto on = p.rhythm.isRunning();
            send ({ cc (62, 127) });
            check (stillStopped && on && p.rhythm.isRunning(), "Latching: the rhythm follows the switch's state");
            send ({ cc (62, 0) });
            midi.latching = false;
            p.looper.clear();
            process();
        }
    }
    pump (30);
    e.stop();
    e.setChain ({});
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
}

static void testPlugin()
{
    TempFolder t;
    check (fixture.exists(), "Fixture plug-in was built");
    juce::KnownPluginList list;
    PluginScanner scanner (list, juce::File::getSpecialLocation (juce::File::currentExecutableFile));
    juce::Array<PluginScanner::Failure> failed;
    bool finished = false;
    scanner.onFinished = [&] (auto f) { failed = f; finished = true; };
    const auto scan = [&] (juce::StringArray files, const char* mode)
    {
        setEnvironment ("PEDALO_FIXTURE", mode);
        finished = false;
        scanner.startFiles (files);
        const auto ok = pumpUntil ([&] { return finished; }, 40000);
        setEnvironment ("PEDALO_FIXTURE", nullptr);
        return ok;
    };

    const auto garbage = t.folder.getChildFile ("garbage.vst3");
    garbage.replaceWithText ("not a dll");
    check (scan ({ garbage.getFullPathName() }, "") && failed.size() == 1, "A garbage .vst3 is reported: " + (failed.isEmpty() ? juce::String() : failed[0].reason));
    check (scan ({ fixture.getFullPathName() }, "crash") && failed.size() == 1 && list.getNumTypes() == 0, "We survive a plug-in that crashes while scanning: " + (failed.isEmpty() ? juce::String() : failed[0].reason));
    check (scan ({ fixture.getFullPathName() }, "crash-second") && failed.size() == 1 && list.getNumTypes() == 0, "A plug-in that can be listed but crashes when loaded is rejected");
    scanner.timeoutMs = 3000;
    check (scan ({ fixture.getFullPathName() }, "hang") && failed.size() == 1 && failed[0].reason == "Timed out", "We survive a plug-in that hangs");
    scanner.timeoutMs = 30000;
    check (scan ({ fixture.getFullPathName() }, "") && failed.isEmpty() && list.getNumTypes() == 1, "Finds a healthy plug-in");
    check (list.getBlacklistedFiles().size() == 1, "A plug-in that works again leaves the blacklist");
    if (list.getNumTypes() != 1)
        return;

    Engine e;
    e.start ({ 48000, 64 });
    {
        Session s (e);
        const auto uid = s.addPlugin (list.getTypes()[0]);
        check (pumpUntil ([&] { return ! s.isLoading(); }, 10000) && s.find (uid)->error.isEmpty(), "Hosts it " + s.find (uid)->error);
        const auto plug = [&] { return dynamic_cast<PluginBlock*> (s.find (uid).get()); };
        if (plug()->getInstance() == nullptr)
            return;
        const auto in = sine (1000, 48000, 24000, 0.4f);
        settle (e);
        checkNear (amplitude (run (e, in, 64), 1000, 48000, 12000), 0.2, 1e-3, "Audio goes through the plug-in");
        check (s.chainLatencySamples() == 64, "Its latency is reported");

        {
            // 64 samples late in lane A, against the same level in lane B: only silent if they are lined up
            const auto mix = s.split();
            s.move (uid, 0, Lane::a);
            const auto level = s.add (BlockType::eq, 0, Lane::b);
            s.find (level)->param ("level")->set (-6.0206f);
            s.find (mix)->param ("invertB")->set (1);
            pump (100);
            const auto hiss = noise (24000, 0.3f);
            const auto peak = [&] { settle (e); run (e, hiss, 64); const auto out = run (e, hiss, 64); float p = 0; for (size_t i = 12000; i < out.size(); ++i) p = juce::jmax (p, std::abs (out[i])); return p; };
            checkNear (peak(), 0, 1e-4, "Lanes with different latency are lined up to the sample");
            check (s.mixer()->delayOf (1) == 64 && s.chainLatencySamples() == 64, "The faster lane waits, and the latency is that of the slower one");
            const auto twin = s.addPlugin (list.getTypes()[0], -1, Lane::b);
            pumpUntil ([&] { return ! s.isLoading(); }, 10000);
            check (s.mixer()->delayOf (1) == 0 && s.chainLatencySamples() == 64, "The same latency in both lanes counts once");
            s.setBypassed (uid, true);
            check (s.mixer()->delayOf (0) == 64, "Switching a plug-in off lines them up again");
            s.setBypassed (uid, false);
            s.remove (twin);
            s.remove (level);
            s.unsplit (Lane::a);
            settle (e);
        }
        plug()->getInstance()->getParameters()[0]->setValueNotifyingHost (0.25f);
        run (e, in, 64);
        const auto saved = s.toTree();
        loadFileChain (s);
        settle (e);
        checkNear (amplitude (run (e, in, 64), 1000, 48000, 12000), 0.4, 1e-3, "Removing the plug-in takes it out of the signal");
        check (s.fromTree (saved) && pumpUntil ([&] { return ! s.isLoading(); }, 10000), "Restores a preset with a plug-in");
        settle (e);
        checkNear (amplitude (run (e, in, 64), 1000, 48000, 12000), 0.1, 1e-3, "The plug-in's own settings are restored");

        const auto id = s.blocks()[0]->uid;
        juce::StringArray names;
        for (auto* p : dynamic_cast<PluginBlock&> (*s.find (id)).getInstance()->getParameters())
        {
            names.add (p->getName (30));
            if (names.strings.getLast() == "Poison")
                p->setValueNotifyingHost (1.0f);
        }
        check (names.contains ("Poison"), "Plug-in parameters are visible: " + names.joinIntoString (", "));
        const auto out = run (e, in, 64);
        check (std::all_of (out.begin(), out.end(), [] (float x) { return std::isfinite (x); }) && s.find (id)->faulted, "A plug-in that outputs NaN is bypassed");
        pump (120);
        check (s.find (id)->error.isNotEmpty(), "... and the user is told");
        s.setBypassed (id, false);
        pumpUntil ([&] { return ! s.isLoading(); }, 10000);
        settle (e);
        checkNear (amplitude (run (e, in, 64), 1000, 48000, 12000), 0.1, 1e-3, "The power button revives it");

        {
            // Another plug-in in the same place: a copy of the same file, which is another one to the host
            auto other = list.getTypes()[0];
            const auto copy = t.folder.getChildFile ("Other.vst3");
            const juce::File original (other.fileOrIdentifier);
            check (original.isDirectory() ? original.copyDirectoryTo (copy) : original.copyFileTo (copy), "Copies the fixture");
            for (auto& f : copy.findChildFiles (juce::File::findFiles, true, original.getFileName()))
                f.moveFileTo (f.getSiblingFile ("Other.vst3")); // the module in a bundle has the bundle's name
            other.fileOrIdentifier = copy.getFullPathName();
            auto gone = other;
            gone.fileOrIdentifier = t.folder.getChildFile ("Gone.vst3").getFullPathName();
            gone.name = "Gone";

            const auto before = s.find (id);
            const auto place = s.indexOf (id);
            const auto count = s.blocks().size();
            s.changePlugin (id, gone);
            check (s.isLoading() && s.find (id) == before, "The old plug-in stays while another one loads");
            pumpUntil ([&] { return ! s.isLoading(); }, 10000);
            settle (e);
            checkNear (amplitude (run (e, in, 64), 1000, 48000, 12000), 0.1, 1e-3, "... and plays on if that fails");
            check (s.find (id) == before && before->error.startsWith ("Gone: "), "... which the card says: " + before->error);

            s.changePlugin (id, list.getTypes()[0]);
            check (! s.isLoading() && s.find (id) == before, "Choosing the same one leaves it and its settings alone");

            s.changePlugin (id, other);
            pumpUntil ([&] { return ! s.isLoading(); }, 10000);
            settle (e);
            check (s.indexOf (id) == place && s.blocks().size() == count && dynamic_cast<PluginBlock&> (*s.find (id)).description.fileOrIdentifier == other.fileOrIdentifier && s.find (id)->error.isEmpty(), "Another plug-in takes its place " + s.find (id)->error);
            checkNear (amplitude (run (e, in, 64), 1000, 48000, 12000), 0.2, 1e-3, "... with settings of its own, and is heard");

            s.setBypassed (id, true);
            s.changePlugin (id, list.getTypes()[0]);
            pumpUntil ([&] { return ! s.isLoading(); }, 10000);
            check (s.find (id)->bypassed && dynamic_cast<PluginBlock&> (*s.find (id)).description.fileOrIdentifier == list.getTypes()[0].fileOrIdentifier, "A block that is off stays off");
            s.setBypassed (id, false);

            // On the card: a click on the case or the arrow asks for another one, the wide button opens the editor
            struct Host : BlockCard::Listener
            {
                void cardDragged (BlockCard&, const juce::MouseEvent&, bool) override {}
                void openEditor (int) override { ++opened; }
                void choosePlugin (BlockCard&) override { ++chosen; }
                int opened = 0, chosen = 0;
            } host;
            BlockCard card (s, s.find (id), host);
            card.setSize (BlockCard::widthFor (*card.block), BlockCard::heightFor (*card.block));
            const auto press = [&] (juce::ModifierKeys mods)
            {
                const auto now = juce::Time::getCurrentTime();
                const juce::Point<float> p { 100, 120 };
                card.mouseUp (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p, mods, 0, 0, 0, 0, 0, &card, &card, now, p, now, 1, false));
            };
            press (juce::ModifierKeys::leftButtonModifier);
            check (host.chosen == 1 && host.opened == 0, "A click on a plug-in's card asks for another plug-in");
            press (juce::ModifierKeys::rightButtonModifier);
            check (host.chosen == 1, "... a right click doesn't");
            juce::Array<juce::TextButton*> buttons;
            for (auto* c : card.getChildren())
                if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && b->getY() > 30)
                    buttons.add (b);
            check (buttons.size() == 2 && ! buttons[0]->getBounds().intersects (buttons[1]->getBounds()) && card.getLocalBounds().contains (buttons[0]->getBounds().getUnion (buttons[1]->getBounds())), "Both of its buttons fit side by side");
            for (auto* b : buttons)
                b->onClick();
            check (host.chosen == 2 && host.opened == 1, "One opens the editor, the other asks for another plug-in");

            // The same for NAM and IR blocks, which list the files of their folder
            const auto folder = t.folder.getChildFile ("IRs");
            folder.createDirectory();
            juce::AudioBuffer<float> impulse (1, 64);
            impulse.clear();
            impulse.setSample (0, 0, 1);
            for (auto* name : { "10.wav", "2.wav", "1.wav" })
                writeWav (folder.getChildFile (name), impulse, 48000);
            folder.getChildFile ("notes.txt").replaceWithText ("x");
            const auto ir = s.addFile (folder.getChildFile ("2.wav"));
            const auto nam = s.addFile (models.getChildFile ("wavenet_a1_standard.nam"));
            pumpUntil ([&] { return ! s.isLoading(); }, 20000);
            juce::StringArray listed;
            for (auto& f : Session::filesBeside (*s.find (ir)))
                listed.add (f.getFileName());
            check (listed.joinIntoString (" ") == "1.wav 2.wav 10.wav", "The files beside an IR are listed in order: " + listed.joinIntoString (" "));
            check (Session::filesBeside (*s.find (nam)).contains (models.getChildFile ("wavenet_a1_standard.nam")), "... and those beside a NAM model");
            for (auto other2 : { nam, ir })
            {
                BlockCard file (s, s.find (other2), host);
                file.setSize (BlockCard::widthFor (*file.block), BlockCard::heightFor (*file.block));
                file.addToDesktop (0);
                file.setVisible (true);
                const auto now = juce::Time::getCurrentTime();
                file.mouseUp (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), { 20, 90 }, juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &file, &file, now, { 20, 90 }, now, 1, false));
                check (juce::PopupMenu::dismissAllActiveMenus(), "A click on its card offers them: " + s.find (other2)->displayName());
                pump (50);
            }
            s.remove (ir);
            s.remove (nam);
            settle (e);
        }

        // A plug-in in a modal loop of its own: others may be removed, but nothing may be deleted under it
        PluginReaper::graceMs = 200;
        pumpUntil ([] { return PluginReaper::numWaiting() == 0; }, 5000);
        const auto second = s.addPlugin (list.getTypes()[0]);
        pumpUntil ([&] { return ! s.isLoading(); }, 10000);
        settle (e);
        s.remove (second);
        s.forgetSteps(); // undo would keep it
        settle (e);
        s.addPlugin (list.getTypes()[0]);
        pumpUntil ([&] { return ! s.isLoading(); }, 10000);
        settle (e);
        pumpUntil ([] { return PluginReaper::numWaiting() == 0; }, 5000);
        s.remove (s.blocks()[1]->uid);
        s.forgetSteps();
        run (e, in, 64);
        e.collectGarbage();
        const auto waiting = PluginReaper::numWaiting();
        setEnvironment ("PEDALO_FIXTURE", "modal");
        s.toTree();
        setEnvironment ("PEDALO_FIXTURE", nullptr);
        check (waiting == 1 && PluginReaper::numWaiting() == 1, "Nothing is deleted while a plug-in runs its own modal loop");
        check (pumpUntil ([] { return PluginReaper::numWaiting() == 0; }, 5000), "... and it is deleted afterwards");

        // Uninstalled plug-in: state must survive a load/save cycle
        auto missing = saved.createCopy();
        auto child = missing.getChild (0);
        child.setProperty ("plugin", child["plugin"].toString().replace ("HostFixture.vst3", "Gone.vst3"), nullptr);
        s.fromTree (missing);
        pumpUntil ([&] { return ! s.isLoading(); }, 10000);
        check (s.blocks()[0]->error.isNotEmpty() && s.toTree().getChild (0)["state"] == child["state"], "A missing plug-in is reported and its settings are kept: " + s.blocks()[0]->error);
    }
    pump (50);
    e.stop();
    e.setChain ({});
    PluginReaper::collectAll();
    check (PluginReaper::numWaiting() == 0, "Shutdown leaves no plug-in behind");
}

static void testTuner()
{
    struct { const char* name; double hz; } strings[] { { "B0", 30.868 }, { "E1", 41.203 }, { "D2", 73.416 }, { "E2", 82.407 }, { "A2", 110.0 }, { "D3", 146.832 }, { "G3", 195.998 }, { "B3", 246.942 }, { "E4", 329.628 }, { "E6", 1318.51 } };
    for (auto sr : { 44100.0, 48000.0, 96000.0 })
    {
        double worst = 0;
        bool namesRight = true;
        const auto size = juce::jlimit (2048, PitchDetector::windowSize, (int) (sr * 0.09));
        for (auto& s : strings)
            for (auto cents : { -20.0, 0.0, 7.0 })
            {
                // Plucked-string-like: weak fundamental, strong 2nd harmonic, some hiss
                const auto hz = s.hz * std::pow (2.0, cents / 1200);
                auto x = noise (size, 0.002f);
                for (int i = 0; i < size; ++i)
                    for (int h = 1; h <= 6; ++h)
                        x[(size_t) i] += (float) (0.1 * (h == 1 ? 0.5 : 1.0 / h) * std::sin (juce::MathConstants<double>::twoPi * hz * h * i / sr + h));
                const auto found = PitchDetector::detect (x.data(), size, sr);
                if (! found) { namesRight = false; std::cout << "        nothing found for " << s.name << std::endl; continue; }
                const auto n = PitchDetector::toNote (*found);
                namesRight = namesRight && n.name == s.name;
                worst = juce::jmax (worst, std::abs (n.cents - cents));
            }
        check (namesRight, juce::String (sr) + " Hz: every string is named correctly");
        check (worst < 2.0, juce::String (sr) + " Hz: worst error " + juce::String (worst, 2) + " cents");
    }
    const auto hiss = noise (4096, 0.0005f);
    check (! PitchDetector::detect (hiss.data(), 4096, 48000), "Silence shows no note");
}

/** The practice window: both languages, a desktop window and a phone, and what its buttons do. */
static void testPracticeUi (Engine& e, MainComponent& m, const juce::File& folder, const juce::File& snapshots)
{
    auto& host = m.practice();
    auto& p = e.practice;
    int takes = 0;
    host.newTake = [&] { return folder.getChildFile ("Recordings").getChildFile ("take " + juce::String (++takes)); };
    const auto block = [&] (int n = 1) { std::vector<float> silence ((size_t) n * 64); run (e, silence, 64); pump (60); }; // then the window catches up
    const auto hangul = [] (const juce::String& t) { for (auto c : t) if (c >= 0xac00 && c <= 0xd7a3) return true; return false; };
    std::function<void (juce::Component&, juce::StringArray&)> texts = [&] (juce::Component& c, juce::StringArray& found)
    {
        found.add (c.getTitle());
        if (auto* b = dynamic_cast<juce::Button*> (&c)) { found.add (b->getButtonText()); found.add (b->getTooltip()); }
        if (auto* x = dynamic_cast<juce::ComboBox*> (&c))
            for (int i = 0; i < x->getNumItems(); ++i)
                found.add (x->getItemText (i));
        for (auto* child : c.getChildren())
            texts (*child, found);
    };
    std::function<juce::Button* (juce::Component&, const juce::String&)> find = [&] (juce::Component& c, const juce::String& name) -> juce::Button*
    {
        if (auto* b = dynamic_cast<juce::Button*> (&c); b != nullptr && (b->getButtonText() == name || b->getTitle() == name))
            return b;
        for (auto* child : c.getChildren())
            if (child->isVisible())
                if (auto* b = find (*child, name))
                    return b;
        return nullptr;
    };
    const auto save = [&] (juce::Component& c, const juce::String& name)
    {
        if (snapshots == juce::File())
            return;
        const auto f = snapshots.getChildFile (name + ".png");
        f.deleteFile();
        juce::FileOutputStream stream (f);
        juce::PNGImageFormat().writeImageToStream (c.createComponentSnapshot (c.getLocalBounds()), stream);
    };

    // Something in every part, so that every row shows
    const auto song = folder.getChildFile ("song.wav"), bass = folder.getChildFile ("bass.wav");
    {
        juce::AudioBuffer<float> b (2, 48000 * 4);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < b.getNumSamples(); ++i)
                b.setSample (ch, i, 0.3f * (float) std::sin (i * 0.02) * (float) std::exp (-(i % 12000) / 4000.0));
        writeWav (song, b, 48000);
        writeWav (bass, b, 44100);
    }
    const auto loaded = [&] { return pumpUntil ([&] { return p.player.isLoaded() && ! p.player.isLoading(); }, 10000); };

    juce::StringArray problems, korean;
    for (auto lang : { language::Choice::korean, language::Choice::english })
    {
        language::choose (lang);
        const auto tag = lang == language::Choice::korean ? juce::String ("ko") : juce::String ("en");
        for (auto [width, height] : { std::pair { 620, 700 }, { 360, 640 }, { 1212, 476 } }) // a window, a phone, and in the main window
        {
            host.load ({ song, bass });
            loaded();
            for (int tab = 0; tab < PracticePanel::numKinds; ++tab)
            {
                PracticePanel panel (host, (PracticePanel::Kind) tab);
                panel.setSize (width, height);
                pump (60);
                for (auto& x : PracticePanel::cutOff (panel))
                    problems.add (tag + " " + juce::String (width) + " tab " + juce::String (tab) + ": " + x);
                juce::StringArray found;
                texts (panel, found);
                if (lang == language::Choice::english)
                    for (auto& x : found)
                        if (hangul (x.replace (folder.getFullPathName(), {})))
                            korean.add (x);
                const auto name = "practice-" + tag + "-" + juce::String (width) + "-" + juce::String (tab);
                save (panel, name);
                if (width == 360) // the whole page, as it scrolls
                {
                    panel.setSize (width, 1400);
                    save (panel, name + "-all");
                    panel.setSize (width, height);
                }
            }
        }
    }
    // Tempo and key of a song: A minor chords at 120
    {
        const auto known = folder.getChildFile ("known.wav");
        juce::AudioBuffer<float> b (2, 48000 * 16);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                const auto root = (i / 96000) % 4 == 1 ? 146.83 : (i / 96000) % 4 == 3 ? 164.81 : 110.0; // i iv i v
                float v = 0;
                for (auto ratio : { 1.0, 1.18921, 1.49831 })
                    v += 0.1f * (float) std::sin (juce::MathConstants<double>::twoPi * root * ratio * i / 48000);
                b.setSample (ch, i, v * (float) std::exp (-(i % 24000) / 8000.0));
            }
        writeWav (known, b, 48000);
        host.load ({ known });
        check (loaded() && pumpUntil ([&] { return ! p.player.isAnalysing(); }, 10000), "Practice: the song is analysed after loading");
        for (auto lang : { language::Choice::korean, language::Choice::english })
            for (auto width : { 360, 1212 })
            {
                language::choose (lang);
                PracticePanel panel (host, PracticePanel::backing);
                panel.setSize (width, 640);
                pump (60);
                for (auto& x : PracticePanel::cutOff (panel))
                    problems.add ("tempo " + juce::String (width) + ": " + x);
                juce::StringArray shown;
                texts (panel, shown);
                if (! shown.joinIntoString ("\n").contains ("120 BPM") || ! shown.joinIntoString ("\n").contains ("Am"))
                    problems.add ("no tempo or key at " + juce::String (width) + " (" + p.player.analysis().heard (1, 0) + ")");
                if (find (panel, lang == language::Choice::korean ? juce::String (juce::CharPointer_UTF8 ("\xed\x85\x9c\xed\x8f\xac \xec\x93\xb0\xea\xb8\xb0 \xe2\x96\xbe")) : juce::String (juce::CharPointer_UTF8 ("Use tempo \xe2\x96\xbe"))) == nullptr)
                    problems.add ("no tempo button at " + juce::String (width));
                save (panel, "practice-tempo-" + juce::String (lang == language::Choice::korean ? "ko-" : "en-") + juce::String (width));
            }

        // Where the song is, and going elsewhere by the bar under the waveform (320 px for 16 seconds)
        {
            parts::Wave wave (p.player);
            wave.setSize (320, 104);
            wave.refresh();
            const auto mouse = [&wave] (float x, float y, float downX, bool dragged)
            {
                const auto now = juce::Time::getCurrentTime();
                return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), { x, y }, juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &wave, &wave, now, { downX, y }, now, 1, dragged);
            };
            const float onBar = 104 - parts::Wave::barHeight / 2.0f;
            wave.mouseDown (mouse (20, onBar, 20, false));
            wave.mouseDrag (mouse (160, onBar, 20, true));
            block (30);
            const auto during = p.player.position();
            wave.mouseUp (mouse (160, onBar, 20, true));
            block (30);
            check (std::abs (during - 8) < 0.05 && std::abs (p.player.position() - 8) < 0.05 && ! p.player.hasLoop(), "Waveform: dragging the bar goes there and sets no loop (" + juce::String (during, 2) + " s)");
            const auto picture = wave.createComponentSnapshot (wave.getLocalBounds());
            save (wave, "practice-wave");
            const auto played = picture.getPixelAt (80, 42), ahead = picture.getPixelAt (240, 42);
            check (played.getRed() > played.getBlue() + 60 && std::abs (ahead.getRed() - ahead.getBlue()) < 40, "Waveform: what has been played is coloured, the rest isn't");

            p.player.play();
            block (30);
            wave.mouseDown (mouse (160, onBar, 160, false));
            wave.mouseDrag (mouse (40, onBar, 160, true));
            block (30);
            check (p.player.position() > 7.9, "Waveform: while it plays, the song goes on until the handle is let go");
            wave.mouseUp (mouse (40, onBar, 160, true));
            block (30);
            check (p.player.isPlaying() && p.player.position() > 1.9 && p.player.position() < 2.6, "Waveform: ... and then plays from there (" + juce::String (p.player.position(), 2) + " s)");
            p.player.pause();
            wave.mouseDrag (mouse (100, 40, 60, true));
            check (p.player.hasLoop() && std::abs (p.player.loopStartSeconds() - 3) < 0.05 && std::abs (p.player.loopEndSeconds() - 5) < 0.05, "Waveform: dragging over the peaks still sets the loop");
            p.player.clearLoop();
        }
        host.load ({ song, bass });
        loaded();
    }
    check (problems.isEmpty(), "Practice: no text is cut off in either language, window or phone: " + problems.joinIntoString (" | "));
    check (korean.isEmpty(), "Practice: no Korean is left in English: " + korean.joinIntoString (" | "));
    language::choose (language::Choice::english);
    m.retranslate();

    PracticePanel rhythmPanel (host, PracticePanel::rhythm), songPanel (host, PracticePanel::backing), looperPanel (host, PracticePanel::looper), panel (host, PracticePanel::recording);
    juce::Component* on = &rhythmPanel;
    const auto click = [&] (const juce::String& name)
    {
        auto* b = find (*on, name);
        if (b == nullptr || ! b->isEnabled())
            return false;
        b->triggerClick();
        pump (40);
        return true;
    };

    // Rhythm
    pump (40);
    check (click ("Start") && p.rhythm.isRunning() && click ("Stop") && ! p.rhythm.isRunning(), "Practice: Start and Stop run the rhythm");
    const auto before = p.rhythm.pattern();
    p.rhythm.setHit (Drum::click, 1, 0);
    pump (60);
    check (click ("Reset") && p.rhythm.pattern().hits == before.hits, "Practice: Reset undoes an edited pattern");
    for (auto width : { 360, 620 })
    {
        p.rhythm.setPattern (Rhythm::builtIn()[9]); // rock: every drum has a row
        PracticePanel drums (host, PracticePanel::rhythm);
        drums.setSize (width, 700);
        p.rhythm.start();
        block (400);
        check (PracticePanel::cutOff (drums).isEmpty() && p.rhythm.currentStep() >= 0, "Practice: the drum grid fits at " + juce::String (width) + " px, with the playing step");
        save (drums, "practice-en-" + juce::String (width) + "-drums");
        p.rhythm.stop();
        p.rhythm.setPattern (Rhythm::builtIn()[0]);
    }
    e.bpm = 90;
    for (int k = 0; k < 4; ++k)
    {
        click ("Tap");
        juce::Thread::sleep (460);
    }
    checkNear (e.bpm, 120, 8, "Practice: tapping every 0.5 s gives about 120 BPM");
    m.setSize (1240, 640);
    pump (60);
    check (click ("Start") && pumpUntil ([&] { return find (m, "Rhythm") != nullptr && find (m, "Rhythm")->getToggleState(); }, 1000) && ! find (m, "Backing track")->getToggleState(), "Practice: the rhythm button in the top bar is lit while it plays");
    click ("Stop");

    // Backing track
    on = &songPanel;
    host.load ({ song, bass });
    loaded();
    pump (60);
    check (click ("Play") && p.player.isPlaying() && click ("Pause") && ! p.player.isPlaying(), "Practice: Play and Pause");
    p.player.seek (1.0);
    block();
    click ("Set A");
    p.player.seek (2.0);
    block();
    click ("Set B");
    check (p.player.hasLoop() && std::abs (p.player.loopStartSeconds() - 1) < 0.01 && std::abs (p.player.loopEndSeconds() - 2) < 0.01, "Practice: A and B set the loop at the position");
    check (click ("Clear loop") && ! p.player.hasLoop(), "Practice: Clear loop");
    check (click ("Mute song") && p.player.tracks[0].muted && click ("Solo bass") && p.player.tracks[1].soloed, "Practice: each track mutes and solos");
   #if PEDALO_SEPARATION
    host.load ({ song });
    loaded();
    pump (60);
    check (click ("Split into tracks") && find (songPanel, "Download") != nullptr && find (songPanel, "Cancel") != nullptr, "Practice: splitting first explains the model, with Download and Cancel");
    check (click ("Cancel") && find (songPanel, "Download") == nullptr && host.separator.state() == Separator::State::idle && ! host.separator.modelFile().exists(), "... and Cancel downloads nothing");
    {
        juce::Array<juce::File> stems;
        for (auto* name : Separator::stemNames)
        {
            stems.add (folder.getChildFile (juce::String (name) + ".wav"));
            song.copyFileTo (stems.getLast());
        }
        host.separator.onFinished (stems, {});
        loaded();
        pump (60);
        check (p.player.numTracks() == 6 && p.player.tracks[4].muted && ! p.player.tracks[0].muted, "Practice: the six tracks come in with the guitar muted");
        save (songPanel, "practice-en-stems");
    }
   #endif
    check (click ("Unload") && ! p.player.isLoaded(), "Practice: Unload");

    // Looper
    on = &looperPanel;
    pump (40);
    check (click ("Record"), "Practice: the looper's big button");
    block();
    check (p.looper.state() == Looper::State::recording, "... records");
    block (100);
    click ("Play");
    block();
    check (p.looper.state() == Looper::State::playing && click ("Stop"), "... plays, and stops");
    block();
    check (p.looper.state() == Looper::State::stopped && click ("Clear"), "... and clears");
    block();
    check (p.looper.state() == Looper::State::empty, "... to empty");

    // Count-in: from the same buttons, with the beat to be seen on them
    {
        p.countInBars = 1;
        const auto cut = [&] (PracticePanel& x, const juce::String& name)
        {
            for (auto [w, h] : { std::pair { 1100, 560 }, { 720, 560 }, { 360, 640 } })
            {
                x.setSize (w, h);
                pump (60);
                check (PracticePanel::cutOff (x).isEmpty(), "Count-in: " + name + " fits at " + juce::String (w) + " " + PracticePanel::cutOff (x).joinIntoString (" | "));
                save (x, "count-" + name + "-" + juce::String (w));
            }
        };
        click ("Record");
        block (5);
        pump (60);
        check (p.isCounting (Practice::looperTake) && find (looperPanel, "1") != nullptr, "Count-in: the looper's button shows the beat");
        cut (looperPanel, "looper");
        check (click ("1") && ! p.isCounting() && find (looperPanel, "Record") != nullptr, "... and cancels it");

        host.load ({ song });
        loaded();
        on = &songPanel;
        p.player.setLoop (1, 2);
        pump (60); // the page sees the song
        check (click ("Play") && p.isCounting (Practice::songLoop) && ! p.player.isPlaying() && host.isPlaying(), "Count-in: Play counts before a marked part");
        block (5);
        pump (60);
        cut (songPanel, "backing");
        host.togglePlay();
        check (! p.isCounting() && ! host.isPlaying(), "... and pressed again, doesn't play");
        p.player.clearLoop();
        host.togglePlay();
        check (p.player.isPlaying(), "Count-in: without a marked part the song starts at once");
        host.stopPlaying();

        const auto before = host.lastTake;
        on = &panel;
        check (host.startRecording() && p.recorder.isWaiting() && host.lastTake != before, "Count-in: recording counts first");
        const auto empty = host.lastTake;
        block (5);
        pump (60);
        cut (panel, "recording");
        check (host.livePeaks.empty(), "... with nothing drawn yet");
        bool closed = false;
        host.stopRecording ([&] { closed = true; });
        check (closed && ! p.recorder.isRecording() && host.lastTake == before && ! empty.exists(), "... and stopped while counting, leaves no take");
        host.unload();
        p.countInBars = 0;
        on = &looperPanel;
    }

    // Jam tracks: the list, and a scale that goes with the track
    {
        {
            for (auto lang : { language::Choice::korean, language::Choice::english })
            {
                language::choose (lang);
                PracticePanel x (host, PracticePanel::jam);
                x.setSize (792, 390);
                pump (60);
                check (PracticePanel::cutOff (x).isEmpty(), "Jam tracks: an empty list says what to do " + PracticePanel::cutOff (x).joinIntoString (" | "));
                save (x, juce::String ("practice-jam-empty-") + (lang == language::Choice::korean ? "ko" : "en"));
            }
        }
        for (int i = 0; i < 24; ++i)
            host.jam().add ({ "testVideo" + juce::String (i).paddedLeft ('0', 2), (i % 3 == 0 ? "Slow Blues Jam in Bb minor " : "Funk Groove Backing Track ") + juce::String (i + 1), "Test channel " + juce::String (i % 4), i % 3 == 0 ? "Bbm" : i % 3 == 1 ? "E" : "D dorian", 60 + i * 4, { i % 3 == 0 ? 0 : 7 } });
        PracticePanel jamPanel (host, PracticePanel::jam);
        jamPanel.setSize (1212, 476);
        pump (60);
        juce::ListBox* list = nullptr;
        juce::TextEditor* search = nullptr;
        std::map<juce::String, juce::ComboBox*> boxes;
        std::function<void (juce::Component&)> look = [&] (juce::Component& c)
        {
            if (auto* l = dynamic_cast<juce::ListBox*> (&c)) list = l;
            if (auto* t = dynamic_cast<juce::TextEditor*> (&c); t != nullptr && search == nullptr) search = t;
            if (auto* b = dynamic_cast<juce::ComboBox*> (&c)) boxes[b->getTitle()] = b;
            for (auto* child : c.getChildren())
                look (*child);
        };
        look (jamPanel);
        auto* rows = list->getListBoxModel();
        const auto all = rows->getNumRows();
        search->setText ("blues bb minor", true);
        pump (60);
        const auto few = rows->getNumRows();
        check (all == (int) host.jam().tracks.size() && few == 8, "Jam tracks: " + juce::String (all) + " in the list, " + juce::String (few) + " after a search");
        list->selectRow (0);
        pump (60);
        check (boxes["Root"]->getText() == "Bb" && boxes["Scale"]->getText() == "Minor pentatonic", "Jam tracks: the fretboard takes the key of the track: " + boxes["Root"]->getText() + " " + boxes["Scale"]->getText());
        for (auto [width, height] : { std::pair { 1212, 476 }, { 792, 390 }, { 360, 1500 } })
        {
            jamPanel.setSize (width, height);
            pump (60);
            check (PracticePanel::cutOff (jamPanel).isEmpty(), "Jam tracks: a chosen track fits at " + juce::String (width) + " " + PracticePanel::cutOff (jamPanel).joinIntoString (" | "));
            save (jamPanel, "practice-jam-" + juce::String (width));
        }
        boxes["Instrument"]->setSelectedId (4);
        pump (60);
        check (boxes["Tuning"]->getNumItems() == 1, "Jam tracks: each instrument has its tunings");
        boxes["Instrument"]->setSelectedId (1);
        search->setText ("no such track at all", true);
        pump (60);
        check (rows->getNumRows() == 0, "Jam tracks: a search can find nothing");

        // Adding one
        jamPanel.setSize (792, 390);
        const auto field = [&] (const juce::String& title) -> juce::TextEditor*
        {
            juce::TextEditor* found = nullptr;
            std::function<void (juce::Component&)> visit = [&] (juce::Component& c)
            {
                if (auto* e = dynamic_cast<juce::TextEditor*> (&c); e != nullptr && e->getTitle() == title)
                    found = e;
                for (auto* child : c.getChildren())
                    visit (*child);
            };
            visit (jamPanel);
            return found;
        };
        const auto pressIn = [&] (const juce::String& name) { auto* b = find (jamPanel, name); if (b != nullptr) b->onClick(); pump (60); return b != nullptr; };
        check (pressIn ("+ Add") && field ("Link or file") != nullptr && field ("Link or file")->getParentComponent()->isVisible(), "Jam tracks: a form to add one");
        check (PracticePanel::cutOff (jamPanel).isEmpty(), "Jam tracks: the form fits " + PracticePanel::cutOff (jamPanel).joinIntoString (" | "));
        save (jamPanel, "practice-jam-add");
        pressIn ("Save");
        check (host.jam().tracks.size() == 24, "Jam tracks: nothing is added without a link");
        field ("Link or file")->setText ("https://youtu.be/abcDEF_-123", true);
        field ("Title")->setText ("My jam", true);
        field ("BPM")->setText ("95", true);
        boxes.clear();
        look (jamPanel);
        boxes["Key"]->setSelectedItemIndex (4, juce::sendNotificationSync); // D
        boxes["Mode"]->setSelectedItemIndex (1, juce::sendNotificationSync);
        pressIn ("Save");
        const auto* added = host.jam().find ("abcDEF_-123");
        check (added != nullptr && added->keyText == "Dm" && added->bpm == 95 && rows->getNumRows() == 25 && boxes["Root"]->getText() == "D", "Jam tracks: one is added, chosen and shown with the scale of its key");
        save (jamPanel, "practice-jam-own");
        check (pressIn ("Edit") && field ("Title")->getText() == "My jam" && boxes["Key"]->getText() == "D" && boxes["Mode"]->getText() == "minor", "Jam tracks: it can be changed");
        pressIn ("Delete");
        check (host.jam().find ("abcDEF_-123") != nullptr && pressIn ("Really delete") && host.jam().find ("abcDEF_-123") == nullptr, "Jam tracks: ... and deleted, after asking");
        // Files and streams
        TempFolder jamFiles;
        const auto song = jamFiles.folder.getChildFile (juce::String (u8"슬로우 Blues in Am 70 bpm.mp3"));
        const auto clip = jamFiles.folder.getChildFile ("Funk #2 50% a+b.mp4");
        song.replaceWithText ("x");
        clip.replaceWithText ("x");
        pressIn ("+ Add");
        field ("Link or file")->setText (song.getFullPathName(), true);
        pump (60);
        check (field ("Title")->getText() == song.getFileNameWithoutExtension() && field ("BPM")->getText() == "70", "Jam tracks: a file names itself, with its key and tempo");
        check (PracticePanel::cutOff (jamPanel).isEmpty(), "Jam tracks: the form fits with a file " + PracticePanel::cutOff (jamPanel).joinIntoString (" | "));
        save (jamPanel, "practice-jam-file-form");
        pressIn ("Save");
        const auto* filed = host.jam().find (JamTracks::idOf (song));
        check (filed != nullptr && filed->keyText == "Am" && boxes["Root"]->getText() == "A" && find (jamPanel, "Show in folder") != nullptr, "Jam tracks: a file is added and chosen");
        save (jamPanel, "practice-jam-file");
        check (jamPanel.isInterestedInFileDrag ({ clip.getFullPathName() }) && ! jamPanel.isInterestedInFileDrag ({ "x.txt" }), "Jam tracks: takes files that are dropped on it");
        jamPanel.filesDropped ({ clip.getFullPathName(), song.getFullPathName(), jamFiles.folder.getChildFile ("x.txt").getFullPathName() }, 0, 0);
        check (host.jam().tracks.size() == 26 && host.jam().find (JamTracks::idOf (clip)) != nullptr && ! host.practice.player.isLoading(), "Jam tracks: ... and adds those that are new");
        pressIn ("+ Add");
        field ("Link or file")->setText ("https://radio.example.com/live/Blues_Radio.m3u8?x=1", true);
        pump (60);
        check (field ("Title")->getText() == "Blues Radio", "Jam tracks: a stream names itself");
        pressIn ("Save");
        check (host.jam().tracks.size() == 27 && find (jamPanel, "Open in browser") != nullptr, "Jam tracks: a stream is added");
    }

    // Recording
    on = &panel;
    pump (40);
    check (click ("Start recording") && p.recorder.isRecording(), "Practice: Start recording");
    block (200);
    check (click ("Stop recording") && pumpUntil ([&] { return host.mixReady; }, 10000), "... and Stop writes Mix.wav");
    check (host.lastTake.getChildFile ("Guitar.wav").existsAsFile() && host.lastTake.getChildFile ("DI.wav").existsAsFile() && host.lastTake.getParentDirectory() == folder.getChildFile ("Recordings"), "... in a folder of its own");
    check (pumpUntil ([&] { return p.player.take (0).has_value(); }, 10000) && (pump (80), true) && find (*on, "Clear Guitar 1 (its files stay)")->isEnabled(), "Practice: the take lies on the first guitar lane");
    {
        const auto original = p.player.take (0)->file;
        check (find (panel, "Re-amp guitar 1")->isEnabled() && host.diOf (0) == original.getSiblingFile ("DI.wav") && click ("Re-amp guitar 1") && pumpUntil ([&] { return p.player.laneReamped() == 0; }, 10000), "Re-amp: the button sends the take's DI through the chain");
        pump (60);
        check (find (panel, "Re-amp guitar 1")->getToggleState(), "... and is lit");
        for (auto lang : { language::Choice::korean, language::Choice::english })
        {
            language::choose (lang);
            for (auto [w, h] : { std::pair { 1100, 560 }, { 720, 560 }, { 360, 640 } })
            {
                PracticePanel x (host, PracticePanel::recording);
                x.setSize (w, h);
                pump (60);
                check (PracticePanel::cutOff (x).isEmpty(), "Re-amp: fits at " + juce::String (w) + " " + PracticePanel::cutOff (x).joinIntoString (" | "));
                int boxes = 0;
                std::function<void (juce::Component&)> look = [&] (juce::Component& c)
                {
                    if (dynamic_cast<juce::ComboBox*> (&c) != nullptr && c.getWidth() >= 150 && c.isShowing() == x.isShowing())
                        ++boxes;
                    for (auto* child : c.getChildren())
                        look (*child);
                };
                look (x);
                const auto* stop = find (x, lang == language::Choice::korean ? tr (u8"멈추고 처음으로", u8"") : juce::String ("Stop and go to the start"));
                check (boxes == 1 && stop != nullptr && stop->getWidth() >= 32, "Recording: the count-in and Stop have their room at " + juce::String (w));
                save (x, juce::String ("reamp-") + (lang == language::Choice::korean ? "ko-" : "en-") + juce::String (w));
            }
        }
        std::atomic<bool> going { true };
        std::thread device ([&]
        {
            std::vector<float> in (64), l (64), r (64);
            const float* i[] { in.data() };
            float* o[] { l.data(), r.data() };
            for (; going; juce::Thread::sleep (1))
                e.process (i, 1, o, 2, 64);
        });
        check (click ("Apply tone to guitar 1") && pumpUntil ([&] { return ! host.isRendering() && p.player.take (0) && p.player.take (0)->file != original; }, 20000), "Re-amp: the take is made again");
        going = false;
        device.join();
        const auto now = p.player.take (0)->file;
        check (now.getFileName() == "Guitar re-amp.wav" && now.getParentDirectory() == original.getParentDirectory() && original.existsAsFile() && p.player.laneReamped() == -1 && host.diOf (0) == original.getSiblingFile ("DI.wav"),
               "... beside the one before, which stays, and can be made yet again");
        host.armedGuitar = 1;
        host.openTake (original.getSiblingFile ("DI.wav"));
        check (pumpUntil ([&] { return p.player.take (1).has_value(); }, 10000) && host.diOf (1).existsAsFile(), "Re-amp: a recording from before can be opened on a lane");
        p.player.clearTake (1);
        host.listenThroughChain (true);
        check (p.player.laneReamped() == -1, "... and an empty lane has nothing to send");
        pump (60);
    }
    {
        // Punch-in, through the host: what was played in the part, where it was heard, and the rest as it was
        const auto was = p.player.take (0);
        const auto folder = host.newTake().getParentDirectory().getChildFile ("long take");
        folder.createDirectory();
        const auto wav = [] (const juce::File& f, const std::vector<float>& x)
        {
            f.deleteFile();
            std::unique_ptr<juce::OutputStream> stream = f.createOutputStream();
            auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (48000).withNumChannels (1).withBitsPerSample (24));
            const float* ch[] { x.data() };
            writer->writeFromFloatArrays (ch, 1, (int) x.size());
        };
        const auto oldGuitar = noise (4 * 48000, 0.2f, 51), oldDi = noise (4 * 48000, 0.2f, 52), played = noise (12 * 48000, 0.1f, 53);
        wav (folder.getChildFile ("Guitar.wav"), oldGuitar);
        wav (folder.getChildFile ("DI.wav"), oldDi);
        host.armedGuitar = 0;
        p.player.seek (0);
        block();
        host.openTake (folder.getChildFile ("Guitar.wav"));
        pumpUntil ([&] { return p.player.take (0) && p.player.take (0)->file.getParentDirectory() == folder; }, 10000);
        p.player.clearLoop();
        pump (60);
        check (click ("Record the part only") && host.punching && ! host.startRecording() && host.messageIsError && ! p.recorder.isRecording(), "Punch-in: without a part nothing is recorded over: " + host.message);
        p.player.setLoop (0.1, 3.0); // the longest note
        {
            PracticePanel x (host, PracticePanel::recording);
            for (auto [w, h] : { std::pair { 360, 900 }, { 720, 700 } })
            {
                x.setSize (w, h);
                pump (60);
                check (PracticePanel::cutOff (x).isEmpty(), "Punch-in: fits at the start of the song " + PracticePanel::cutOff (x).joinIntoString (" | "));
            }
        }
        p.player.setLoop (2.5, 3.0);
        for (auto lang : { language::Choice::korean, language::Choice::english })
        {
            language::choose (lang);
            for (auto [w, h] : { std::pair { 1100, 700 }, { 720, 700 }, { 360, 900 } })
            {
                PracticePanel x (host, PracticePanel::recording);
                x.setSize (w, h);
                pump (60);
                check (PracticePanel::cutOff (x).isEmpty(), "Punch-in: fits at " + juce::String (w) + " " + PracticePanel::cutOff (x).joinIntoString (" | "));
                save (x, juce::String ("punch-") + (lang == language::Choice::korean ? "ko-" : "en-") + juce::String (w));
            }
        }
        const auto wasLatency = e.deviceLatencySamples.load();
        e.deviceLatencySamples = 300;
        size_t fed = 0;
        std::vector<float> heardAt (6 * 48000); // what was played, by the song's frame that was heard just then
        const auto feed = [&] (const std::function<bool()>& until)
        {
            std::vector<float> l (64), r (64);
            float* o[] { l.data(), r.data() };
            for (int k = 0; fed + 64 <= played.size() && ! until(); ++k, fed += 64)
            {
                const float* i[] { played.data() + fed };
                const auto going = p.player.isPlaying();
                e.process (i, 1, o, 2, 64);
                const auto at = (size_t) std::llround (p.player.blockStart() * 48000);
                if (going && at + 64 <= heardAt.size())
                    std::copy_n (i[0], 64, heardAt.begin() + (std::ptrdiff_t) at);
                if (k % 32 == 0)
                {
                    host.poll();
                    pump (2);
                }
            }
        };
        const auto apart = [] (const std::vector<float>& a, size_t i, const std::vector<float>& b, size_t j, size_t n) { float d = 0; for (size_t k = 0; k < n; ++k) d = juce::jmax (d, std::abs (a[i + k] - b[j + k])); return d; };
        for (auto bars : { 0, 1 })
        {
            const auto name = bars == 0 ? juce::String ("Punch-in") : juce::String ("Punch-in after a count-in");
            p.countInBars = bars;
            const auto before = p.player.take (0)->file;
            fed = 0;
            check (host.startRecording(), name + ": starts " + host.message);
            feed ([&] { return p.player.isPlaying() && p.player.position() > 2.7; });
            checkNear (p.takeStart.load(), bars == 0 ? 0.5 : 2.5, 0.01, name + ": begins");
            pump (80);
            if (bars == 0)
                save (panel, "punch-running");
            feed ([&] { return ! p.recorder.isRecording(); });
            check (pumpUntil ([&] { return ! host.isStopping() && p.player.take (0)->file != before; }, 10000), name + ": stops by itself: " + host.message);
            const auto now = p.player.take (0)->file;
            std::vector<float> di, guitar;
            Player::readMono (now.getSiblingFile ("DI.wav"), 48000, di);
            Player::readMono (now, 48000, guitar);
            check (now.getFileName() == "Guitar.wav" && di.size() == oldDi.size() && guitar.size() == oldGuitar.size() && p.player.take (0)->start == 0, name + ": the take keeps its length and place");
            const size_t joint = bars == 0 ? 0 : 144; // after a count-in there is nothing before the part to fade in
            check (apart (di, 120000 + joint, heardAt, 120300 + joint, 24000 - joint) < 1e-6f, name + ": the part is what was played to it, without the latency (" + juce::String (apart (di, 120000 + joint, heardAt, 120300 + joint, 24000 - joint), 6) + ")");
            check (apart (di, 0, oldDi, 0, 119500) < 1e-6f && apart (di, 144500, oldDi, 144500, 47000) < 1e-6f && apart (guitar, 0, oldGuitar, 0, 119500) < 1e-6f && apart (guitar, 144500, oldGuitar, 144500, 47000) < 1e-6f
                   && apart (guitar, 121000, oldGuitar, 121000, 20000) > 0.05f, name + ": the rest is as it was, DI and guitar");
            check (before.existsAsFile() && host.diOf (0) == now.getSiblingFile ("DI.wav"), name + ": the files of the old take stay, and it can be re-amped");
            pump (60);
            check (click ("Undo punch-in") && pumpUntil ([&] { return p.player.take (0)->file == before; }, 10000) && ! host.canUndoPunch(), name + ": can be undone");
        }
        p.countInBars = 0;
        fed = 0;
        const auto folders = host.newTake().getParentDirectory().findChildFiles (juce::File::findDirectories, true).size();
        check (host.startRecording(), "Punch-in: once more");
        feed ([&] { return p.player.position() > 1.0 && p.player.isPlaying(); });
        host.stopRecording();
        check (pumpUntil ([&] { return ! host.isStopping(); }, 10000) && p.player.take (0)->file.getParentDirectory() == folder && host.newTake().getParentDirectory().findChildFiles (juce::File::findDirectories, true).size() == folders && ! host.messageIsError, "Punch-in: stopped before the part, the take is as it was: " + host.message);
        p.player.speed = 0.5f;
        check (p.player.isLoaded() ? host.punchProblem().isNotEmpty() : host.punchProblem().isEmpty(), "Punch-in: only at the speed of the take");
        p.player.speed = 1;
        e.deviceLatencySamples = wasLatency;
        pump (60);
        check (click ("Record the part only") && ! host.punching, "Punch-in: off again");
        p.player.clearLoop();
        if (was)
        {
            p.player.seek (was->start);
            block();
            host.openTake (was->file);
            pumpUntil ([&] { return p.player.take (0)->file == was->file; }, 10000);
        }
        p.player.seek (0);
        block();
    }
    host.armedGuitar = 1;
    check (click ("Start recording"), "Practice: a take for the second guitar");
    host.load ({ song }); // must wait for it
    block (100);
    check (p.player.laneBeingRecorded() == 1 && p.player.isPlaying() && click ("Stop and go to the start") && pumpUntil ([&] { return p.player.take (1).has_value(); }, 10000), "... with the time line running, ended by Stop");
    check (pumpUntil ([&] { host.poll(); return p.player.isLoaded(); }, 10000), "Practice: a song opened during a take comes after it");
    save (panel, "practice-en-lanes");
    panel.setSize (360, 640);
    save (panel, "practice-en-lanes-phone");
    panel.setSize (620, 700);
    check (click ("Mute Guitar 2") && p.player.guitars[1].muted && click ("Clear Guitar 2 (its files stay)") && ! p.player.take (1), "Practice: a lane mutes and clears");
    host.armedGuitar = 0;
    p.player.guitars[1].muted = false;
    p.player.unload();
    pumpUntil ([&] { return host.mixReady; }, 10000);
    pump (60);
    check (find (panel, juce::String (u8"Export all…")) == nullptr && find (panel, juce::String (u8"Menu ▾")) != nullptr, "Practice: exporting and the folder are in a menu at the top");
    const auto choose = [&] (const juce::String& name)
    {
        const auto menu = panel.menu(); // the iterator keeps a reference
        for (juce::PopupMenu::MenuItemIterator i (menu); i.next();)
            if (i.getItem().text == name && i.getItem().isEnabled && i.getItem().action != nullptr)
            {
                i.getItem().action();
                return true;
            }
        return false;
    };
    check (choose ("Open as backing track") && loaded() && p.player.files()[0] == host.lastTake.getChildFile ("Mix.wav"), "Practice: the last Mix.wav opens as the backing track");
    p.player.unload();
    save (panel, "practice-en-after-take");

    // The device changes its sample rate during a take: it ends, with the files kept and a message
    click ("Start recording");
    block (20);
    e.start ({ 44100, 64 });
    check (pumpUntil ([&] { return ! p.recorder.isRecording() && ! host.isStopping(); }, 10000) && host.messageIsError && host.message.isNotEmpty(), "Practice: a new sample rate ends the take, and says so: " + host.message);
    e.start ({ 48000, 64 });

    // In the main window, like the tuner
    on = &m;
    const auto inView = [&] { return m.practicePanel() != nullptr && m.practicePanel()->isVisible() && m.practicePanel()->getParentComponent() == &m; };
    for (auto [name, kind] : { std::pair { "Backing track", PracticePanel::backing }, { "Recording", PracticePanel::recording }, { "JamTrack", PracticePanel::jam }, { "Looper", PracticePanel::looper } })
    {
        check (click (name) && inView() && m.practicePanel()->kind == kind && find (m, name)->getToggleState(), juce::String ("Practice: a button of its own opens it in the main window: ") + name);
        save (m, "practice-main-" + juce::String ((int) kind));
    }
    check (! find (m, "Recording")->getToggleState() && ! find (m, "Backing track")->getToggleState(), "... one at a time");
    m.setTunerVisible (true);
    check (! inView(), "... the tuner covers it");
    m.setTunerVisible (false);
    check (inView() && m.practicePanel()->kind == PracticePanel::looper, "... and gives it back");
    m.setTunerVisible (true);
    check (click ("Looper") && inView() && ! e.tunerActive, "... or is turned off by the button");
    m.retranslate();
    check (inView() && m.practicePanel()->kind == PracticePanel::looper, "... and a new language keeps it open");

    // All on one screen: the small tuner, rhythm and song around the chain
    click ("Looper");
    check (m.practicePanel() == nullptr && find (m, "Start the rhythm") == nullptr, "Tools: not there until asked for");
    host.load ({ song });
    loaded();
    for (auto [lang, tag] : { std::pair { language::Choice::korean, "ko" }, { language::Choice::english, "en" } })
    {
        language::choose (lang);
        m.retranslate();
        m.setToolsVisible (true);
        for (auto [width, height] : { std::pair { 1320, 780 }, { 820, 560 } })
        {
            m.setSize (width, height);
            pump (80);
            save (m, "tools-" + juce::String (tag) + "-" + juce::String (width));
            juce::StringArray cut;
            for (auto* c : m.getChildren())
                if (dynamic_cast<SideTools*> (c) != nullptr || dynamic_cast<SongStrip*> (c) != nullptr)
                {
                    cut.addArray (PracticePanel::cutOff (*c));
                    for (auto* part : c->getChildren())
                        if (! c->getLocalBounds().contains (part->getBounds()) || part->getWidth() < 20 || part->getHeight() < 15)
                            cut.add ("part at " + part->getBounds().toString());
                }
            check (cut.isEmpty(), "Tools: everything fits at " + juce::String (width) + " in " + tag + " " + cut.joinIntoString (" | "));
        }
    }
    m.setSize (1320, 780);
    pump (60);
    check (click ("Start the rhythm") && p.rhythm.isRunning() && click ("Stop the rhythm") && ! p.rhythm.isRunning(), "Tools: the rhythm starts and stops beside the chain");
    check (click ("Play") && p.player.isPlaying() && click ("Pause") && ! p.player.isPlaying(), "Tools: the song plays and pauses under it");
    {
        std::vector<float> tone (48000);
        for (size_t i = 0; i < tone.size(); ++i)
            tone[i] = 0.2f * (float) std::sin (juce::MathConstants<double>::twoPi * 110 * (double) i / 48000);
        const auto out = run (e, tone, 64);
        pump (200);
        save (m, "tools-tuned");
        check (e.tunerListening && ! e.tunerActive && *std::max_element (out.begin() + 24000, out.end()) > 0.001f, "Tools: the small tuner listens and leaves the sound on");
    }
    check (click ("Large tuner (turns the output off)") && e.tunerActive && ! e.tunerListening && find (m, "Start the rhythm") == nullptr, "Tools: the large tuner takes the whole place");
    m.setTunerVisible (false);
    check (click ("Large backing track") && inView() && m.practicePanel()->kind == PracticePanel::backing, "Tools: the song opens large in the main window");
    save (m, "tools-large");
    click ("Backing track");
    p.player.play();
    check (click ("Home") && m.practicePanel() == nullptr && find (m, "Start the rhythm") != nullptr && p.player.isPlaying(), "Home: back from the large song to the chain, and it plays on");
    p.player.pause();
    m.setTunerVisible (true);
    check (click ("Home") && ! e.tunerActive, "Home: back from the large tuner, with the output on again");
    check (click ("Home") && m.practicePanel() == nullptr && ! e.tunerActive, "Home: pressed there, it stays");
    check (click ("Rhythm in a large window") && m.rhythmPanel() != nullptr, "Tools: the rhythm opens large in its window");
    delete m.rhythmPanel()->getTopLevelComponent();
    m.setToolsVisible (false);
    p.player.unload();
    click ("Recording");

    // The rhythm: a window of its own, which leaves the main one usable
    const auto modal = juce::Component::getNumCurrentlyModalComponents();
    check (click ("Rhythm") && m.rhythmPanel() != nullptr && m.rhythmPanel()->getTopLevelComponent() != m.getTopLevelComponent(), "Practice: the rhythm opens in a window of its own");
    check (juce::Component::getNumCurrentlyModalComponents() == modal, "... that isn't modal");
    const auto* first = m.rhythmPanel();
    check (click ("Rhythm") && m.rhythmPanel() == first, "... and only once");
    if (auto* w = dynamic_cast<juce::DocumentWindow*> (first->getTopLevelComponent()))
    {
        save (*w->getContentComponent(), "practice-rhythm-window");
        w->setTopLeftPosition (50, 60);
        const auto at = w->getBounds();
        w->closeButtonPressed();
        pump (60);
        check (m.rhythmPanel() == nullptr && click ("Rhythm") && m.rhythmPanel() != nullptr && m.rhythmPanel()->getTopLevelComponent()->getBounds() == at, "... and comes back where it was closed");
        delete m.rhythmPanel()->getTopLevelComponent();
    }
    check (m.rhythmPanel() == nullptr, "... and closes");
    m.setSize (820, 560); // the smallest window
    pump (60);
    save (m, "practice-main-small");
    m.setSize (360, 740);
    pump (60);
    if (snapshots != juce::File())
    {
        const auto f = snapshots.getChildFile ("practice-main-phone.png");
        f.deleteFile();
        juce::FileOutputStream stream (f);
        juce::PNGImageFormat().writeImageToStream (m.createComponentSnapshot (m.getLocalBounds()), stream);
    }
    for (auto* name : { "Backing track", "JamTrack", "Looper", "Recording", "Rhythm" })
        if (auto* b = find (m, name))
            check (m.getLocalBounds().contains (b->getBounds()) && b->getWidth() >= 34, "Practice: the button fits the phone's top bar");
    m.setSize (1240, 640);
    m.showPractice ({});
    pump (60);
    check (m.practicePanel() == nullptr && ! p.isActive(), "... and closes, leaving the sound as it was");
    language::choose (language::Choice::korean);
    m.retranslate();
}

static void testUpdateUi (Engine& e, MainComponent& m, const juce::File& folder, const juce::File& snapshots)
{
    std::function<juce::Button* (juce::Component&, const juce::String&)> find = [&] (juce::Component& c, const juce::String& name) -> juce::Button*
    {
        if (auto* b = dynamic_cast<juce::Button*> (&c); b != nullptr && b->getButtonText().startsWith (name))
            return b;
        for (auto* child : c.getChildren())
            if (child->isVisible())
                if (auto* b = find (*child, name))
                    return b;
        return nullptr;
    };
    const auto save = [&] (juce::Component& c, const juce::String& name)
    {
        if (snapshots == juce::File())
            return;
        const auto f = snapshots.getChildFile (name + ".png");
        f.deleteFile();
        juce::FileOutputStream stream (f);
        juce::PNGImageFormat().writeImageToStream (c.createComponentSnapshot (c.getLocalBounds()), stream);
    };
    const juce::String file ("an installer"), name ("Pedalo-9.8.7-Setup.exe");
    const auto json = "{\"tag_name\":\"v9.8.7\",\"assets\":[{\"name\":\"" + name + "\",\"size\":" + juce::String (file.length()) + ",\"digest\":\"sha256:" + juce::SHA256 (file.toUTF8()).toHexString()
                      + "\",\"browser_download_url\":\"https://github.com/blueriderx/Pedalo/releases/download/v9.8.7/" + name + "\"}]}";
    std::atomic<int> checks2 { 0 };
    int launches = 0, quits = 0;
    Updater u (folder.getChildFile ("Updates"), "0.3.2");
    u.open = [&] (const juce::String& url, int& status) -> std::unique_ptr<juce::InputStream>
    {
        status = 200;
        const auto isCheck = url == Updater::latestUrl;
        checks2 += isCheck ? 1 : 0;
        return std::make_unique<juce::MemoryInputStream> ((isCheck ? json : file).toRawUTF8(), (size_t) (isCheck ? json : file).length(), true);
    };
    u.launch = [&] (const juce::File&, const juce::String&) { ++launches; return true; };
    m.onUpdateStarted = [&] { ++quits; };
    language::choose (language::Choice::english);
    m.retranslate();
    m.setSize (820, 560);
    m.setUpdater (&u, false);
    pump (100);
    check (checks2 == 0 && ! m.checksForUpdates() && find (m, "Update to") == nullptr, "Update: with the check turned off, nothing goes out");
    {
        AboutPanel about;
        about.showUpdates (u, false, {}, {});
        find (about, "Check now")->onClick();
        check (pumpUntil ([&] { return find (about, "Update to 9.8.7") != nullptr; }, 3000) && checks2 == 1, "Update: the About window checks when asked");
        save (about, "update-about");
    }
    check (pumpUntil ([&] { return find (m, "Update to 9.8.7") != nullptr; }, 3000), "Update: a button in the bottom bar tells of it");
    auto* b = find (m, "Update to 9.8.7");
    for (auto lang : { language::Choice::korean, language::Choice::english })
    {
        language::choose (lang);
        m.retranslate();
        pump (80);
        save (m, lang == language::Choice::korean ? "update-ko" : "update-en");
        check (juce::GlyphArrangement::getStringWidth (style::font (15), b->getButtonText()) < (float) b->getWidth() && m.getLocalBounds().contains (b->getBounds()), "Update: the button fits " + b->getButtonText());
    }
    m.setSize (360, 740);
    pump (80);
    check (! b->isVisible(), "Update: no button on a narrow window, which has no room");
    m.setSize (820, 560);
    pump (80);

    m.askToUpdate();
    pump (80);
    auto* ask = juce::Component::getCurrentlyModalComponent();
    check (ask != nullptr && find (*ask, "What's new") != nullptr && launches == 0 && u.state() == Updater::State::idle, "Update: asks before anything is downloaded");
    if (ask == nullptr)
        return;
    save (*ask, "update-dialog");
    ask->exitModalState (0);
    pump (80);
    check (launches == 0 && u.state() == Updater::State::idle && b->isVisible(), "... and Later leaves the button there");

    m.practice().toggleRecording();
    m.askToUpdate();
    pump (80);
    juce::Component::getCurrentlyModalComponent()->exitModalState (1);
    pumpUntil ([&] { return u.state() == Updater::State::ready; }, 3000);
    pump (150);
    check (e.practice.recorder.isRecording() && u.state() == Updater::State::ready && launches == 0 && b->getButtonText() == "Waiting to install", "Update: waits for the take being recorded");
    save (m, "update-waiting");
    bool stopped = false;
    m.finishRecording ([&] { stopped = true; });
    pumpUntil ([&] { return stopped && quits > 0; }, 5000);
    pump (150);
    check (launches == 1 && quits == 1, "... then starts the installer once and closes the app");
    m.setUpdater (nullptr, true);
    m.onUpdateStarted = {};
}

//==============================================================================
/** Sound devices that only exist here: "Box A" (4 inputs, 6 outputs) and "Box B" (1 and 2), each for both directions. */
struct FakeDevice : juce::AudioIODevice
{
    explicit FakeDevice (const juce::String& n) : AudioIODevice (n, "Fake"), big (n == "Box A") {}
    static juce::StringArray numbered (const juce::String& word, int n)
    {
        juce::StringArray names;
        for (int i = 0; i < n; ++i)
            names.add (word + " " + juce::String (i + 1));
        return names;
    }
    juce::StringArray getOutputChannelNames() override { return numbered ("OUT", big ? 6 : 2); }
    juce::StringArray getInputChannelNames() override { return numbered ("IN", big ? 4 : 1); }
    juce::Array<double> getAvailableSampleRates() override { return { 44100.0, 48000.0, 96000.0 }; }
    juce::Array<int> getAvailableBufferSizes() override { return { 64, 128, 256 }; }
    int getDefaultBufferSize() override { return 128; }
    juce::String open (const juce::BigInteger& i, const juce::BigInteger& o, double r, int b) override
    {
        ins = i;
        outs = o;
        ins.setRange (getInputChannelNames().size(), 64, false);
        outs.setRange (getOutputChannelNames().size(), 64, false);
        rate = r;
        size = b;
        opened = true;
        return {};
    }
    void close() override { opened = playing = false; }
    bool isOpen() override { return opened; }
    void start (juce::AudioIODeviceCallback* c) override
    {
        callback = c;
        if (c != nullptr)
            c->audioDeviceAboutToStart (this);
        playing = true;
    }
    void stop() override
    {
        if (std::exchange (playing, false) && callback != nullptr)
            callback->audioDeviceStopped();
    }
    bool isPlaying() override { return playing; }
    juce::String getLastError() override { return {}; }
    int getCurrentBufferSizeSamples() override { return size; }
    double getCurrentSampleRate() override { return rate; }
    int getCurrentBitDepth() override { return 24; }
    juce::BigInteger getActiveOutputChannels() const override { return outs; }
    juce::BigInteger getActiveInputChannels() const override { return ins; }
    int getOutputLatencyInSamples() override { return 0; }
    int getInputLatencyInSamples() override { return 0; }
    bool hasControlPanel() const override { return big; }

    const bool big;
    bool opened = false, playing = false;
    juce::BigInteger ins, outs;
    double rate = 48000;
    int size = 128;
    juce::AudioIODeviceCallback* callback = nullptr;
};

struct FakeDevices : juce::AudioDeviceManager
{
    struct Type : juce::AudioIODeviceType
    {
        Type() : AudioIODeviceType ("Fake") {}
        void scanForDevices() override {}
        juce::StringArray getDeviceNames (bool) const override { return { "Box A", "Box B" }; }
        int getDefaultDeviceIndex (bool) const override { return 0; }
        int getIndexOfDevice (juce::AudioIODevice* d, bool) const override { return d != nullptr ? getDeviceNames (false).indexOf (d->getName()) : -1; }
        bool hasSeparateInputsAndOutputs() const override { return false; }
        juce::AudioIODevice* createDevice (const juce::String& o, const juce::String& i) override { return new FakeDevice (o.isNotEmpty() ? o : i); }
    };
    void createAudioDeviceTypes (juce::OwnedArray<juce::AudioIODeviceType>& types) override { types.add (new Type()); }
};

static void testAudioPanel (const std::function<void (juce::Component&, const juce::String&)>& save)
{
    Engine e;
    FakeDevices devices;
    {
        Session s (e);
        check (devices.initialise (2, 2, nullptr, true).isEmpty(), "The made-up sound device opens");
        devices.addAudioCallback (&e);
        AudioPanel panel (devices, s);
        const auto box = [&] (const juce::String& title) -> juce::ComboBox&
        {
            for (auto* c : panel.getChildren())
                if (auto* v = dynamic_cast<juce::Viewport*> (c))
                    for (auto* x : v->getViewedComponent()->getChildren())
                        if (auto* b = dynamic_cast<juce::ComboBox*> (x); b != nullptr && b->getTitle() == title)
                            return *b;
            std::abort();
        };
        const auto button = [&] (const juce::String& words) -> juce::TextButton&
        {
            for (auto* c : panel.getChildren())
                if (auto* v = dynamic_cast<juce::Viewport*> (c))
                    for (auto* x : v->getViewedComponent()->getChildren())
                        if (auto* b = dynamic_cast<juce::TextButton*> (x); b != nullptr && b->getButtonText() == words)
                            return *b;
            std::abort();
        };
        const auto pick = [&] (const juce::String& title, int id) { box (title).setSelectedId (id, juce::sendNotificationSync); };
        const auto device = [&] { return dynamic_cast<FakeDevice*> (devices.getCurrentAudioDevice()); };
        const juce::String input ("Input (guitar)"), output ("Output");

        check (box ("Device").getText() == "Box A" && box (input).getNumItems() == 4 && box (output).getNumItems() == 3, "Lists the device, each of its inputs, and its outputs in pairs");
        check (box (input).getText().contains ("IN 1") && box (output).getText().contains ("OUT 1 / OUT 2"), "... and shows those in use: " + box (output).getText());
        pick (input, 4);
        check (device()->ins[3] && e.inputChannel == 1 && box (input).getSelectedId() == 4, "Choosing input 4 opens it, and the engine listens to it");
        pick (input, 3);
        check (device()->ins[2] && e.inputChannel == 0 && box (input).getSelectedId() == 3, "... and input 3, which was open already");
        pick (output, 5);
        check (device()->outs[4] && device()->outs[5] && device()->outs.countNumberOfSetBits() == 2 && box (output).getSelectedId() == 5, "Outputs 5 and 6 play instead of 1 and 2");
        pick ("Sample rate", 96000);
        pick ("Buffer", 64);
        check (device()->rate == 96000 && device()->size == 64 && e.getSpec().sampleRate == 96000 && e.getSpec().maxBlock == 64, "Rate and buffer reach the engine");
        check (box ("Buffer").getText() == "64 samples (0.7 ms)", "The buffer is shown in milliseconds too: " + box ("Buffer").getText());
        check (device()->ins[2] && device()->outs[4], "... without losing the channels");

        for (int i = 0; i < 3; ++i)
            panel.showInput (0.1f);
        save (panel, "en-audio-device");
        button ("Audio engine ON").onClick();
        check (devices.getCurrentAudioDevice() == nullptr && ! e.isRunning() && ! box (input).isEnabled(), "The engine can be switched off");
        save (panel, "en-audio-off");
        button ("Audio engine OFF").onClick();
        check (device() != nullptr && e.isRunning() && device()->ins[2] && device()->outs[4] && device()->rate == 96000 && e.inputChannel == 0, "... and on again, as it was");
        button ("Reset device").onClick();
        check (device() != nullptr && device()->outs[4] && device()->size == 64, "Resetting the device keeps its settings");

        button ("NAM A2 LIGHT").onClick();
        check (s.isNamLight() && button ("NAM A2 LIGHT").getToggleState() && ! button ("NAM A2 FULL").getToggleState(), "NAM LIGHT can be chosen");
        button ("NAM A2 FULL").onClick();
        check (! s.isNamLight(), "... and FULL again");

        pick ("Device", 2);
        check (device()->getName() == "Box B" && box (input).getNumItems() == 1 && box (output).getText().contains ("OUT 1"), "Another device starts with its own channels");

        // Everything inside, nothing on top of anything else; also on a phone
        for (auto width : { 680, 360 })
        {
            panel.setSize (width, 620);
            juce::StringArray bad;
            for (auto* c : panel.getChildren())
                if (auto* v = dynamic_cast<juce::Viewport*> (c))
                {
                    const auto& all = v->getViewedComponent()->getChildren();
                    for (auto* a : all)
                        for (auto* b : all)
                            if (a->isVisible() && b->isVisible() && (! v->getViewedComponent()->getLocalBounds().contains (a->getBounds()) || (a != b && a->getBounds().intersects (b->getBounds()))))
                                bad.addIfNotAlreadyThere (a->getBounds().toString());
                }
            check (bad.isEmpty(), "Audio settings fit " + juce::String (width) + " px: " + bad.joinIntoString (" | "));
            save (panel, "en-audio-" + juce::String (width));
        }
        const auto was = language::choice();
        language::choose (language::Choice::korean);
        pick ("Device", 1);
        {
            AudioPanel korean (devices, s);
            korean.showInput (0.05f);
            save (korean, "ko-audio");
        }
        language::choose (was);
    }
    devices.removeAudioCallback (&e);
    devices.closeAudioDevice();
}

static void testUi (const juce::File& snapshots)
{
    TempFolder t;
    language::choose (language::Choice::korean);
    style::LookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel (&look);
    {
        Engine e;
        e.start ({ 48000, 64 });
        juce::AudioDeviceManager devices;
        juce::KnownPluginList list;
        PluginScanner scanner (list, {});
        Session s (e);
        loadFileChain (s);
        MidiController midi (s);
        MainComponent m (s, devices, list, scanner, midi, AppFolders { t.folder });
        const auto snap = [&] (const juce::String& name)
        {
            if (snapshots == juce::File())
                return;
            const auto image = m.createComponentSnapshot (m.getLocalBounds(), true, 1.0f);
            const auto f = snapshots.getChildFile (name + ".png");
            f.deleteFile();
            juce::FileOutputStream stream (f);
            juce::PNGImageFormat().writeImageToStream (image, stream);
        };
        pump (100);
        snap ("empty");

        juce::AudioBuffer<float> cab (1, 4800);
        cab.clear();
        cab.setSample (0, 0, 1.0f);
        dsputil::Biquad hp, lp, pk;
        hp.highPass (48000, 95, 1.2);
        lp.lowPass (48000, 4800, 0.9);
        pk.peak (48000, 2700, 1.4, 7);
        for (auto* q : { &hp, &lp, &pk })
            q->process (cab.getWritePointer (0), 4800, 0);
        writeWav (t.folder.getChildFile ("V30 SM57 center.wav"), cab, 48000);
        models.getChildFile ("wavenet.nam").copyFileTo (t.folder.getChildFile (juce::String (u8"브리티시 크런치.nam")));
        s.loadFile (s.blocks()[1]->uid, t.folder.getChildFile (juce::String (u8"브리티시 크런치.nam")));
        s.loadFile (s.blocks()[3]->uid, t.folder.getChildFile ("V30 SM57 center.wav"));
        s.blocks()[2]->param ("bass")->set (4);
        s.blocks()[2]->param ("mid")->set (-5);
        s.blocks()[2]->param ("presence")->set (3);
        check (pumpUntil ([&] { return ! s.isLoading(); }, 10000), "Loads models with the UI attached");
        run (e, sine (110, 48000, 4800, 0.2f), 64);
        pump (100);
        snap ("loaded");
        {
            // The gate's Auto button
            const auto gate = std::dynamic_pointer_cast<GateBlock> (s.blocks()[0]);
            const auto card = [&]
            {
                BlockCard* found = nullptr;
                std::function<void (juce::Component&)> look = [&] (juce::Component& c) { if (auto* b = dynamic_cast<BlockCard*> (&c); b != nullptr && b->block == gate) found = b; for (auto* child : c.getChildren()) look (*child); };
                look (m);
                return found;
            };
            juce::Button* automatic = nullptr;
            style::Knob* knob = nullptr;
            for (auto* c : card()->getChildren())
            {
                if (auto* b = dynamic_cast<juce::Button*> (c); b != nullptr && b->getButtonText() == tr (u8"자동", u8"Auto"))
                    automatic = b;
                if (auto* k = dynamic_cast<style::Knob*> (c); k != nullptr && k->getComponentID() == "threshold")
                    knob = k;
            }
            const auto old = gate->param ("threshold")->get();
            check (automatic != nullptr && knob != nullptr && ! automatic->getToggleState() && knob->isEnabled(), "The gate has an Auto button, off at first");
            automatic->onClick();
            run (e, noise (48000 * 3, 0.003f), 64); // -50 dBFS
            pump (300);
            check (automatic->getToggleState() && ! knob->isEnabled() && gate->param ("threshold")->get() > old && std::abs (knob->slider.getValue() - gate->param ("threshold")->get()) < 0.06,
                   "On, it has moved the knob to the noise: " + card()->details());
            snap ("gate-auto");
            automatic->onClick();
            pump (60);
            check (! automatic->getToggleState() && knob->isEnabled(), "Off, the knob is the player's again");
            const auto inside = [&] { bool fits = true; for (auto* c : card()->getChildren()) fits = fits && card()->getLocalBounds().contains (c->getBounds()) && ! c->getBounds().isEmpty(); return fits; };
            const auto usual = inside();
            m.setSize (820, 560);
            pump (30);
            check (usual && inside(), "The gate's card has room for it, in a small window too");
            snap ("gate-small");
            m.setSize (1240, 640);
            gate->param ("threshold")->set (old);
            pump (30);
        }

        m.filesDropped ({ t.folder.getChildFile ("V30 SM57 center.wav").getFullPathName() }, 2000, 300);
        check (s.blocks().size() == 5, "Dropping an IR on empty space adds a block");
        for (int k = 0; k < 40; ++k) // hammer rebuilds
        {
            const auto uid = s.add (BlockType::eq, k % 3);
            pump (2);
            s.move (uid, 4);
            s.remove (uid);
        }
        pumpUntil ([&] { return ! s.isLoading(); }, 10000);
        pump (60);
        m.setSize (820, 560);
        snap ("small");
        m.setSize (1240, 640);
        m.setTunerVisible (true);
        for (int k = 0; k < 12; ++k)
        {
            run (e, sine (110.3, 48000, 4800, 0.2f), 64);
            pump (40);
        }
        snap ("tuner");
        m.setTunerVisible (false);
        {
            const auto before = s.toTree();
            const auto wav = t.folder.getChildFile ("V30 SM57 center.wav").getFullPathName(), amp = t.folder.getChildFile (juce::String (u8"브리티시 크런치.nam")).getFullPathName();
            s.remove (s.blocks()[4]->uid);
            s.remove (s.blocks()[2]->uid);
            s.split();
            pump (60);
            snap ("lanes-empty");
            m.filesDropped ({ amp }, 420, 480);
            pump (60);
            m.filesDropped ({ wav }, 760, 480);
            check (pumpUntil ([&] { return ! s.isLoading(); }, 10000) && s.blocks().size() == 6 && s.blocks()[3]->lane == Lane::b && s.blocks()[3]->type == BlockType::nam
                       && s.blocks()[4]->lane == Lane::b && s.blocks()[4]->type == BlockType::ir, "Files dropped on the lower row land in lane B, in order");
            s.mixer()->param ("panA")->set (-60);
            s.mixer()->param ("panB")->set (60);
            pump (60);
            snap ("lanes");
            {
                // Drag the lower amp behind the mix, and from there to the start of the upper row
                const auto uid = s.blocks()[3]->uid;
                const auto drag = [&] (juce::Point<int> to) // in the window
                {
                    BlockCard* card = nullptr;
                    std::function<void (juce::Component&)> look = [&] (juce::Component& c) { if (auto* b = dynamic_cast<BlockCard*> (&c); b != nullptr && b->block->uid == uid) card = b; for (auto* child : c.getChildren()) look (*child); };
                    look (m);
                    const auto now = juce::Time::getCurrentTime();
                    const auto at = card->getLocalPoint (&m, to).toFloat();
                    const juce::MouseEvent event (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier, 1.0f, 0, 0, 0, 0, card, card, now, { 5, 5 }, now, 1, true);
                    card->mouseDrag (event);
                    snap ("lanes-drag");
                    card->mouseUp (event);
                    pump (60);
                };
                drag ({ 1115, 300 });
                check (s.blocks().back()->uid == uid && s.blocks().back()->lane == Lane::main, "Dragging a card behind the mix takes it out of its lane");
                drag ({ 330, 150 });
                check (s.indexOf (uid) == 1 && s.find (uid)->lane == Lane::a, "Dragging it to the upper row puts it first in lane A");
                s.move (uid, 0, Lane::b);
                pump (60);
            }
            m.setSize (820, 560);
            snap ("lanes-small");
            m.setSize (1240, 640);
            s.add (BlockType::eq, -1, Lane::b);
            s.add (BlockType::gate, 0, Lane::a);
            pump (60);
            m.setSize (1700, 640);
            language::choose (language::Choice::english);
            m.retranslate();
            pump (60);
            snap ("en-lanes-wide");
            language::choose (language::Choice::korean);
            m.retranslate();
            m.setSize (1240, 640);
            s.fromTree (before);
            pumpUntil ([&] { return ! s.isLoading(); }, 10000);
            pump (60);
        }
        {
            // Every built-in pedal, on the shared path and in a lane: no card taller than its contents, no control outside its card
            const auto before = s.toTree();
            const std::vector<BlockType> pedals { BlockType::compressor, BlockType::wah, BlockType::fuzz, BlockType::overdrive, BlockType::distortion, BlockType::sustainer,
                                                  BlockType::phaser, BlockType::chorus, BlockType::tremolo, BlockType::delay, BlockType::reverb,
                                                  BlockType::studioCompressor, BlockType::highGain, BlockType::flanger, BlockType::digitalDelay, BlockType::amp, BlockType::cabinet,
                                                  BlockType::trebleBoost, BlockType::transparentDrive, BlockType::goldDrive, BlockType::bluesDrive, BlockType::orangeDistortion, BlockType::opAmpFuzz,
                                                  BlockType::cleanBoost, BlockType::graphicEq, BlockType::acoustic, BlockType::vibrato, BlockType::octaver, BlockType::pitch, BlockType::volume, BlockType::noiseReducer };
            const auto cardsFit = [&]
            {
                bool fits = true;
                std::function<void (juce::Component&)> visit = [&] (juce::Component& c)
                {
                    if (auto* card = dynamic_cast<BlockCard*> (&c))
                    {
                        if (card->block->type != BlockType::mix)
                            fits = fits && card->getHeight() <= BlockCard::heightFor (*card->block);
                        for (auto* child : card->getChildren())
                            fits = fits && (! child->isVisible() || (card->getLocalBounds().contains (child->getBounds()) && ! child->getBounds().isEmpty()));
                    }
                    for (auto* child : c.getChildren())
                        visit (*child);
                };
                visit (m);
                return fits;
            };
            while (! s.blocks().empty())
                s.remove (s.blocks()[0]->uid);
            for (auto type : pedals)
                s.add (type, -1, Lane::main);
            m.setSize (2800, 640);
            pump (60);
            check (s.blocks().size() == pedals.size() && cardsFit(), "Pedal cards are as high as their contents, not as the window");
            snap ("pedals");
            {
                // What is written on the cases can be read (WCAG: 4.5), measured on the painted picture; and painting is quick
                struct Host : BlockCard::Listener { void cardDragged (BlockCard&, const juce::MouseEvent&, bool) override {} void openEditor (int) override {} } host;
                const auto luminance = [] (juce::Colour c)
                {
                    const auto part = [] (float v) { return v <= 0.04045f ? v / 12.92f : std::pow ((v + 0.055f) / 1.055f, 2.4f); };
                    return 0.2126f * part (c.getFloatRed()) + 0.7152f * part (c.getFloatGreen()) + 0.0722f * part (c.getFloatBlue());
                };
                float worst = 100;
                juce::String where;
                double slowest = 0;
                juce::String slowestCase;
                int pictured = 0;
                juce::String wrong;
                juce::Image sheet (juce::Image::ARGB, 1960, 3650, true, juce::SoftwareImageType());
                juce::Graphics sheetGraphics (sheet);
                sheetGraphics.fillAll (style::background);
                int x = 10, y = 10;
                auto types = pedals;
                types.push_back (BlockType::gate);
                types.push_back (BlockType::eq);
                types.push_back (BlockType::nam);
                types.push_back (BlockType::ir);
                const auto inspect = [&] (const BlockPtr& block, int m2)
                {
                    BlockCard card (s, block, host);
                    card.setSize (BlockCard::widthFor (*block), BlockCard::heightFor (*block));
                    const auto start = juce::Time::getMillisecondCounterHiRes();
                    const auto face = card.face (1);
                    if (const auto took = juce::Time::getMillisecondCounterHiRes() - start; took > slowest)
                    {
                        slowest = took;
                        slowestCase = block->displayName();
                    }
                    const auto measure = [&] (juce::Rectangle<int> area, juce::Colour ink, const char* part)
                    {
                        std::vector<float> ratios;
                        area = area.getIntersection (face.getBounds());
                        for (int py = area.getY(); py < area.getBottom(); ++py)
                            for (int px = area.getX(); px < area.getRight(); ++px)
                            {
                                const auto under = luminance (face.getPixelAt (px, py)), over = luminance (ink);
                                ratios.push_back ((juce::jmax (under, over) + 0.05f) / (juce::jmin (under, over) + 0.05f));
                            }
                        if (ratios.empty())
                            return;
                        std::sort (ratios.begin(), ratios.end());
                        if (const auto low = ratios[ratios.size() / 20]; low < worst)
                        {
                            worst = low;
                            where = block->displayName() + " " + juce::String (m2) + " " + part;
                        }
                    };
                    const auto& skin = card.skin();
                    if (const auto* gear = card.picture())
                    {
                        // Every control has its place on the picture, and every place its control
                        std::set<juce::String> ids, places;
                        for (auto& p : block->params)
                            if (p->id != "model" && ! (block->type == BlockType::gate && p->id == "auto")) // buttons of the card
                                ids.insert (p->id);
                        for (auto& [id, place] : gear->controls)
                            places.insert (id);
                        pictured += 1;
                        const auto filled = std::count_if (gear->controls.begin(), gear->controls.end(), [&] (auto& c) { return face.getPixelAt ((int) c.second.x, (int) c.second.y).getAlpha() == 255; });
                        if (ids != places || filled != (int) places.size() || face.getWidth() != gear->width || face.getHeight() != gear->height)
                            wrong << gear->name << " ";
                        for (auto* child : card.getChildren())
                            if (auto* knob = dynamic_cast<style::Knob*> (child))
                                measure (knob->getBounds().removeFromBottom (18).withSizeKeepingCentre (40, 14), gear->ink, "value");
                        if (! gear->label.isTransparent())
                            measure (gear->badge.toNearestInt().reduced (4), gear->label, "label");
                        if (! gear->screen.isEmpty())
                            measure (gear->screen.toNearestInt().reduced (4), style::dim, "screen");
                    }
                    else
                    {
                    measure ({ 42, 10, card.getWidth() - 76, 28 }, skin.ink, "title");
                    measure (card.textArea(), skin.hasScreen() ? skin.screen : skin.faint(), "text");
                    measure (card.panelArea().reduced (4), skin.panelInk, "knobs");
                    }
                    if (x + card.getWidth() > sheet.getWidth())
                    {
                        x = 10;
                        y += 400;
                    }
                    juce::Graphics::ScopedSaveState state (sheetGraphics);
                    sheetGraphics.setOrigin (x, y);
                    card.paintEntireComponent (sheetGraphics, true);
                    x += card.getWidth() + 10;
                };
                for (auto type : types)
                {
                    const auto block = s.find (s.add (type, -1, Lane::main));
                    const auto shared = std::find_if (s.blocks().begin(), s.blocks().end(), [&] (auto& b) { return b.get() == block.get(); });
                    auto* model = block->param ("model");
                    for (int m2 = 0; m2 < (model != nullptr ? model->choices.size() : 1); ++m2)
                    {
                        if (model != nullptr)
                            model->set ((float) m2);
                        inspect (*shared, m2);
                    }
                    s.remove (block->uid);
                }
                check (worst >= 4.5f, "Everything written on the built-in blocks has a contrast of at least " + juce::String (worst, 1) + " (" + where + ")");
                check (pictured == 49 && wrong.isEmpty(), "Every built-in block has a picture that fits its controls " + wrong);
                {
                    // A knob on a picture points where its value is, and the dial of it is really drawn
                    const auto drawn = [] (float angle)
                    {
                        juce::Image image (juce::Image::ARGB, 80, 80, true, juce::SoftwareImageType());
                        juce::Graphics g2 (image);
                        style::paintGearKnob (g2, "pointer-black", { 40, 40 }, 25, angle, false);
                        return image;
                    };
                    const auto pi = juce::MathConstants<float>::pi;
                    const auto brightestAngle = [&] (float angle)
                    {
                        const auto image = drawn (angle);
                        float best = -1, at = 0;
                        for (float a = -pi; a < pi; a += 0.05f)
                        {
                            float sum = 0;
                            for (float r2 = 10; r2 < 20; ++r2)
                                sum += image.getPixelAt (juce::roundToInt (40 + r2 * std::sin (a)), juce::roundToInt (40 - r2 * std::cos (a))).getBrightness();
                            if (sum > best)
                            {
                                best = sum;
                                at = a;
                            }
                        }
                        return at;
                    };
                    bool points = true;
                    for (float a : { -2.4f, -1.2f, 0.0f, 0.9f, 2.4f })
                        points = points && std::abs (brightestAngle (a + 2 * pi) - a) < 0.2f;
                    check (points, "The mark of a pictured knob points at its value");
                }
                check (slowest < 60, "Painting a case takes at most " + juce::String (slowest, 1) + " ms (" + slowestCase + "), and is done once");
                {
                    juce::PluginDescription description;
                    description.name = "Some Plug-in";
                    description.manufacturerName = "Its maker";
                    description.pluginFormatName = "VST3";
                    description.version = "1.0";
                    inspect (std::make_shared<PluginBlock> (description, juce::MemoryBlock()), 0);
                    inspect (std::make_shared<MixBlock>(), 0);
                }
                x = 10;
                y = 3240;
                for (auto type : { BlockType::overdrive, BlockType::gate, BlockType::eq, BlockType::nam, BlockType::ir, BlockType::amp }) // switched off
                {
                    const auto uid = s.add (type, -1, Lane::main);
                    s.setBypassed (uid, true);
                    const auto shared = std::find_if (s.blocks().begin(), s.blocks().end(), [&] (auto& b) { return b->uid == uid; });
                    BlockCard card (s, *shared, host);
                    card.setSize (BlockCard::widthFor (**shared), BlockCard::heightFor (**shared));
                    juce::Graphics::ScopedSaveState state (sheetGraphics);
                    sheetGraphics.setOrigin (x, y);
                    card.paintEntireComponent (sheetGraphics, true);
                    x += card.getWidth() + 10;
                    s.remove (uid);
                }
                if (snapshots != juce::File())
                {
                    const auto f = snapshots.getChildFile ("skins.png");
                    f.deleteFile();
                    juce::FileOutputStream stream (f);
                    juce::PNGImageFormat().writeImageToStream (sheet, stream);
                }
                pump (60);
            }
            {
                // Pressing the switch on every picture turns its block off and on again
                bool works = true;
                std::function<void (juce::Component&)> visit = [&] (juce::Component& c)
                {
                    if (auto* card = dynamic_cast<BlockCard*> (&c); card != nullptr && card->picture() != nullptr)
                        for (auto* child : card->getChildren())
                            if (auto* button = dynamic_cast<style::PowerButton*> (child))
                                for (auto expected : { true, false })
                                {
                                    button->triggerClick();
                                    pump (40);
                                    works = works && card->block->bypassed == expected;
                                }
                    for (int i = 0; i < c.getNumChildComponents(); ++i)
                        visit (*c.getChildComponent (i));
                };
                visit (m);
                check (works, "The footswitch on a picture switches its block");
            }
            m.setSize (820, 560);
            pump (60);
            check (cardsFit(), "Pedal cards fit a small window");
            snap ("pedals-small");
            {
                // Zoom: by wheel, keys and menu; what is under the pointer stays there, everything stays reachable
                juce::Viewport* view = nullptr;
                std::function<void (juce::Component&)> look = [&] (juce::Component& c) { if (auto* v = dynamic_cast<juce::Viewport*> (&c); v != nullptr && view == nullptr) view = v; for (auto* child : c.getChildren()) look (*child); };
                look (m);
                const auto cardOf = [&] (size_t index)
                {
                    BlockCard* found = nullptr;
                    std::function<void (juce::Component&)> visit = [&] (juce::Component& c) { if (auto* b = dynamic_cast<BlockCard*> (&c); b != nullptr && b->block == s.blocks()[index]) found = b; for (auto* child : c.getChildren()) visit (*child); };
                    visit (m);
                    return found;
                };
                const auto shown = [&] (size_t index) { auto* c = cardOf (index); return m.getLocalArea (c, c->getLocalBounds()); };
                const auto wheel = [&] (juce::Component& over, float delta, juce::ModifierKeys mods, bool reversed = false)
                {
                    const auto now = juce::Time::getCurrentTime() + juce::RelativeTime::milliseconds (juce::Random::getSystemRandom().nextInt (100000));
                    const juce::Point<float> at (20, 40);
                    const juce::MouseEvent e2 (juce::Desktop::getInstance().getMainMouseSource(), at, mods, 0, 0, 0, 0, 0, &over, &over, now, at, now, 0, false);
                    over.mouseWheelMove (e2, { 0, delta, reversed, false, false });
                };
                const auto height = shown (0).getHeight();
                auto* second = cardOf (1);
                const auto before2 = m.getLocalPoint (second, juce::Point<float> (20, 40));
                wheel (*second, 0.47f, juce::ModifierKeys::ctrlModifier);
                wheel (*second, 0.47f, juce::ModifierKeys::ctrlModifier);
                // The second event is at the same place in the card, which has moved by a pixel at most
                const auto after = m.getLocalPoint (second, juce::Point<float> (20, 40));
                check (std::abs (m.getZoom() - 1.2f) < 0.001f && std::abs (shown (0).getHeight() - 1.2 * height) < 3 && std::abs (before2.x - after.x) < 3, // upwards there is nothing to scroll
                       "Ctrl and the wheel enlarge the cards around the pointer (" + juce::String (m.getZoom(), 2) + ", moved " + juce::String (std::abs (before2.x - after.x), 1) + " px sideways)");
                {
                    juce::Slider* slider = nullptr;
                    std::function<void (juce::Component&)> visit = [&] (juce::Component& c) { if (auto* x = dynamic_cast<juce::Slider*> (&c); x != nullptr && slider == nullptr) slider = x; for (auto* child : c.getChildren()) visit (*child); };
                    visit (*second);
                    const auto value = slider->getValue();
                    wheel (*slider, -0.47f, juce::ModifierKeys::ctrlModifier);
                    const auto kept = juce::exactlyEqual (slider->getValue(), value) && std::abs (m.getZoom() - 1.1f) < 0.001f;
                    wheel (*slider, 0.47f, {});
                    check (kept && slider->getValue() > value && std::abs (m.getZoom() - 1.1f) < 0.001f, "... also over a knob, which turns only without Ctrl");
                }
                m.keyPressed (juce::KeyPress ('0', juce::ModifierKeys::commandModifier, 0));
                const auto usual = juce::exactlyEqual (m.getZoom(), 1.0f) && shown (0).getHeight() == height;
                m.keyPressed (juce::KeyPress ('=', juce::ModifierKeys::commandModifier, 0));
                m.keyPressed (juce::KeyPress ('+', juce::ModifierKeys::commandModifier, 0));
                m.keyPressed (juce::KeyPress ('-', juce::ModifierKeys::commandModifier, 0));
                check (usual && std::abs (m.getZoom() - 1.1f) < 0.001f, "Ctrl with +, - and 0 zoom as well");

                m.setZoom (9);
                view->setViewPosition (100000, 100000);
                const auto last = shown (s.blocks().size() - 1), room = m.getLocalArea (view, view->getLocalBounds());
                check (juce::exactlyEqual (m.getZoom(), 2.0f) && cardsFit() && room.expanded (1).contains (last.getBottomRight()), "At 200 % the end of the last card can be reached by scrolling");
                snap ("zoom-200");
                m.setZoom (0);
                check (juce::exactlyEqual (m.getZoom(), 0.5f) && cardsFit(), "The smallest size is 50 %");
                snap ("zoom-50");

                while (! s.blocks().empty())
                    s.remove (s.blocks()[0]->uid);
                loadFileChain (s);
                s.split();
                pump (60);
                for (auto type : { BlockType::fuzz, BlockType::cabinet })
                    s.add (type, -1, Lane::b);
                m.setSize (1240, 640);
                pump (60);
                m.zoomToFit();
                auto inView = true, whole = true;
                for (size_t i = 0; i < s.blocks().size(); ++i)
                {
                    inView = inView && m.getLocalArea (view, view->getLocalBounds()).expanded (1).contains (shown (i));
                    whole = whole && (s.blocks()[i]->type == BlockType::mix || cardOf (i)->getHeight() == BlockCard::heightFor (*s.blocks()[i]));
                }
                check (inView && whole, "Fitting shows the whole chain, with cards of their full height, at " + juce::String (juce::roundToInt (m.getZoom() * 100)) + " %");
                snap ("zoom-fit");
                m.setSize (375, 740);
                snap ("zoom-phone");
                m.setZoom (1);
                while (! s.blocks().empty())
                    s.remove (s.blocks()[0]->uid);
                s.unsplit (Lane::main);
                while (! s.blocks().empty())
                    s.remove (s.blocks()[0]->uid);
                for (auto type : pedals)
                    s.add (type, -1, Lane::main);
                m.setSize (820, 560);
                pump (60);
            }
            {
                // The chain as a diagram
                {
                    while (! s.blocks().empty())
                        s.remove (s.blocks()[0]->uid);
                    loadFileChain (s);
                    s.split();
                    const auto fuzz = s.add (BlockType::fuzz, -1, Lane::b);
                    pump (60);
                    m.setFlowVisible (true);
                    auto& flow = *m.flowView();
                    const auto under = [&] (const std::function<bool (juce::Component&)>& wanted)
                    {
                        std::vector<juce::Component*> all;
                        std::function<void (juce::Component&)> visit = [&] (juce::Component& c)
                        {
                            if (c.isVisible() && wanted (c))
                                all.push_back (&c);
                            for (auto* child : c.getChildren())
                                visit (*child);
                        };
                        visit (flow);
                        return all;
                    };
                    const auto buttonsNamed = [&] (const juce::String& name) { return under ([&] (auto& c) { auto* b = dynamic_cast<juce::Button*> (&c); return b != nullptr && b->getName() == name; }); };
                    const auto boxes = buttonsNamed ("Block"), lamps = buttonsNamed ("Lamp"), pluses = buttonsNamed ("+");
                    check (flow.isVisible() && boxes.size() == s.blocks().size() && lamps.size() == boxes.size(), "Flow: a box for each of " + juce::String (s.blocks().size()) + " blocks");
                    check (pluses.size() == boxes.size() + 3, "Flow: a + at every place: " + juce::String (pluses.size())); // one after each, one in front of each lane and of all
                    auto apart = true;
                    for (auto* a : boxes)
                        for (auto* b : boxes)
                            apart = apart && (a == b || ! a->getBounds().intersects (b->getBounds()));
                    check (apart, "Flow: no box covers another");
                    // Every kind of block has all of its knobs on the plate, large enough, in every window
                    for (auto [width, height] : { std::pair { 1240, 640 }, { 820, 560 }, { 375, 740 } })
                    {
                        m.setSize (width, height);
                        pump (40);
                        snap ("flow-" + juce::String (width));
                        juce::String bad;
                        for (auto& b : std::vector<BlockPtr> (s.blocks()))
                        {
                            flow.select (b->uid);
                            for (auto* c : flow.panel()->getChildren())
                                if (c->isVisible() && (! flow.panel()->getLocalBounds().contains (c->getBounds()) || (dynamic_cast<style::Knob*> (c) != nullptr && (c->getHeight() < 56 || c->getWidth() < 44))))
                                    bad << b->displayName() << " " << c->getBounds().toString() << "; ";
                        }
                        for (int type = 0; type <= (int) BlockType::volume; ++type)
                            if ((BlockType) type != BlockType::plugin && (BlockType) type != BlockType::mix)
                            {
                                BlockCard plate (s, s.makeBlock ((BlockType) type), m.cardListener(), true);
                                plate.setSize (flow.panel()->getWidth(), flow.panel()->getHeight());
                                int count = 0;
                                for (auto* c : plate.getChildren())
                                {
                                    for (auto* other : plate.getChildren())
                                        if (c < other && dynamic_cast<style::Knob*> (c) != nullptr && dynamic_cast<style::Knob*> (other) != nullptr && c->getBounds().intersects (other->getBounds()))
                                            bad << plate.block->displayName() << " overlaps; ";
                                    if (auto* k = dynamic_cast<style::Knob*> (c))
                                    {
                                        ++count;
                                        if (! plate.getLocalBounds().contains (k->getBounds()) || k->getHeight() < 56 || k->getWidth() < 44)
                                            bad << plate.block->displayName() << " " << k->getBounds().toString() << "; ";
                                    }
                                }
                                if (count == 0)
                                    bad << plate.block->displayName() << " has none; ";
                            }
                        check (bad.isEmpty(), "Flow: knobs fit at " + juce::String (width) + " " + bad);
                    }
                    m.setSize (1240, 640);
                    flow.select (fuzz);
                    s.setBypassed (fuzz, true);
                    pump (60);
                    check (flow.panel()->block->uid == fuzz && flow.panel()->block->bypassed, "Flow: a block that is switched off stays chosen");
                    snap ("flow-off");
                    const auto added = s.add (BlockType::overdrive, 0, Lane::a);
                    pump (60);
                    check (flow.selected() == added && flow.panel()->block->type == BlockType::overdrive, "Flow: a new block is the one to turn the knobs of");
                    s.remove (added);
                    pump (60);
                    check (flow.panel() != nullptr && s.find (flow.selected()) != nullptr, "Flow: after it is gone, another one is");
                    // A place on the line is the place in the chain
                    m.blockGroups (Lane::b, s.indexOf (fuzz) + 1)[2].entries[0].add();
                    pump (60);
                    check (s.blocks()[(size_t) s.indexOf (fuzz) + 1]->lane == Lane::b && s.blocks()[(size_t) s.indexOf (fuzz) + 1]->type == BlockType::overdrive, "Flow: a + adds where it is");
                    while (! s.blocks().empty())
                        s.remove (s.blocks()[0]->uid);
                    pump (60);
                    check (flow.panel() == nullptr, "Flow: an empty chain");
                    snap ("flow-empty");
                    m.setFlowVisible (false);
                    check (m.flowView() == nullptr, "Flow: back to the pictures");
                    m.setSize (820, 560);
                }
                // The pictures behind the buttons above the chain
                const auto pick = [&] (const juce::String& kind, int which, const juce::String& picture)
                {
                    auto groups = m.blockGroups (Lane::main);
                    const auto group = std::find_if (groups.begin(), groups.end(), [&] (auto& g) { return g.name == kind; });
                    if (group == groups.end())
                        return false;
                    struct : BlockCard::Listener
                    {
                        void cardDragged (BlockCard&, const juce::MouseEvent&, bool) override {}
                        void openEditor (int) override {}
                    } nobody;
                    BlockPicker picker (s, nobody, { *group });
                    const auto size = picker.sizeFor (m.getLocalBounds());
                    picker.setSize (size.x, size.y);
                    pump (1200); // one after the other
                    if (snapshots != juce::File())
                    {
                        const auto f = snapshots.getChildFile (picture + ".png");
                        f.deleteFile();
                        juce::FileOutputStream stream (f);
                        juce::PNGImageFormat().writeImageToStream (picker.createComponentSnapshot (picker.getLocalBounds()), stream);
                    }
                    auto done = false;
                    picker.onDone = [&] { done = true; };
                    const auto name = group->entries[(size_t) which].name;
                    std::function<juce::Button* (juce::Component&)> look = [&] (juce::Component& c) -> juce::Button*
                    {
                        if (auto* b = dynamic_cast<juce::Button*> (&c); b != nullptr && b->getTitle() == name)
                            return b;
                        for (auto* child : c.getChildren())
                            if (auto* b = look (*child))
                                return b;
                        return nullptr;
                    };
                    auto* tile = look (picker);
                    if (tile == nullptr)
                        return false;
                    tile->onClick();
                    pump (100);
                    return done;
                };
                {
                    juce::StringArray kinds;
                    for (auto& g : m.blockGroups (Lane::main))
                        kinds.add (g.name);
                    juce::StringArray there;
                    for (auto* c : m.getChildren())
                        if (auto* shelf = dynamic_cast<BlockShelf*> (c); shelf != nullptr && shelf->isVisible())
                            there = PracticePanel::cutOff (*shelf), there.insert (0, "shelf");
                    const auto inBoard = [&]
                    {
                        juce::StringArray wrong;
                        for (auto flowing : { false, true })
                            for (auto tools : { false, true })
                                for (auto [w, h] : { std::pair { 820, 560 }, { 1000, 640 }, { 1320, 800 } })
                                    for (auto lang : { language::Choice::korean, language::Choice::english })
                                    {
                                        language::choose (lang);
                                        MainComponent x (s, devices, list, scanner, midi, AppFolders { t.folder.getChildFile ("board") });
                                        x.setFlowVisible (flowing);
                                        x.setToolsVisible (tools);
                                        x.setSize (w, h);
                                        x.setVisible (true); // or nothing is found at a place in it
                                        pump (60);
                                        const auto name = juce::String (flowing ? "flow" : "cards") + (tools ? "-tools-" : "-") + juce::String (w) + (lang == language::Choice::korean ? "-ko" : "-en");
                                        for (auto* c : x.getChildren())
                                            if (auto* kinds2 = dynamic_cast<BlockShelf*> (c))
                                            {
                                                auto* row = dynamic_cast<juce::Viewport*> (kinds2->getChildComponent (0))->getViewedComponent();
                                                auto roomy = row->getNumChildComponents() == 9;
                                                for (auto* b : row->getChildren())
                                                    roomy = roomy && b->getWidth() >= juce::GlyphArrangement::getStringWidthInt (style::font (15), dynamic_cast<juce::Button*> (b)->getButtonText()) + 18;
                                                if (! roomy || row->getWidth() > kinds2->getWidth() || (flowing && ! x.flowView()->getBounds().contains (kinds2->getBounds())))
                                                    wrong.add (name);
                                            }
                                        juce::Component *kindsRow = nullptr, *view = nullptr;
                                        for (auto* c : x.getChildren())
                                            if (dynamic_cast<BlockShelf*> (c) != nullptr)
                                                kindsRow = c;
                                            else if (c->getTitle() == tr (u8"흐름도", u8"Flow"))
                                                view = c;
                                        if (view == nullptr || kindsRow == nullptr || ! view->isVisible() || view->getY() != kindsRow->getY()
                                            || view->getRight() > kindsRow->getX() || view->getRight() < kindsRow->getX() - 12
                                            || x.getComponentAt (view->getBounds().getCentre()) != view)
                                            wrong.add (name + "-view");
                                        if (snapshots != juce::File())
                                        {
                                            const auto f = snapshots.getChildFile ("board-" + name + ".png");
                                            f.deleteFile();
                                            juce::FileOutputStream stream (f);
                                            juce::PNGImageFormat().writeImageToStream (x.createComponentSnapshot (x.getLocalBounds()), stream);
                                        }
                                    }
                        language::choose (language::Choice::korean);
                        return wrong.joinIntoString (" ");
                    }();
                    check (inBoard.isEmpty(), "Every kind is in sight inside the panel with the chain, in both views " + inBoard);
                    check (there.size() == 1, "A button for each kind of block above the chain (" + kinds.joinIntoString (", ") + "), none cut off " + there.joinIntoString (" | "));
                }
                while (! s.blocks().empty())
                    s.remove (s.blocks()[0]->uid);
                s.add (BlockType::nam);
                s.add (BlockType::ir);
                const auto order = [&] { juce::StringArray t; for (auto& b : s.blocks()) t.add (b->displayName()); return t.joinIntoString (", "); };
                const auto opened = pick (tr (u8"드라이브", u8"Drive"), 0, "menu-drive") && pick (tr (u8"딜레이·리버브", u8"Delay, reverb"), 1, "menu-time");
                check (opened && s.blocks().size() == 4, "The add menu puts pedals into the chain: " + order());
                snap ("added");

                // The built-in amp and cabinet: from the menu, and their arrows
                while (! s.blocks().empty())
                    s.remove (s.blocks()[0]->uid);
                const auto rig = pick (tr (u8"앰프", u8"Amp"), 1, "menu-amp") && pick (tr (u8"캐비닛", u8"Cabinet"), 0, "menu-cabinet") && m.blockGroups (Lane::main).size() == 9;
                check (rig && order() == "Amp, Cabinet" && s.blocks()[0]->param ("model")->get() == 1, "... and the built-in amps and cabinets: " + order());
                s.loadDefault();
                m.setSize (1240, 640);
                pump (60);
                {
                    juce::TextButton* next = nullptr;
                    std::function<void (juce::Component&)> visit = [&] (juce::Component& c)
                    {
                        if (auto* b = dynamic_cast<juce::TextButton*> (&c); b != nullptr && next == nullptr && b->getTitle() == juce::String (u8"다음 모델"))
                            next = b;
                        for (auto* child : c.getChildren())
                            visit (*child);
                    };
                    visit (m);
                    if (next != nullptr)
                        next->onClick();
                    check (next != nullptr && s.blocks()[1]->param ("model")->get() == 1, "The arrow on the amp's card changes the model");
                }
                snap ("default");
                s.loadDefault();
                s.blocks()[2]->param ("model")->set ((float) CabinetBlock::numDrawn + 3);
                pump (60);
                m.repaint();
                snap ("cabinet-ir");
                m.filesDropped ({ t.folder.getChildFile (juce::String (u8"브리티시 크런치.nam")).getFullPathName() }, 420, 200);
                pumpUntil ([&] { return ! s.isLoading(); }, 10000);
                check (order() == "Noise Gate, NAM, Cabinet", "A NAM file dropped on the built-in amp takes its place: " + order());
                m.setSize (820, 560);
            }
            while (! s.blocks().empty())
                s.remove (s.blocks()[0]->uid);
            s.split();
            for (size_t i = 0; i < pedals.size(); ++i)
                s.add (pedals[i], -1, i % 2 == 0 ? Lane::a : Lane::b);
            m.setSize (2200, 640);
            language::choose (language::Choice::english);
            m.retranslate();
            pump (60);
            check (cardsFit(), "Pedal cards fit in the lanes");
            {
                const auto was = m.getBounds();
                m.setSize (820, 560);
                pump (60);
                int lowest = 1000;
                std::function<void (juce::Component&)> visit = [&] (juce::Component& c)
                {
                    if (auto* knob = dynamic_cast<style::Knob*> (&c); knob != nullptr && dynamic_cast<BlockCard*> (knob->getParentComponent()) != nullptr)
                        if (auto* card = dynamic_cast<BlockCard*> (knob->getParentComponent()); card->block->lane != Lane::main)
                            lowest = juce::jmin (lowest, knob->getHeight());
                    for (int i = 0; i < c.getNumChildComponents(); ++i)
                        visit (*c.getChildComponent (i));
                };
                visit (m);
                check (lowest >= 70 && lowest < 1000 && cardsFit(), "In the smallest window the knobs in the lanes stay usable (" + juce::String (lowest) + " px with name and value)");
                m.setBounds (was);
                pump (60);
            }
            snap ("en-pedals-lanes");
            language::choose (language::Choice::korean);
            m.retranslate();
            m.setSize (1240, 640);
            s.fromTree (before);
            pumpUntil ([&] { return ! s.isLoading(); }, 10000);
            pump (60);
        }
        s.blocks()[1]->midi = { MidiTrigger::Kind::cc, 1, 80 };
        midi.setTrigger (MidiController::nextPreset, { MidiTrigger::Kind::cc, 1, 81 });
        pump (60);
        snap ("midi-cards");
        if (snapshots != juce::File())
        {
            midi.learn ({ true, s.blocks()[2]->uid });
            MidiPanel p (midi, s);
            p.setSize (560, 760);
            const auto f = snapshots.getChildFile ("midi-panel.png");
            f.deleteFile();
            juce::FileOutputStream stream (f);
            juce::PNGImageFormat().writeImageToStream (p.createComponentSnapshot (p.getLocalBounds()), stream);
        }
        {
            // Every text in a window, except the user's own file names
            const auto hangul = [] (const juce::String& t) { for (auto c : t) if (c >= 0xac00 && c <= 0xd7a3) return true; return false; };
            std::function<void (juce::Component&, juce::StringArray&)> collect = [&] (juce::Component& c, juce::StringArray& found)
            {
                juce::StringArray texts { c.getTitle(), c.getName() };
                if (auto* b = dynamic_cast<juce::Button*> (&c)) { texts.add (b->getButtonText()); texts.add (b->getTooltip()); }
                if (auto* l = dynamic_cast<juce::Label*> (&c)) texts.add (l->getText());
                if (auto* x = dynamic_cast<juce::ComboBox*> (&c)) texts.add (x->getTextWhenNothingSelected());
                if (auto* card = dynamic_cast<BlockCard*> (&c)) texts.add (card->details());
                for (auto& t : texts)
                    if (! juce::File::isAbsolutePath (t) && hangul (t.replace (juce::String (u8"브리티시 크런치"), {}).replace (juce::String (u8"한국어"), {})))
                        found.add (t);
                for (auto* child : c.getChildren())
                    collect (*child, found);
            };
            const auto save = [&] (juce::Component& c, const juce::String& name)
            {
                if (snapshots == juce::File())
                    return;
                const auto f = snapshots.getChildFile (name + ".png");
                f.deleteFile();
                juce::FileOutputStream stream (f);
                juce::PNGImageFormat().writeImageToStream (c.createComponentSnapshot (c.getLocalBounds()), stream);
            };
            check (language::isKorean ("ko-KR") && language::isKorean ("ko") && ! language::isKorean ("en-US") && ! language::isKorean ("ja")
                       && language::fromString (language::toString (language::Choice::english)) == language::Choice::english
                       && language::fromString ({}) == language::Choice::automatic, "The language follows the system unless it is chosen");
            juce::StringArray found;
            collect (m, found);
            check (! found.isEmpty(), "The app is in Korean when Korean is chosen");

            m.showMidiSettings();
            language::choose (language::Choice::english); // switching while windows are open
            m.retranslate();
            pump (50);
            found.clear();
            collect (m, found);
            AboutPanel about;
            MidiPanel panel (midi, s);
            for (int k = 0; k < AboutPanel::numPages; ++k)
            {
                about.show ((AboutPanel::Page) k);
                collect (about, found);
                if (hangul (AboutPanel::textFor ((AboutPanel::Page) k)))
                    found.add ("about page " + juce::String (k));
                save (about, "en-about-" + juce::String (k));
            }
            for (auto* type : { "ASIO", "Windows Audio" })
                for (int sizes : { 1, 8 })
                    if (hangul (AudioPanel::advice (type, sizes, true)))
                        found.add ("audio advice");
            check (AudioPanel::advice ("ASIO", 1, true).contains ("Control Panel") && ! AudioPanel::advice ("ASIO", 8, true).contains ("Control Panel")
                       && AudioPanel::advice ("Windows Audio", 8, true).contains ("ASIO") && ! AudioPanel::advice ("CoreAudio", 8, false).contains ("ASIO"), "Buffer size advice fits the device");
            {
                AudioPanel audio (devices, s);
                collect (audio, found);
                save (audio, "en-audio");
            }
            testAudioPanel (save);
            panel.setSize (560, 760);
            collect (panel, found);
            save (panel, "en-midi");
            for (int k = juce::TopLevelWindow::getNumTopLevelWindows(); --k >= 0;)
                collect (*juce::TopLevelWindow::getTopLevelWindow (k), found);
            check (found.isEmpty(), "No Korean is left when English is chosen: " + found.joinIntoString (" | "));
            snap ("en-main");
            m.setSize (820, 560);
            snap ("en-small");
            m.setSize (1240, 640);
            m.setTunerVisible (true);
            snap ("en-tuner");
            m.setTunerVisible (false);
            language::choose (language::Choice::korean);
            m.retranslate();
        }
        {
            AboutPanel p;
            const auto has = [] (AboutPanel::Page page, const char* what) { return AboutPanel::textFor (page).contains (what); };
            check (has (AboutPanel::privacy, "%APPDATA%\\Pedalo") && has (AboutPanel::licence, "GNU AFFERO GENERAL PUBLIC LICENSE") && has (AboutPanel::licence, "END OF TERMS AND CONDITIONS")
                       && has (AboutPanel::notices, "Neural Amp Modeler Core") && has (AboutPanel::notices, "Mozilla Public License"), "The about window holds the privacy policy and every licence");
            for (int k = 0; k < AboutPanel::numPages; ++k)
            {
                p.show ((AboutPanel::Page) k);
                if (snapshots == juce::File())
                    continue;
                const auto f = snapshots.getChildFile ("about-" + juce::String (k) + ".png");
                f.deleteFile();
                juce::FileOutputStream stream (f);
                juce::PNGImageFormat().writeImageToStream (p.createComponentSnapshot (p.getLocalBounds()), stream);
            }
            m.showAbout();
            pump (50);
            m.showAbout();
        }
        testPracticeUi (e, m, t.folder, snapshots);
        testUpdateUi (e, m, t.folder, snapshots);
        e.stop();
    }
    language::choose (language::Choice::automatic);
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    check (true, "UI opens, rebuilds and closes cleanly");
}

static void bench()
{
    TempFolder t;
    juce::AudioBuffer<float> cab (1, 9600); // 200 ms
    juce::Random r (2);
    for (int i = 0; i < 9600; ++i)
        cab.setSample (0, i, (r.nextFloat() - 0.5f) * std::exp (-i / 900.0f));
    writeWav (t.folder.getChildFile ("cab.wav"), cab, 48000);
    for (auto* name : { "wavenet_a1_standard.nam", "A2.nam", "lstm.nam", "2 x wavenet_a1_standard.nam" })
        for (auto [sr, block] : { std::pair { 48000.0, 32 }, { 48000.0, 64 }, { 48000.0, 128 }, { 44100.0, 64 } })
        {
            auto nam = std::make_shared<NamBlock>();
            auto ir = std::make_shared<IrBlock>();
            juce::String error;
            const auto dual = juce::String (name).startsWith ("2 x ");
            const auto model = models.getChildFile (juce::String (name).fromLastOccurrenceOf (" ", false, false));
            nam->loadFile (model, error);
            ir->loadFile (t.folder.getChildFile ("cab.wav"), error);
            Engine e;
            Engine::Blocks chain { std::make_shared<GateBlock>(), nam, std::make_shared<EqBlock>(), ir };
            if (dual)
            {
                auto nam2 = std::make_shared<NamBlock>();
                auto ir2 = std::make_shared<IrBlock>();
                nam2->loadFile (model, error);
                ir2->loadFile (t.folder.getChildFile ("cab.wav"), error);
                nam->lane = ir->lane = chain[2]->lane = Lane::a;
                nam2->lane = ir2->lane = Lane::b;
                chain.insert (chain.end(), { nam2, ir2, std::make_shared<MixBlock>() });
            }
            e.setChain (std::move (chain));
            e.start ({ sr, block });
            const auto in = noise (block, 0.2f);
            std::vector<float> l ((size_t) block), rr ((size_t) block);
            const float* i[] { in.data() };
            float* o[] { l.data(), rr.data() };
            std::vector<double> times;
            for (int k = 0; k < (int) (sr * 2) / block; ++k)
            {
                const auto start = juce::Time::getHighResolutionTicks();
                e.process (i, 1, o, 2, block);
                times.push_back (juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - start));
            }
            e.stop();
            std::sort (times.begin(), times.end());
            const auto budget = block / sr;
            const auto median = 100 * times[times.size() / 2] / budget, p999 = 100 * times[(size_t) ((double) times.size() * 0.999)] / budget;
            check (p999 < 50, juce::String (name).paddedRight (' ', 29) + juce::String (sr / 1000, 1) + " kHz / " + juce::String (block).paddedLeft (' ', 3)
                              + ": median " + juce::String (median, 1) + "%, 99.9th percentile " + juce::String (p999, 1) + "% of real time");
        }
}

//============================================================================== real plug-ins, by hand
// PedaloTests scan-installed <list.xml>          scans this machine the way the app does
// PedaloTests host <list.xml> <index> [png]      loads one of them and puts it through its paces
static int scanInstalled (const juce::File& output, const juce::File& only = {})
{
    juce::KnownPluginList list;
    PluginScanner scanner (list, juce::File::getSpecialLocation (juce::File::currentExecutableFile));
    bool finished = false;
    const auto start = juce::Time::getMillisecondCounter();
    scanner.onFinished = [&] (auto failed)
    {
        for (auto& f : failed)
            std::cout << "FAILED " << f.path << " : " << f.reason << std::endl;
        finished = true;
    };
    scanner.ownFolders = only == juce::File() ? juce::FileSearchPath() : juce::FileSearchPath (only.getFullPathName());
    if (only == juce::File()) scanner.start (true); else scanner.startOwn();
    std::cout << scanner.numTotal() << " files" << std::endl;
    pumpUntil ([&] { return finished; }, 540000);
    list.createXml()->writeTo (output);
    const auto types = list.getTypes();
    for (int i = 0; i < types.size(); ++i)
        std::cout << i << "\t" << (types[i].isInstrument ? "INST" : "FX") << "\t" << types[i].manufacturerName << "\t" << types[i].name << "\t"
                  << types[i].numInputChannels << "/" << types[i].numOutputChannels << std::endl;
    std::cout << "took " << (juce::Time::getMillisecondCounter() - start) / 1000 << " s" << std::endl;
    return finished ? 0 : 1;
}

#if JUCE_WINDOWS
static void dumpStack (HANDLE thread, CONTEXT context)
{
    const auto process = GetCurrentProcess();
    SymSetOptions (SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
    SymInitialize (process, nullptr, TRUE);
    STACKFRAME64 f {};
    f.AddrPC = { context.Rip, 0, AddrModeFlat };
    f.AddrFrame = { context.Rbp, 0, AddrModeFlat };
    f.AddrStack = { context.Rsp, 0, AddrModeFlat };
    for (int i = 0; i < 40 && StackWalk64 (IMAGE_FILE_MACHINE_AMD64, process, thread, &f, &context, nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr) && f.AddrPC.Offset != 0; ++i)
    {
        char module[MAX_PATH] = "?", buffer[sizeof (SYMBOL_INFO) + 256] {};
        const auto base = SymGetModuleBase64 (process, f.AddrPC.Offset);
        GetModuleFileNameA ((HMODULE) base, module, MAX_PATH);
        auto* symbol = reinterpret_cast<SYMBOL_INFO*> (buffer);
        symbol->SizeOfStruct = sizeof (SYMBOL_INFO);
        symbol->MaxNameLen = 255;
        DWORD64 offset = 0;
        const auto named = SymFromAddr (process, f.AddrPC.Offset, &offset, symbol);
        const auto* slash = std::strrchr (module, '\\');
        std::printf ("    #%02d %s+0x%llx %s\n", i, slash != nullptr ? slash + 1 : module, (unsigned long long) (f.AddrPC.Offset - base), named ? symbol->Name : "");
    }
    std::fflush (stdout);
}

/** Prints where we crashed, or where the main thread is stuck after `hangSeconds`. */
static void installDiagnostics (int hangSeconds)
{
    SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    SetUnhandledExceptionFilter ([] (EXCEPTION_POINTERS* e) -> LONG
    {
        std::printf ("CRASH code %08lx thread %lu\n", e->ExceptionRecord->ExceptionCode, GetCurrentThreadId());
        dumpStack (GetCurrentThread(), *e->ContextRecord);
        TerminateProcess (GetCurrentProcess(), 139);
        return EXCEPTION_EXECUTE_HANDLER;
    });
    static HANDLE mainThread;
    DuplicateHandle (GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &mainThread, 0, FALSE, DUPLICATE_SAME_ACCESS);
    std::thread ([hangSeconds]
    {
        Sleep ((DWORD) hangSeconds * 1000);
        SuspendThread (mainThread);
        CONTEXT c {};
        c.ContextFlags = CONTEXT_FULL;
        GetThreadContext (mainThread, &c);
        std::printf ("HANG: main thread is at\n");
        dumpStack (mainThread, c);
        EnumWindows ([] (HWND h, LPARAM) -> BOOL
        {
            DWORD pid = 0;
            const auto tid = GetWindowThreadProcessId (h, &pid);
            if (pid == GetCurrentProcessId() && IsWindowVisible (h))
            {
                char title[200] {}, name[200] {};
                RECT rc {};
                InternalGetWindowText (h, reinterpret_cast<LPWSTR> (title), 100);
                GetClassNameA (h, name, 200);
                GetWindowRect (h, &rc);
                std::printf ("  WINDOW '%ls' class %s %ldx%ld thread %lu enabled %d\n", reinterpret_cast<LPWSTR> (title), name, rc.right - rc.left, rc.bottom - rc.top, tid, IsWindowEnabled (h));
            }
            return TRUE;
        }, 0);
        const auto snapshot = CreateToolhelp32Snapshot (TH32CS_SNAPTHREAD, 0);
        THREADENTRY32 t { sizeof (THREADENTRY32) };
        for (auto more = Thread32First (snapshot, &t); more; more = Thread32Next (snapshot, &t))
        {
            if (t.th32OwnerProcessID != GetCurrentProcessId() || t.th32ThreadID == GetCurrentThreadId() || t.th32ThreadID == GetThreadId (mainThread))
                continue;
            if (const auto h = OpenThread (THREAD_ALL_ACCESS, FALSE, t.th32ThreadID))
            {
                SuspendThread (h);
                CONTEXT tc {};
                tc.ContextFlags = CONTEXT_FULL;
                GetThreadContext (h, &tc);
                std::printf (" THREAD %lu\n", t.th32ThreadID);
                dumpStack (h, tc);
                ResumeThread (h);
                CloseHandle (h);
            }
        }
        TerminateProcess (GetCurrentProcess(), 124);
    }).detach();
}
#else
static void installDiagnostics (int) {} // macOS writes crash reports itself; use "sample" for hangs
#endif

/** Narrows down plug-ins that hang while being destroyed. Flags: e = open editor, s = restore state,
    2 = destroy while a second instance is alive, l = destroy long after the editor has closed. */
static int lifecycle (const juce::File& listFile, int index, const juce::String& flags)
{
    juce::KnownPluginList list;
    list.recreateFromXml (*juce::parseXML (listFile));
    juce::AudioPluginFormatManager formats;
    juce::addDefaultFormatsToManager (formats);
    juce::String error;
    const auto make = [&] { return formats.createPluginInstance (list.getTypes()[index], 48000, 128, error); };
    auto a = make();
    std::unique_ptr<juce::AudioPluginInstance> b;
    a->prepareToPlay (48000, 128);
    juce::AudioBuffer<float> audio (2, 128);
    juce::MidiBuffer midi;
    for (int i = 0; i < 200; ++i)
    {
        audio.clear();
        a->processBlock (audio, midi);
    }
    pump (500);
    if (flags.contains ("e"))
    {
        juce::DocumentWindow w ("editor", juce::Colours::black, 0);
        w.setUsingNativeTitleBar (true);
        w.setContentOwned (a->createEditorIfNeeded(), true);
        w.setVisible (true);
        pump (2500);
        w.clearContentComponent();
    }
    if (flags.contains ("s"))
    {
        juce::MemoryBlock state;
        a->getStateInformation (state);
        a->setStateInformation (state.getData(), (int) state.getSize());
    }
    if (flags.contains ("2"))
        b = make();
    if (flags.contains ("l"))
        pump (3000);
    a->releaseResources();
    const auto start = juce::Time::getMillisecondCounter();
    a.reset();
    std::cout << "destroyed in " << juce::Time::getMillisecondCounter() - start << " ms" << std::endl;
    b.reset();
    std::cout << "second destroyed" << std::endl;
    return 0;
}

static int hostInstalled (const juce::File& listFile, int index, const juce::File& png)
{
    style::LookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel (&look);
    TempFolder t;
    juce::KnownPluginList list;
    list.recreateFromXml (*juce::parseXML (listFile));
    const auto d = list.getTypes()[index];
    std::cout << "== " << d.manufacturerName << " / " << d.name << std::endl;
    Engine e;
    e.start ({ 48000, 128 });
    {
        juce::AudioDeviceManager devices;
        PluginScanner scanner (list, {});
        Session s (e);
        MidiController midi (s);
        MainComponent m (s, devices, list, scanner, midi, AppFolders { t.folder });
        auto start = juce::Time::getMillisecondCounterHiRes();
        auto uid = s.addPlugin (d);
        const auto loaded = pumpUntil ([&] { return ! s.isLoading(); }, 40000);
        check (loaded && s.find (uid)->error.isEmpty(), "loads in " + juce::String (juce::Time::getMillisecondCounterHiRes() - start, 0) + " ms " + s.find (uid)->error);
        const auto instance = [&] { return dynamic_cast<PluginBlock&> (*s.find (uid)).getInstance(); };
        if (instance() == nullptr)
            return 1;
        std::cout << "        file " << d.fileOrIdentifier << std::endl;
        std::cout << "        channels " << instance()->getMainBusNumInputChannels() << "/" << instance()->getMainBusNumOutputChannels()
                  << " total " << instance()->getTotalNumInputChannels() << "/" << instance()->getTotalNumOutputChannels()
                  << " latency " << instance()->getLatencySamples() << " params " << instance()->getParameters().size() << std::endl;

        // Audio runs on its own thread from here on, in real time, as it does in the app
        std::atomic<bool> stop { false }, finite { true };
        std::atomic<float> peak { 0 };
        std::atomic<double> worst { 0 }, sum { 0 };
        std::atomic<int> blocks { 0 };
        std::thread audio ([&]
        {
            const auto in = sine (196, 48000, 48000, 0.2f);
            std::vector<float> l (128), r (128);
            float* o[] { l.data(), r.data() };
            auto next = juce::Time::getMillisecondCounterHiRes();
            for (size_t pos = 0; ! stop; pos = (pos + 128) % (48000 - 128))
            {
                const float* i[] { in.data() + pos };
                const auto before = juce::Time::getMillisecondCounterHiRes();
                e.process (i, 1, o, 2, 128);
                const auto took = juce::Time::getMillisecondCounterHiRes() - before;
                sum = sum + took;
                worst = juce::jmax (worst.load(), took);
                ++blocks;
                for (auto x : l)
                {
                    finite = finite && std::isfinite (x);
                    peak = juce::jmax (peak.load(), std::abs (x));
                }
                next += 128 / 48.0;
                if (const auto wait = next - juce::Time::getMillisecondCounterHiRes(); wait > 1)
                    juce::Thread::sleep ((int) wait);
            }
        });
        pump (2000);
        check (finite && ! s.find (uid)->faulted, "audio is finite, peak " + juce::String (peak.load(), 3));
        std::cout << "        cpu mean " << juce::String (100 * sum / blocks / (128 / 48.0), 1) << "% worst block " << juce::String (worst.load(), 2) << " ms of 2.67" << std::endl;

        const auto windowsBefore = juce::TopLevelWindow::getNumTopLevelWindows();
        start = juce::Time::getMillisecondCounterHiRes();
        m.openEditor (uid);
        const auto openMs = juce::Time::getMillisecondCounterHiRes() - start;
        pump (2500);
        auto* w = juce::TopLevelWindow::getNumTopLevelWindows() > windowsBefore ? juce::TopLevelWindow::getTopLevelWindow (juce::TopLevelWindow::getNumTopLevelWindows() - 1) : nullptr;
        check (w != nullptr && w->getWidth() > 50 && w->getHeight() > 50, "editor opens in " + juce::String (openMs, 0) + " ms, size " + (w != nullptr ? w->getBounds().toString() : juce::String()));
       #if JUCE_WINDOWS
        if (w != nullptr && png != juce::File())
        {
            const auto h = (HWND) w->getWindowHandle();
            RECT rc;
            GetWindowRect (h, &rc);
            const auto width = rc.right - rc.left, height = rc.bottom - rc.top;
            const auto screen = GetDC (nullptr);
            const auto dc = CreateCompatibleDC (screen);
            BITMAPINFO info {};
            info.bmiHeader = { sizeof (BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB };
            void* bits = nullptr;
            const auto bitmap = CreateDIBSection (dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
            SelectObject (dc, bitmap);
            PrintWindow (h, dc, 2);
            juce::Image image (juce::Image::RGB, width, height, false);
            for (int y = 0; y < height; ++y)
                for (int x = 0; x < width; ++x)
                {
                    const auto c = static_cast<juce::uint32*> (bits)[y * width + x];
                    image.setPixelAt (x, y, juce::Colour ((juce::uint8) (c >> 16), (juce::uint8) (c >> 8), (juce::uint8) c));
                }
            png.deleteFile();
            juce::FileOutputStream stream (png);
            juce::PNGImageFormat().writeImageToStream (image, stream);
            DeleteObject (bitmap);
            DeleteDC (dc);
            ReleaseDC (nullptr, screen);
        }
       #endif

        // Preset round trip, with the editor still open
        const auto saved = s.toTree();
        std::cout << "        state " << saved.getChild (0)["state"].toString().length() / 1024 << " KB (base64)" << std::endl;
        start = juce::Time::getMillisecondCounterHiRes();
        s.fromTree (saved);
        const auto reloaded = pumpUntil ([&] { return ! s.isLoading(); }, 40000);
        check (reloaded, "preset reloads in " + juce::String (juce::Time::getMillisecondCounterHiRes() - start, 0) + " ms");
        uid = s.blocks()[0]->uid;
        check (s.find (uid)->error.isEmpty(), "no error after reload " + s.find (uid)->error);
        pump (800);
        check (s.toTree().getChild (0)["state"].toString().isNotEmpty(), "still answers after reload");
        m.openEditor (uid);
        pump (500);

        // Together with a NAM amp and a cabinet: plug-in -> NAM -> IR, then NAM -> IR -> plug-in
        juce::AudioBuffer<float> cab (1, 4800);
        for (int i = 0; i < 4800; ++i)
            cab.setSample (0, i, std::exp (-i / 60.0f) * std::cos (i * 0.25f));
        writeWav (t.folder.getChildFile ("cab.wav"), cab, 44100);
        s.addFile (models.getChildFile ("wavenet_a1_standard.nam"));
        s.addFile (t.folder.getChildFile ("cab.wav"));
        pumpUntil ([&] { return ! s.isLoading(); }, 20000);
        for (auto* order : { "plug-in > NAM > IR", "NAM > IR > plug-in" })
        {
            pump (400);
            peak = 0;
            sum = 0;
            blocks = 0;
            pump (1200);
            check (finite && std::none_of (s.blocks().begin(), s.blocks().end(), [] (auto& b) { return b->faulted || b->error.isNotEmpty(); }),
                   juce::String (order) + ": finite, peak " + juce::String (peak.load(), 3) + ", cpu " + juce::String (100 * sum / juce::jmax (1, blocks.load()) / (128 / 48.0), 1) + "%");
            s.move (uid, 2);
        }

        // Another sample rate and buffer size
        stop = true;
        audio.join();
        e.stop();
        e.start ({ 44100, 480 });
        const auto out = run (e, sine (196, 44100, 44100, 0.2f), 480);
        check (std::all_of (out.begin(), out.end(), [] (float x) { return std::isfinite (x); }) && ! s.find (uid)->faulted, "works at 44.1 kHz / 480");
        s.remove (uid);
        pump (200);
        m.closeEditors();
        e.stop();
        e.setChain ({});
    }
    PluginReaper::collectAll();
    check (true, "closes cleanly");
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    exitImmediately (failures == 0 ? 0 : 1); // as the app does
}

/** Manual: opens every real MIDI input the way the app does and prints what arrives. */
static int midiMonitor (int seconds, const juce::File& png)
{
    style::LookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel (&look);
    int bad = 0;
    {
        Engine e;
        Session s (e);
        MidiController midi (s);
        // A stale identifier, as after replugging: must be found by name
        juce::XmlElement xml ("MIDI");
        for (auto& d : juce::MidiInput::getAvailableDevices())
        {
            auto* x = xml.createNewChildElement ("DEVICE");
            x->setAttribute ("name", d.name);
            x->setAttribute ("id", "stale");
        }
        for (int round = 0; round < 3; ++round) // closing and reopening must work too
            midi.fromXml (xml);
        for (auto& d : midi.getDevices())
        {
            std::cout << d.info.name << " [" << d.info.identifier << "] " << (d.connected ? "open" : "NOT OPEN") << std::endl;
            bad += d.connected ? 0 : 1;
        }
        MidiPanel panel (midi, s);
        if (png != juce::File())
        {
            png.deleteFile();
            juce::FileOutputStream stream (png);
            juce::PNGImageFormat().writeImageToStream (panel.createComponentSnapshot (panel.getLocalBounds()), stream);
        }
        juce::String shown;
        for (int i = 0; i < seconds * 50; ++i)
        {
            pump (20);
            if (midi.lastMessage() != shown)
                std::cout << (shown = midi.lastMessage()) << std::endl;
        }
    }
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    return bad;
}

/** Manual: measures a real device, silently.
    PedaloTests device-check <type> <device> <seconds per size> <sizes, comma separated or "all">
    The chain is gate, standard NAM, EQ, cab, fed with noise; the output stays muted, and that is checked too. */
static int deviceCheck (const juce::String& typeName, const juce::String& name, int seconds, const juce::String& sizeList)
{
    struct Probe : juce::AudioIODeviceCallback
    {
        Engine engine;
        std::vector<float> noiseData = noise (1 << 16, 0.2f);
        size_t noisePos = 0;
        std::vector<juce::int64> begin, end; // reserved in advance
        std::vector<int> sizes;
        float inPeak = 0, outPeak = 0;
        std::atomic<bool> recording { false };
        int priority = 0;

        void audioDeviceAboutToStart (juce::AudioIODevice* d) override { engine.audioDeviceAboutToStart (d); }
        void audioDeviceStopped() override { engine.stop(); }
        void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut, int n, const juce::AudioIODeviceCallbackContext&) override
        {
            const auto t0 = juce::Time::getHighResolutionTicks();
            for (int c = 0; c < numIn; ++c)
                inPeak = juce::jmax (inPeak, juce::FloatVectorOperations::findMaximum (in[c], n));
            if (noisePos + (size_t) n > noiseData.size())
                noisePos = 0;
            const float* source[] { noiseData.data() + noisePos };
            noisePos += (size_t) n;
            engine.process (source, 1, out, numOut, n);
            for (int c = 0; c < numOut; ++c)
                for (int i = 0; i < n; ++i)
                    outPeak = juce::jmax (outPeak, std::abs (out[c][i]));
            if (recording && begin.size() < begin.capacity())
            {
               #if JUCE_WINDOWS
                priority = GetThreadPriority (GetCurrentThread());
               #endif
                begin.push_back (t0);
                end.push_back (juce::Time::getHighResolutionTicks());
                sizes.push_back (n);
            }
        }
    };

    TempFolder t;
    juce::AudioBuffer<float> cab (1, 9600);
    juce::Random r (2);
    for (int i = 0; i < 9600; ++i)
        cab.setSample (0, i, (r.nextFloat() - 0.5f) * std::exp (-i / 900.0f));
    writeWav (t.folder.getChildFile ("cab.wav"), cab, 48000);

    Probe probe;
    probe.engine.muted = true;
    auto nam = std::make_shared<NamBlock>();
    auto ir = std::make_shared<IrBlock>();
    juce::String error;
    nam->loadFile (models.getChildFile ("wavenet_a1_standard.nam"), error);
    ir->loadFile (t.folder.getChildFile ("cab.wav"), error);
    probe.engine.setChain ({ std::make_shared<GateBlock>(), nam, std::make_shared<EqBlock>(), ir });

    int bad = 0;
    {
        juce::AudioDeviceManager devices;
        juce::OwnedArray<juce::AudioIODeviceType> types;
        devices.createAudioDeviceTypes (types);
        juce::AudioIODeviceType* type = nullptr;
        for (auto* x : types)
            if (x->getTypeName() == typeName)
                type = x;
        if (type == nullptr)
            return 1;
        type->scanForDevices();
        std::cout << typeName << ": out " << type->getDeviceNames (false).joinIntoString (" | ") << "; in " << type->getDeviceNames (true).joinIntoString (" | ") << std::endl;
        const auto pick = [&] (bool input) { for (auto& d : type->getDeviceNames (input)) if (d.contains (name)) return d; return juce::String(); };
        std::unique_ptr<juce::AudioIODevice> device (type->createDevice (pick (false), pick (true)));
        if (device == nullptr)
        {
            std::cout << "no such device" << std::endl;
            return 1;
        }
        const auto available = device->getAvailableBufferSizes();
        std::cout << device->getName() << "\nchannels in: " << device->getInputChannelNames().joinIntoString (", ") << " out: " << device->getOutputChannelNames().joinIntoString (", ") << "\nrates:";
        for (auto x : device->getAvailableSampleRates())
            std::cout << " " << x;
        std::cout << "\nrate now " << device->getCurrentSampleRate() << ", default buffer " << device->getDefaultBufferSize() << ", sizes:";
        for (auto x : available)
            std::cout << " " << x;
        std::cout << std::endl;

        juce::Array<int> wanted;
        if (sizeList == "all")
            wanted = available;
        else
            for (auto& x : juce::StringArray::fromTokens (sizeList, ",", {}))
                wanted.add (x.getIntValue());

        juce::BigInteger two;
        two.setRange (0, 2, true);
        for (auto size : wanted)
        {
            const auto openStart = juce::Time::getMillisecondCounterHiRes();
            error = device->open (two, two, 48000, size);
            if (error.isNotEmpty())
            {
                std::cout << size << ": OPEN FAILED " << error << std::endl;
                ++bad;
                continue;
            }
            probe.begin.clear(); probe.end.clear(); probe.sizes.clear();
            const auto room = (size_t) (48000.0 * (seconds + 5) / 16);
            probe.begin.reserve (room); probe.end.reserve (room); probe.sizes.reserve (room);
            probe.inPeak = probe.outPeak = 0;
            device->start (&probe);
            const auto openMs = juce::Time::getMillisecondCounterHiRes() - openStart;
            pump (700); // let it settle
            const auto xrunsBefore = device->getXRunCount();
            probe.recording = true;
            pump (seconds * 1000);
            probe.recording = false;
            const auto xruns = device->getXRunCount() - xrunsBefore;
            const auto sr = device->getCurrentSampleRate();
            const auto actual = device->getCurrentBufferSizeSamples(), li = device->getInputLatencyInSamples(), lo = device->getOutputLatencyInSamples();
            device->stop();
            device->close();

            const auto n = probe.begin.size();
            if (n < 100)
            {
                std::cout << size << ": only " << n << " callbacks" << std::endl;
                ++bad;
                continue;
            }
            const auto toMs = [] (juce::int64 ticks) { return 1000 * juce::Time::highResolutionTicksToSeconds (ticks); };
            const auto period = 1000.0 * actual / sr;
            std::vector<double> load, gap;
            juce::int64 samples = 0;
            int late = 0, odd = 0;
            for (size_t i = 0; i < n; ++i)
            {
                load.push_back (100 * toMs (probe.end[i] - probe.begin[i]) / period);
                odd += probe.sizes[i] != actual;
                if (i > 0)
                {
                    samples += probe.sizes[i - 1];
                    gap.push_back (toMs (probe.begin[i] - probe.begin[i - 1]));
                    // Double buffered: finishing more than a period after the ideal next start is audible.
                    late += gap.back() > 2 * period;
                }
            }
            const auto wall = toMs (probe.begin[n - 1] - probe.begin[0]) / 1000;
            const auto lost = wall * sr - (double) samples;
            std::sort (load.begin(), load.end());
            std::sort (gap.begin(), gap.end());
            const auto at = [] (auto& v, double q) { return v[(size_t) ((double) (v.size() - 1) * q)]; };
            std::cout << size << (actual != size ? " (got " + juce::String (actual) + ")" : juce::String()) << " @ " << sr
                      << " | in " << li << " + out " << lo << " = " << juce::String (1000.0 * (li + lo) / sr, 2) << " ms"
                      << " | load med " << juce::String (at (load, 0.5), 1) << " p99.9 " << juce::String (at (load, 0.999), 1) << " max " << juce::String (load.back(), 1) << " %"
                      << " | gap med " << juce::String (at (gap, 0.5), 2) << " p99.9 " << juce::String (at (gap, 0.999), 2) << " max " << juce::String (gap.back(), 2) << " of " << juce::String (period, 2) << " ms"
                      << " | driver xruns " << xruns << ", gaps>2x " << late << ", odd sizes " << odd << ", missing samples " << juce::String (lost, 0)
                      << " | n " << n << " prio " << probe.priority << " open " << juce::String (openMs, 0) << " ms"
                      << " | in peak " << juce::String (juce::Decibels::gainToDecibels (probe.inPeak), 1) << " dB, output " << (probe.outPeak == 0.0f ? "silent" : "NOT SILENT") << std::endl;
            bad += probe.outPeak != 0.0f;
        }
        std::cout << "afterwards: rate " << device->getCurrentSampleRate() << ", default buffer " << device->getDefaultBufferSize() << std::endl;
    }
    probe.engine.setChain ({});
    probe.engine.collectGarbage();
    return bad;
}

int main (int argc, char* argv[])
{
   #if JUCE_WINDOWS
    SetConsoleOutputCP (CP_UTF8);
   #endif
    const juce::ScopedJuceInitialiser_GUI gui;

    // Plug-in scans start this very executable as their child process.
   #if JUCE_WINDOWS
    const auto args = juce::StringArray::fromTokens (juce::String (GetCommandLineW()), true);
   #else
    juce::StringArray args;
    for (int i = 0; i < argc; ++i)
        args.add (juce::String::fromUTF8 (argv[i]));
   #endif
    if (args.size() >= 4 && args[1] == PluginScanner::childFlag)
        return PluginScanner::runChild (args[2].unquoted(), juce::File (args[3].unquoted()));

    if (args.size() >= 6 && args[1] == "device-check")
        return deviceCheck (args[2].unquoted(), args[3].unquoted(), args[4].getIntValue(), args[5].unquoted());
    if (args.size() >= 3 && args[1] == "midi-monitor")
        return midiMonitor (args[2].getIntValue(), args.size() > 3 ? juce::File::getCurrentWorkingDirectory().getChildFile (args[3].unquoted()) : juce::File());
   #if PEDALO_SEPARATION
    if (args.size() >= 4 && args[1] == "separate")
        return separateCommand (juce::File::getCurrentWorkingDirectory().getChildFile (args[2].unquoted()), juce::File::getCurrentWorkingDirectory().getChildFile (args[3].unquoted()));
   #endif
    if (args.size() >= 3 && args[1] == "scan-installed")
        return scanInstalled (juce::File::getCurrentWorkingDirectory().getChildFile (args[2].unquoted()), args.size() > 3 ? juce::File::getCurrentWorkingDirectory().getChildFile (args[3].unquoted()) : juce::File());
    if (args.size() >= 4 && args[1] == "lifecycle")
    {
        installDiagnostics (20);
        return lifecycle (juce::File::getCurrentWorkingDirectory().getChildFile (args[2].unquoted()), args[3].getIntValue(), args[4]);
    }
    if (args.size() >= 4 && args[1] == "host")
        installDiagnostics (45);
    if (args.size() >= 4 && args[1] == "host")
        return hostInstalled (juce::File::getCurrentWorkingDirectory().getChildFile (args[2].unquoted()), args[3].getIntValue(),
                              args.size() > 4 ? juce::File::getCurrentWorkingDirectory().getChildFile (args[4].unquoted()) : juce::File());

    if (args.size() >= 3 && args[1] == "update") // the real GitHub, as if this were an older version
        return updateCommand (args[2].unquoted());
    if (args.size() >= 3 && args[1] == "screenshots") // the README's pictures
        return screenshotsCommand (juce::File::getCurrentWorkingDirectory().getChildFile (args[2].unquoted()));

    const juce::String only = argc > 1 ? argv[1] : "";
    const auto snapshots = argc > 2 ? juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]) : juce::File();
    const auto group = [&] (const char* name, auto test)
    {
        if (only.isEmpty() || only == name)
        {
            std::cout << name << std::endl;
            test();
        }
    };
    group ("dsp", testDsp);
    group ("effects", testEffects);
    group ("amps", testBuiltInRigs);
    group ("nam", testNam);
    group ("ir", testIr);
    group ("engine", testEngine);
    group ("lanes", testLanes);
    group ("session", testSession);
    group ("midi", testMidi);
    group ("plugin", testPlugin);
    group ("tuner", testTuner);
    group ("ui", [&] { testUi (snapshots); });
    group ("practice", testPractice);
    group ("updater", testUpdater);
    group ("tone3000", [&] { testTone3000 (snapshots); });
    group ("rig", [&] { testRig (snapshots); });
   #if PEDALO_SEPARATION
    group ("separator", testSeparator);
   #endif
    group ("bench", bench);
    std::cout << checks - failures << "/" << checks << " passed" << std::endl;
    return failures == 0 && checks > 0 ? 0 : 1;
}
