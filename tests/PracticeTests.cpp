// Metronome, drum machine, backing tracks, looper and recorder.
#include "Harness.h"
#include "Platform.h"
#include "engine/Engine.h"
#include "engine/PitchDetector.h"
#include <chrono>
#include <set>

namespace
{
using Signal = std::vector<float>;
constexpr double sr = 48000;
constexpr int block = 64;

juce::String str (double v, int digits = 1) { return juce::String (v, digits); }

bool pumpUntil (std::function<bool()> done, int timeoutMs = 20000)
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

struct TempFolder
{
    TempFolder() { folder.createDirectory(); }
    ~TempFolder() { folder.deleteRecursively(); }
    juce::File folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Pedalo practice " + juce::Uuid().toString());
};

/** Values on the 16-bit grid, so the file keeps them exactly. */
Signal quantised (Signal x)
{
    for (auto& v : x)
        v = (float) juce::jlimit (-32767, 32767, juce::roundToInt (v * 32768.0f)) / 32768.0f;
    return x;
}

bool writeWav (const juce::File& f, const Signal& l, const Signal& r, int bits = 16)
{
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = f.createOutputStream();
    auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2).withBitsPerSample (bits));
    const float* ch[] { l.data(), r.data() };
    return writer != nullptr && writer->writeFromFloatArrays (ch, 2, (int) l.size());
}

struct Wav
{
    Signal l, r;
    int bits = 0;
    double rate = 0;
};
Wav readWav (const juce::File& f)
{
    Wav w;
    std::unique_ptr<juce::AudioFormatReader> reader (juce::WavAudioFormat().createReaderFor (f.createInputStream().release(), true));
    if (reader == nullptr)
        return w;
    juce::AudioBuffer<float> b (2, (int) reader->lengthInSamples);
    reader->read (&b, 0, b.getNumSamples(), 0, true, true);
    w.l.assign (b.getReadPointer (0), b.getReadPointer (0) + b.getNumSamples());
    w.r.assign (b.getReadPointer (1), b.getReadPointer (1) + b.getNumSamples());
    w.bits = (int) reader->bitsPerSample;
    w.rate = reader->sampleRate;
    return w;
}

/** Plays n samples of guitar (both sides) through the practice tools alone. */
Signal play (Practice& p, int n, const Signal* guitar = nullptr, Signal* right = nullptr)
{
    Signal l ((size_t) n), r ((size_t) n);
    if (guitar != nullptr)
        for (int i = 0; i < n; ++i)
            l[(size_t) i] = r[(size_t) i] = i < (int) guitar->size() ? (*guitar)[(size_t) i] : 0.0f;
    for (int pos = 0; pos < n; pos += block)
        p.process (l.data() + pos, r.data() + pos, nullptr, juce::jmin (block, n - pos));
    if (right != nullptr)
        *right = r;
    return l;
}

Signal run (Engine& e, const Signal& in, int size)
{
    Signal l (in.size()), r (in.size());
    for (size_t pos = 0; pos < in.size(); pos += (size_t) size)
    {
        const float* i[] { in.data() + pos };
        float* o[] { l.data() + pos, r.data() + pos };
        e.process (i, 1, o, 2, (int) juce::jmin ((size_t) size, in.size() - pos));
    }
    return l;
}

std::vector<int> onsets (const Signal& x)
{
    std::vector<int> v;
    for (size_t i = 0; i < x.size(); ++i)
        if (x[i] != 0 && (i == 0 || x[i - 1] == 0))
            v.push_back ((int) i);
    return v;
}

juce::String list (const std::vector<int>& v, size_t most = 6)
{
    juce::StringArray s;
    for (size_t i = 0; i < juce::jmin (most, v.size()); ++i)
        s.add (juce::String (v[i]));
    return s.joinIntoString (" ");
}

const Pattern& builtIn (const char* id)
{
    for (auto& p : Rhythm::builtIn())
        if (p.id == id)
            return p;
    return Rhythm::builtIn().front();
}

float pitch (const Signal& x, size_t from)
{
    const auto f = PitchDetector::detect (x.data() + from, PitchDetector::windowSize, sr);
    return f.value_or (0.0f);
}

void loadSong (Player& player, const juce::Array<juce::File>& files)
{
    juce::String error = "pending";
    player.load (files, [&] (juce::String e) { error = e; });
    check (pumpUntil ([&] { return error != "pending"; }) && error.isEmpty(), "Loads " + juce::String (files.size()) + " file(s) " + error);
}

//==============================================================================
void testRhythm()
{
    std::atomic<float> bpm { 120 };
    {
        Practice p (bpm);
        p.prepare ({ sr, block });
        p.rhythm.start();
        const auto o = onsets (play (p, (int) sr * 4));
        check (o.size() == 8 && o[0] == 0 && o[1] == 24000 && o[7] == 7 * 24000, "Metronome at 120 bpm clicks every 24000 samples: " + list (o, 8));

        bpm = 97;
        p.rhythm.start();
        const auto odd = onsets (play (p, (int) sr * 6));
        const auto step = 60 * sr / 97;
        auto exact = odd.size() >= 9;
        for (size_t k = 0; exact && k < odd.size(); ++k)
            exact = odd[k] == (int) std::floor (k * step + 1e-9);
        check (exact, "At 97 bpm each click lands in the sample its time falls in: " + list (odd));

        bpm = 120;
        auto swung = builtIn ("click-8ths");
        swung.swing = 0.5f;
        p.rhythm.setPattern (swung);
        p.rhythm.start();
        const auto s = onsets (play (p, (int) sr));
        check (s.size() >= 4 && s[0] == 0 && s[1] == 14000 && s[2] == 24000 && s[3] == 38000, "Swing 0.5 moves the offbeats by a sixth of a step pair: " + list (s));
    }
    {
        bpm = 120;
        Practice p (bpm);
        p.prepare ({ sr, block });
        p.rhythm.setPattern (builtIn ("rock"));
        p.rhythm.start (1);
        check (p.rhythm.isCountingIn(), "Counting in");
        const auto firstBar = play (p, 96000);
        const auto o = onsets (firstBar);
        check (o.size() == 4 && o[0] == 0 && o[1] == 24000 && o[3] == 72000 && p.rhythm.currentStep() == -1, "The count-in is one bar of clicks on the beats: " + list (o));
        const auto next = play (p, 100);
        check (next[0] != 0 && ! p.rhythm.isCountingIn() && p.rhythm.currentStep() == 0, "The pattern starts right after the count-in");
        p.rhythm.stop();
        play (p, (int) sr * 2);
        check (p.rhythm.currentStep() == -1 && onsets (play (p, 4800)).empty(), "Stopped: silence once the last hit has rung out");
    }
    {
        bpm = 100;
        Practice p (bpm);
        p.prepare ({ sr, block });
        p.rhythm.setTrainer (true, 5, 1, 112);
        p.rhythm.start();
        std::set<float> seen;
        for (int i = 0; i < (int) (sr * 14) / block; ++i)
        {
            play (p, block);
            seen.insert (bpm.load());
        }
        check (seen == std::set<float> { 100, 105, 110, 112 } && bpm == 112, "Trainer: +5 bpm a bar, stops at 112 (" + str (bpm.load()) + ")");
    }
}

void testPlayer (TempFolder& t)
{
    std::atomic<float> bpm { 120 };
    Practice p (bpm);
    p.prepare ({ sr, block });
    auto& player = p.player;

    // Speed 1, key 0: the file itself.
    const auto nl = quantised (noise ((int) sr, 0.5f, 3)), nr = quantised (noise ((int) sr, 0.5f, 4));
    writeWav (t.folder.getChildFile ("noise.wav"), nl, nr);
    loadSong (player, { t.folder.getChildFile ("noise.wav") });
    checkNear (player.length(), 1, 1e-9, "Length");
    player.play();
    Signal r;
    const auto l = play (p, (int) sr, nullptr, &r);
    check (l == nl && r == nr, "At speed 1 the output is the file, bit for bit (largest difference " + str (juce::jmax (maxDifference (l, nl), maxDifference (r, nr)), 8) + ")");
    check (! player.isPlaying(), "Stops at the end");

    // Slower: same pitch, twice as long
    const auto tone = sine (220, sr, (int) sr * 3, 0.3f);
    writeWav (t.folder.getChildFile ("tone.wav"), tone, tone);
    loadSong (player, { t.folder.getChildFile ("tone.wav") });
    player.speed = 0.5f;
    player.play();
    const auto slow = play (p, (int) sr * 2);
    checkNear (player.position(), 1.0, 0.01, "Half speed: two seconds play one second of the song");
    checkNear (pitch (slow, (size_t) sr), 220, 2, "Half speed keeps the pitch");
    player.speed = 1;
    player.semitones = 12;
    player.seek (0);
    const auto high = play (p, (int) sr);
    checkNear (pitch (high, 24000), 440, 4, "+12 semitones doubles the pitch");
    player.semitones = 0;

    // A loop that doesn't line up with the wave: the seam is smoothed.
    player.setLoop (0.3, 0.8137);
    player.seek (0.3);
    player.play();
    const auto looped = play (p, (int) sr * 2);
    float jump = 0;
    for (size_t i = 1; i < looped.size(); ++i)
        jump = juce::jmax (jump, std::abs (looped[i] - looped[i - 1]));
    const auto smooth = (float) (juce::MathConstants<double>::twoPi * 220 / sr * 0.3);
    check (jump < smooth * 1.2f && player.isPlaying(), "The loop wraps without a click (largest step " + str (jump, 4) + ", the sine's own " + str (smooth, 4) + ")");
    check (player.position() >= 0.3 && player.position() < 0.82, "The position stays in the loop (" + str (player.position(), 3) + ")");
    player.clearLoop();
    player.pause();

    // Two stems: mute and solo
    const auto low = sine (220, sr, (int) sr, 0.3f), upper = sine (330, sr, (int) sr, 0.3f);
    writeWav (t.folder.getChildFile ("a.wav"), low, low);
    writeWav (t.folder.getChildFile ("b.wav"), upper, upper);
    loadSong (player, { t.folder.getChildFile ("a.wav"), t.folder.getChildFile ("b.wav") });
    check (player.numTracks() == 2 && player.tracks[1].name == "b", "Two tracks, named after their files");
    const auto measure = [&] (float& a, float& b)
    {
        player.seek (0);
        player.play();
        const auto x = play (p, 24000);
        a = (float) amplitude (x, 220, sr, 12000);
        b = (float) amplitude (x, 330, sr, 12000);
    };
    float a, b;
    player.tracks[0].muted = true;
    measure (a, b);
    check (a < 0.001f && std::abs (b - 0.3f) < 0.01f, "Muting the first track leaves the second (" + str (a, 4) + ", " + str (b, 4) + ")");
    player.tracks[0].muted = false;
    player.tracks[0].soloed = true;
    measure (a, b);
    check (std::abs (a - 0.3f) < 0.01f && b < 0.001f, "Solo plays only that track (" + str (a, 4) + ", " + str (b, 4) + ")");
    player.tracks[0].soloed = false;

    // Export equals what is heard
    player.tracks[1].gainDb = -6;
    player.gainDb = -2;
    player.seek (0);
    player.play();
    play (p, block); // the new levels arrive over one block
    player.seek (0);
    Signal heardR;
    const auto heard = play (p, (int) sr, nullptr, &heardR);
    juce::String error = "pending";
    player.exportMix (t.folder.getChildFile ("mix.wav"), [&] (juce::String e) { error = e; });
    pumpUntil ([&] { return error != "pending"; });
    const auto mix = readWav (t.folder.getChildFile ("mix.wav"));
    check (error.isEmpty() && mix.bits == 24 && mix.l.size() == heard.size()
           && maxDifference (mix.l, heard) < 1e-6 && maxDifference (mix.r, heardR) < 1e-6,
           "Exported mix equals what was heard (" + str (maxDifference (mix.l, heard), 8) + ")");
    player.tracks[1].gainDb = 0;
    player.gainDb = 0;

    check (player.overview (100).size() == 100 && player.overview (100)[10] > 0.5f, "Overview for drawing");
    juce::String bad = "pending";
    player.load ({ t.folder.getChildFile ("missing.wav") }, [&] (juce::String e) { bad = e; });
    pumpUntil ([&] { return bad != "pending"; });
    check (bad.isNotEmpty() && player.numTracks() == 2, "A file that can't be opened gives an error and keeps the song (" + bad + ")");
    player.unload();
    check (! player.isLoaded() && play (p, block)[0] == 0, "Unloaded");
}

/** A made-up song: drums, a bass and plucked chords with overtones, four chords to a round. */
Signal madeUpSong (double bpm, int tonic, bool minor, double cents, double seconds, bool withDrums = true)
{
    Signal x ((size_t) (seconds * sr), 0.0f);
    juce::Random random (11);
    const auto beat = 60 * sr / bpm;
    const auto note = [&] (double at, double midi, float gain, double length)
    {
        const auto hz = 440 * std::pow (2.0, (midi - 69 + cents / 100) / 12);
        for (size_t i = 0; i < (size_t) length && (size_t) at + i < x.size(); ++i)
            for (int h = 1; h <= 5; ++h)
                x[(size_t) at + i] += gain / (float) (h * h) * (float) (std::exp (-3.0 * (double) i / sr) * std::sin (juce::MathConstants<double>::twoPi * hz * h * (double) i / sr));
    };
    constexpr int majorRound[] { 0, 7, 9, 5 }, minorRound[] { 0, 8, 5, 7 }; // I V vi IV; i VI iv v
    constexpr bool majorMinor[] { false, false, true, false }, minorMinor[] { true, false, true, true };
    for (int b = 0; b * beat < (double) x.size(); ++b)
    {
        const auto chord = b / 4 % 4;
        const auto root = tonic + (minor ? minorRound : majorRound)[chord];
        const auto third = (minor ? minorMinor : majorMinor)[chord] ? 3 : 4;
        note (b * beat, 36 + root % 12, 0.25f, beat);
        if (b % 2 == 0)
            for (auto n : { 0, third, 7 })
                note (b * beat, 60 + (root + n) % 12, 0.08f, beat * 2);
        if (withDrums)
            for (int half = 0; half < 2; ++half)
                for (size_t i = 0, at = (size_t) ((b + half * 0.5) * beat); i < 6000 && at + i < x.size(); ++i)
                {
                    const auto t = (double) i / sr;
                    if (half == 0 && b % 2 == 0)
                        x[at + i] += 0.5f * (float) (std::exp (-25 * t) * std::sin (juce::MathConstants<double>::twoPi * (50 * t + 4 * (1 - std::exp (-30 * t)))));
                    x[at + i] += (half == 0 && b % 2 == 1 ? 0.2f : 0.05f) * (random.nextFloat() * 2 - 1) * (float) std::exp (-(half == 0 && b % 2 == 1 ? 25 : 80) * t);
                }
    }
    return x;
}

void testAnalysis (TempFolder& t)
{
    std::atomic<float> bpm { 120 };
    Practice p (bpm);
    p.prepare ({ sr, block });
    auto& player = p.player;
    const auto open = [&] (const Signal& x)
    {
        const auto f = t.folder.getChildFile ("song.wav");
        player.unload();
        writeWav (f, x, x);
        loadSong (player, { f });
        return pumpUntil ([&] { return ! player.isAnalysing(); });
    };
    struct Case { double bpm; int tonic; bool minor; double cents; };
    int tempos = 0, keys = 0, n = 0;
    juce::StringArray misses;
    for (const auto& c : { Case { 72, 9, true, 0 }, { 84.5, 7, false, 0 }, { 96, 4, true, 20 }, { 100, 0, false, -30 }, { 120, 2, false, 0 }, { 128, 6, true, 0 }, { 133.3, 10, false, 35 }, { 150, 1, true, 0 } })
    {
        ++n;
        open (madeUpSong (c.bpm, c.tonic, c.minor, c.cents, 40));
        const auto& a = player.analysis();
        const auto wanted = str (c.bpm) + " " + SongAnalysis::keyName (c.tonic, c.minor);
        const auto good = std::abs (a.bpm - c.bpm) < 0.1, key = a.tonic == c.tonic && a.minor == c.minor;
        tempos += good;
        keys += key;
        if (! good || ! key)
            misses.add (wanted + " -> " + str (a.bpm, 2) + " " + SongAnalysis::keyName (a.tonic, a.minor));
    }
    check (tempos == n, "Tempo of " + juce::String (tempos) + " of " + juce::String (n) + " made-up songs within 0.1 BPM " + misses.joinIntoString ("; "));
    check (keys == n, "Key of " + juce::String (keys) + " of " + juce::String (n) + " made-up songs, also when tuned off concert pitch " + misses.joinIntoString ("; "));

    open (madeUpSong (110, 9, true, 0, 30));
    check (player.analysis().heard (1, 0) == juce::String (juce::CharPointer_UTF8 ("110 BPM \xc2\xb7 Am")) && player.analysis().heard (0.5f, 3) == juce::String (juce::CharPointer_UTF8 ("55 BPM \xc2\xb7 Cm")),
           "What is shown follows speed and transposition (" + player.analysis().heard (0.5f, 3) + ")");
    player.countBeats (2);
    checkNear (player.analysis().bpm, 220, 0.2, "... and can be counted at double");
    open (Signal ((size_t) sr * 10, 0.0f));
    check (player.analysis().bpm == 0 && player.analysis().tonic < 0, "Silence has neither");
    open (noise ((int) sr * 20, 0.3f, 9));
    check (player.analysis().bpm == 0, "Noise has no tempo (" + str (player.analysis().bpm) + ")");
    open (sine (220, sr, (int) sr, 0.3f));
    check (player.analysis().bpm == 0, "A second of sound is too short for a tempo");

    // Drums in a file of their own don't disturb the key; unloading while it works is safe
    const auto f = t.folder.getChildFile ("long.wav");
    const auto song = madeUpSong (90, 5, false, 0, 180);
    writeWav (f, song, song);
    player.unload();
    loadSong (player, { f });
    const auto began = juce::Time::getMillisecondCounterHiRes();
    pumpUntil ([&] { return ! player.isAnalysing(); });
    check (player.analysis().tonic == 5, "Three minutes analysed in " + str ((juce::Time::getMillisecondCounterHiRes() - began) / 1000) + " s");
    loadSong (player, { f });
    player.unload();
    check (! player.isAnalysing() && player.analysis().tonic < 0, "Unloading forgets what was found");
}

void testLooper()
{
    std::atomic<float> bpm { 120 };
    Practice p (bpm);
    p.prepare ({ sr, block });
    auto& looper = p.looper;
    const auto a = noise ((int) sr, 0.3f, 7), b = noise ((int) sr, 0.3f, 8);
    const Signal silence ((size_t) sr);

    looper.press();
    const auto whileRecording = play (p, (int) sr, &a);
    check (looper.state() == Looper::State::recording && whileRecording == a, "Recording: only the guitar is heard");
    looper.press();
    const auto first = play (p, (int) sr, &silence);
    check (looper.state() == Looper::State::playing && maxDifference (first, a) == 0, "Plays back what was recorded");
    checkNear (looper.length(), 1, 1e-9, "Loop length");

    looper.press();
    play (p, (int) sr, &b);
    looper.press();
    auto both = a;
    for (size_t i = 0; i < both.size(); ++i)
        both[i] += b[i];
    const auto dubbed = play (p, (int) sr, &silence);
    check (looper.state() == Looper::State::playing && maxDifference (dubbed, both) < 1e-6, "Overdub adds to the loop");
    check (looper.canUndo(), "The overdub can be undone");
    looper.undo();
    const auto undone = play (p, (int) sr, &silence);
    check (maxDifference (undone, a) < 1e-6 && ! looper.canUndo(), "Undo takes the last overdub out (" + str (maxDifference (undone, a), 8) + ")");

    looper.stop();
    check (play (p, block, &silence)[0] == 0 && looper.state() == Looper::State::stopped, "Stop");
    looper.press();
    check (maxDifference (play (p, 4800, &silence), Signal (a.begin(), a.begin() + 4800)) < 1e-6, "Playing again starts at the top");
    looper.clear();
    play (p, block, &silence);
    check (looper.state() == Looper::State::empty && looper.length() == 0, "Clear");

    // With the drums on, the first take becomes whole bars (2 s at 120 bpm in 4/4).
    p.rhythm.gainDb = -100;
    p.rhythm.start();
    for (auto [seconds, bars] : { std::pair { 2.3, 1 }, { 3.1, 2 }, { 0.4, 1 } })
    {
        looper.press();
        play (p, (int) (seconds * sr), &a);
        looper.press();
        play (p, block, &silence);
        checkNear (looper.length(), 2.0 * bars, 1e-9, "A take of " + str (seconds) + " s becomes " + juce::String (bars) + " bar(s)");
        looper.clear();
        play (p, block, &silence);
    }
    p.rhythm.stop();
}

void testRecorder (TempFolder& t)
{
    Engine e;
    e.start ({ sr, block });
    auto& p = e.practice;

    // The backing: a pulse every 0.25 s. The guitarist hears it 100 samples late (the device) and plays it back.
    constexpr int latency = 100;
    Signal pulses ((size_t) sr * 2);
    for (size_t i = (size_t) sr / 10; i < pulses.size(); i += (size_t) sr / 4)
        pulses[i] = 0.5f;
    writeWav (t.folder.getChildFile ("pulses.wav"), pulses, pulses);
    loadSong (p.player, { t.folder.getChildFile ("pulses.wav") });

    juce::String error;
    const auto take = t.folder.getChildFile ("take");
    check (p.recorder.start (take, latency, 0, error) && p.recorder.isRecording(), "Recording starts " + error);
    p.player.play();
    Signal in (pulses.size()), l (pulses.size()), r (pulses.size());
    for (size_t i = latency; i < in.size(); ++i)
        in[i] = pulses[i - latency];
    for (size_t pos = 0; pos < in.size(); pos += block)
    {
        const float* i[] { in.data() + pos };
        float* o[] { l.data() + pos, r.data() + pos };
        e.process (i, 1, o, 2, block);
    }
    checkNear (p.recorder.seconds(), 2, 0.01, "Seconds recorded");
    juce::String done = "pending";
    p.recorder.stop ([&] (juce::String err) { done = err; });
    check (pumpUntil ([&] { return done != "pending"; }) && done.isEmpty() && ! p.recorder.isRecording(), "Stops and writes the mix " + done);

    const auto guitar = readWav (take.getChildFile ("Guitar.wav")), di = readWav (take.getChildFile ("DI.wav")),
               backing = readWav (take.getChildFile ("Backing.wav")), mix = readWav (take.getChildFile ("Mix.wav"));
    check (guitar.bits == 24 && di.bits == 24 && backing.bits == 24 && mix.bits == 24, "Four files, 24 bit");
    const auto g = onsets (guitar.l), d = onsets (di.l), bk = onsets (backing.l);
    check (! g.empty() && ! bk.empty() && g[0] == bk[0] && g[1] == bk[1] && d[0] == bk[0],
           "The guitar and DI line up with the backing after the shift (" + list (g, 2) + " / " + list (d, 2) + " / " + list (bk, 2) + ")");
    check (mix.l.size() == backing.l.size() && std::abs (mix.l[(size_t) bk[0]] - (guitar.l[(size_t) g[0]] + backing.l[(size_t) bk[0]])) < 1e-5, "Mix.wav is guitar plus backing");

    // Without a backing there is no Backing.wav
    const auto dry = t.folder.getChildFile ("dry");
    p.player.unload();
    check (p.recorder.start (dry, 0, 0, error), "Starts again");
    run (e, noise (4800, 0.1f), block);
    done = "pending";
    p.recorder.stop ([&] (juce::String err) { done = err; });
    pumpUntil ([&] { return done != "pending"; });
    check (dry.getChildFile ("Guitar.wav").existsAsFile() && dry.getChildFile ("Mix.wav").existsAsFile() && ! dry.getChildFile ("Backing.wav").exists(),
           "Nothing played along: no Backing.wav");

    // The device changes its rate mid-take: the files end there, at the rate they were written at
    const auto cut = t.folder.getChildFile ("cut");
    check (p.recorder.start (cut, 0, 0, error), "Starts once more");
    run (e, noise (4800, 0.1f), block);
    e.start ({ 44100, block });
    run (e, noise (4800, 0.1f), block);
    check (p.recorder.interrupted() && p.recorder.isRecording(), "A new sample rate interrupts the take");
    done = "pending";
    p.recorder.stop ([&] (juce::String err) { done = err; });
    pumpUntil ([&] { return done != "pending"; });
    const auto cutTake = readWav (cut.getChildFile ("Guitar.wav"));
    check (done.isNotEmpty() && cutTake.l.size() == 4800 && ! p.recorder.interrupted(), "... and ends with what came before, and says so: " + done);
    e.start ({ sr, block });

    const auto blocker = t.folder.getChildFile ("blocker");
    blocker.replaceWithText ("a file, not a folder");
    error.clear();
    check (! p.recorder.start (blocker.getChildFile ("take"), 0, 0, error) && error.isNotEmpty() && ! p.recorder.isRecording(),
           "A folder that can't be made gives an error: " + error);
    e.stop();
}

void testOffAndAllocations (TempFolder& t)
{
    // Used and put away again, the practice tools leave the sound exactly as it was.
    Engine plain, used;
    plain.start ({ sr, block });
    used.start ({ sr, block });
    used.practice.rhythm.start();
    used.practice.looper.press();
    run (used, noise (48000, 0.2f), block);
    used.practice.rhythm.stop();
    used.practice.looper.clear();
    run (used, Signal ((size_t) sr * 2), block);
    run (plain, Signal ((size_t) sr * 3), block);
    const auto in = noise (48000, 0.5f, 9);
    const auto a = run (plain, in, block), b = run (used, in, block);
    check (a == b && a == in, "Everything off: the output is the input, bit for bit");

    Engine e;
    e.start ({ sr, block });
    auto& p = e.practice;
    const auto tone = sine (220, sr, (int) sr * 4, 0.3f);
    writeWav (t.folder.getChildFile ("alloc.wav"), tone, tone);
    loadSong (p.player, { t.folder.getChildFile ("alloc.wav") });
    p.player.speed = 0.7f;
    p.player.semitones = 2;
    p.player.play();
    p.rhythm.setPattern (builtIn ("rock"));
    p.rhythm.start (1);
    p.looper.press();
    juce::String error;
    p.recorder.start (t.folder.getChildFile ("alloc take"), 256, 0, error);
    const auto guitar = noise (block, 0.2f);
    std::vector<float> l (block), r (block);
    const float* i[] { guitar.data() };
    float* o[] { l.data(), r.data() };
    trackedAllocations = 0;
    for (int k = 0; k < (int) (3 * sr) / block; ++k)
    {
        if (k % 750 == 0)
            p.looper.press(); // record, play, overdub, play...
        trackAllocations = true;
        e.process (i, 1, o, 2, block);
        trackAllocations = false;
    }
    check (trackedAllocations == 0, "No new/delete on the audio thread with drums, slowed and transposed backing, looper and recorder ("
                                    + juce::String (trackedAllocations.load()) + ")");
    check (! p.recorder.failed() && p.looper.state() != Looper::State::empty, "All of them ran");
    juce::String done = "pending";
    p.recorder.stop ([&] (juce::String err) { done = err; });
    pumpUntil ([&] { return done != "pending"; });
    e.stop();
}

void testStretchCost (TempFolder& t)
{
    std::atomic<float> bpm { 120 };
    Practice p (bpm);
    p.prepare ({ sr, block });
    const auto song = noise ((int) sr * 4, 0.3f, 11);
    writeWav (t.folder.getChildFile ("cost.wav"), song, song);
    loadSong (p.player, { t.folder.getChildFile ("cost.wav") });
    p.player.setLoop (0, 4);
    p.player.speed = 0.7f;
    p.player.semitones = 2;
    p.player.play();
    std::vector<float> l (block), r (block);
    play (p, (int) sr); // warm up
    double total = 0, worst = 0;
    const auto blocks = (int) (10 * sr) / block;
    for (int k = 0; k < blocks; ++k)
    {
        const auto t0 = std::chrono::steady_clock::now();
        p.process (l.data(), r.data(), nullptr, block);
        const auto us = std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - t0).count();
        total += us;
        worst = juce::jmax (worst, us);
    }
    const auto budget = 1e6 * block / sr;
    std::cout << "  info  stretcher at 0.7x, +2 st, 64-sample blocks: mean " << str (total / blocks, 1) << " us, worst " << str (worst, 1)
              << " us of " << str (budget, 0) << " us (" << str (100 * total / blocks / budget, 1) << "% of one core)" << std::endl;
    check (total / blocks < 0.5 * budget, "The stretcher keeps well within real time");
}

void testState()
{
    std::atomic<float> bpm { 120 };
    Practice a (bpm), b (bpm);
    auto rock = builtIn ("rock");
    a.rhythm.setPattern (rock);
    a.rhythm.setHit (Drum::tom, 15, 2);
    a.rhythm.setTrainer (true, 3, 2, 150);
    a.rhythm.gainDb = -4;
    a.player.speed = 0.7f;
    a.player.semitones = -3;
    a.player.gainDb = -1;
    a.looper.gainDb = 2;
    const auto tree = a.toTree();
    b.fromTree (juce::ValueTree::fromXml (*tree.createXml()));
    check (b.toTree().isEquivalentTo (tree), "Practice settings survive a round trip");
    check (b.rhythm.pattern().hits[(size_t) Drum::tom][15] == 2 && b.rhythm.pattern().id == "rock" && b.rhythm.trainer().targetBpm == 150, "Edited hits and trainer are kept");

    juce::ValueTree junk ("PRACTICE");
    junk.setProperty ("speed", 99, nullptr);
    junk.setProperty ("semitones", "nonsense", nullptr);
    junk.setProperty ("trainerEvery", -5, nullptr);
    juce::ValueTree pattern ("PATTERN");
    pattern.setProperty ("steps", 1000, nullptr);
    pattern.setProperty ("stepsPerBeat", 0, nullptr);
    pattern.setProperty ("swing", -3, nullptr);
    pattern.setProperty ("kick", "39x" + juce::String::repeatedString ("3", 100), nullptr);
    junk.appendChild (pattern, nullptr);
    Practice c (bpm);
    c.fromTree (junk);
    const auto q = c.rhythm.pattern();
    check (c.player.speed == 1.5f && c.player.semitones == 0 && c.rhythm.trainer().everyBars == 1, "Values out of range are clamped");
    check (q.steps == Pattern::maxSteps && q.stepsPerBeat == 1 && q.swing == 0 && q.hits[0][0] == 3 && q.hits[0][1] == 0 && q.hits[0][2] == 0 && q.hits[0][31] == 3,
           "A broken pattern is made safe");
    c.fromTree (juce::ValueTree ("SOMETHING"));
    check (c.player.speed == 1.5f, "A tree of another kind is ignored");
}

/** The guitar lanes: takes lie where they were played, beside the song and without it. */
void testTakes (TempFolder& t)
{
    std::atomic<float> bpm { 120 };
    Practice p (bpm);
    p.prepare ({ sr, block });
    const auto silence = Signal ((size_t) sr * 2, 0.0f);
    const auto guitar = quantised (noise (24000, 0.3f)), second = quantised (noise (24000, 0.2f));
    writeWav (t.folder.getChildFile ("quiet.wav"), silence, silence);
    loadSong (p.player, { t.folder.getChildFile ("quiet.wav") });

    int takes = 0;
    const auto record = [&] (int lane, double from, const Signal& played)
    {
        juce::String error, done = "pending";
        const auto speed = p.player.pace();
        p.player.pause();
        p.player.seek (from);
        play (p, block);
        p.player.beginTake (lane);
        play (p, block * 5); // the recorder's files take a moment to open
        const auto folder = t.folder.getChildFile ("lane take " + juce::String (++takes));
        p.recorder.start (folder, 0, 0, error);
        const auto heard = play (p, (int) played.size(), &played);
        p.player.endTake();
        p.recorder.stop ([&] (juce::String e) { done = e; });
        pumpUntil ([&] { return done != "pending"; });
        const auto start = p.takeStart.load();
        done = "pending";
        p.player.loadTake (lane, folder.getChildFile ("Guitar.wav"), start, speed, [&] (juce::String e) { done = e; });
        check (pumpUntil ([&] { return done != "pending"; }) && error.isEmpty() && done.isEmpty(), "A take goes to guitar lane " + juce::String (lane + 1) + " " + error + done);
        return heard;
    };
    const auto after = [&] (double seconds, int n) { p.player.pause(); p.player.seek (seconds); play (p, block); p.player.play(); return play (p, n); };
    const auto expect = [] (const Signal& x, size_t at, size_t n) { Signal y (n); for (size_t i = 0; i < n; ++i) y[i] = at + i < x.size() ? x[at + i] : 0.0f; return y; };

    record (0, 0.5, guitar);
    const auto first = p.player.take (0);
    checkNear (first->start, 0.5 + 5.0 * block / sr, 1e-9, "The take starts where the song was at its first sample");
    checkNear (first->length, 0.5, 1e-9, "... and is as long as what was played");
    const auto at = (size_t) juce::roundToInt (first->start * sr);
    auto all = after (0, (int) at + 24000);
    check (maxDifference (Signal (all.begin() + (long long) at, all.end()), guitar) < 1e-6 && maxDifference (Signal (all.begin(), all.begin() + (long long) at), Signal (at, 0.0f)) == 0,
           "It plays back in the same place, sample for sample");

    // A second guitar: the first is heard while it is recorded; the lane being recorded is not
    const auto heard = record (1, first->start - 5.0 * block / sr, second);
    Signal both (second.size());
    for (size_t i = 0; i < both.size(); ++i)
        both[i] = guitar[i] + second[i];
    check (maxDifference (heard, both) < 1e-6, "Recording the second guitar, the first plays along");
    {
        const auto x = after (first->start, 24000);
        size_t bad = 0;
        while (bad < x.size() && std::abs (x[bad] - both[bad]) < 1e-6)
            ++bad;
        check (bad == x.size(), "Both play back together (first difference at " + juce::String ((int) bad) + ": " + (bad < x.size() ? str (x[bad], 6) + " / " + str (guitar[bad], 6) + " + " + str (second[bad], 6) : juce::String()) + ", lanes at " + str (first->start * sr, 3) + " and " + str (p.player.take (1)->start * sr, 3) + ")");
    }
    check (maxDifference (record (1, first->start - 5.0 * block / sr, second), both) < 1e-6, "Recording over a lane silences its old take");
    p.player.guitars[0].muted = true;
    check (maxDifference (after (first->start, 24000), second) < 1e-6, "Each lane mutes");
    p.player.guitars[0].muted = false;

    juce::String error = "pending";
    const auto file = t.folder.getChildFile ("part.wav");
    p.player.exportTimeline (file, first->start + 0.1, first->start + 0.3, [&] (juce::String e) { error = e; });
    check (pumpUntil ([&] { return error != "pending"; }) && error.isEmpty(), "Exports a part " + error);
    const auto part = readWav (file);
    check (part.bits == 24 && part.l.size() == 9600 && maxDifference (part.l, expect (both, 4800, 9600)) < 1e-5, "... which is what is heard there");

    // The loop is for playing: a take goes straight on
    p.player.setLoop (0.2, 0.4);
    record (0, 0.3, guitar);
    checkNear (p.player.take (0)->length, 0.5, 1e-9, "The loop rests while recording");
    check (p.player.position() > 0.7, "... and the song went on past it (" + str (p.player.position(), 2) + ")");
    p.player.clearLoop();

    // At another speed a take is heard only at that speed, and takes as much of the song as it did
    p.player.clearTake (1);
    p.player.speed = 0.5f;
    record (0, 0.5, guitar);
    checkNear (p.player.take (0)->length, 0.25, 1e-6, "At half speed half a second covers a quarter of the song");
    const auto slow = after (p.player.take (0)->start, 24000);
    auto best = 1e9f;
    for (int lag = -block; lag <= block; ++lag) // the song moves in whole frames, so give or take a few
    {
        float worst = 0;
        for (int i = 2000; i < 20000; ++i)
            worst = juce::jmax (worst, std::abs (slow[(size_t) i] - guitar[(size_t) (i + lag)]));
        best = juce::jmin (best, worst);
    }
    check (best < 1e-4f, "... plays back there as it was played (" + str (best, 6) + ")");
    p.player.speed = 1;
    const auto normal = after (0.4, 24000);
    check (*std::max_element (normal.begin(), normal.end()) < 1e-6f, "... and is silent at another");

    // Without a song
    p.player.unload();
    p.player.clearTake (0);
    check (p.player.totalLength() == 0 && ! p.player.take (0), "Lanes clear");
    record (0, 0, guitar);
    const auto alone = p.player.take (0)->start;
    check (maxDifference (after (alone, 24000), guitar) < 1e-6, "A take needs no song");
    play (p, 4800);
    check (! p.player.isPlaying() && p.player.position() == 0, "... and ends by itself");

    // Another sample rate: read again, in the same place
    p.prepare ({ 44100, block });
    check (pumpUntil ([&] { p.player.seek (0); p.player.play(); return *std::max_element (guitar.begin(), guitar.end()) > 0 && [&] { const auto x = play (p, 22050); return *std::max_element (x.begin(), x.end()) > 0.1f; }(); }), "A new sample rate brings the take back");
    checkNear (p.player.take (0)->length, 0.5, 0.001, "... with its length");
}
}

void testPractice()
{
    TempFolder t;
    testRhythm();
    testPlayer (t);
    testAnalysis (t);
    testLooper();
    testRecorder (t);
    testTakes (t);
    testOffAndAllocations (t);
    testStretchCost (t);
    testState();
}
