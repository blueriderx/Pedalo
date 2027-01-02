// Metronome, drum machine, backing tracks, looper and recorder.
#include "Harness.h"
#include "session/Session.h" // before windows.h, whose macros it trips over
#include "Platform.h"
#include "engine/Engine.h"
#include "engine/PitchDetector.h"
#include "practice/JamTracks.h"
#include "practice/SongBook.h"
#include <PedaloData.h>
#include <chrono>
#include <set>
#include <thread>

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

void testLooperMore()
{
    std::atomic<float> bpm { 120 };
    Practice p (bpm);
    p.prepare ({ sr, block });
    auto& looper = p.looper;
    const auto a = noise ((int) sr, 0.3f, 7), b = noise ((int) sr, 0.3f, 8);
    const Signal silence ((size_t) sr);
    check (! looper.canCopy() && looper.overview (10).size() <= 10, "An empty looper has nothing to copy");
    looper.press();
    play (p, (int) sr, &a);
    looper.press();
    play (p, (int) sr, &silence);
    looper.press();
    play (p, (int) sr, &b);
    looper.press();
    auto both = a;
    for (size_t i = 0; i < both.size(); ++i)
        both[i] += b[i];
    play (p, (int) sr, &silence);
    check (looper.layers() == 2 && looper.canUndo() && ! looper.canRedo(), "Looper: two layers after an overdub");
    looper.undo();
    play (p, (int) sr, &silence);
    check (looper.layers() == 1 && looper.canRedo() && maxDifference (play (p, (int) sr, &silence), a) < 1e-6, "Looper: one after Undo");
    looper.redo();
    play (p, (int) sr, &silence);
    check (looper.layers() == 2 && looper.canUndo() && ! looper.canRedo() && maxDifference (play (p, (int) sr, &silence), both) < 1e-6, "Looper: Redo puts the overdub back in");
    for (int k = 0; k < 20; ++k)
    {
        k % 2 == 0 ? looper.undo() : looper.redo();
        play (p, 64 * (1 + k % 3), &silence); // before the last one is worked off
    }
    const auto at = (int) std::llround (looper.position() * sr);
    play (p, (int) sr * 2 - at, &silence); // to the start of the loop
    check (at > 0 && maxDifference (play (p, (int) sr, &silence), both) < 1e-5, "Looper: undone and redone in a hurry, it is the same loop");
    check (looper.canCopy(), "Looper: the loop can be copied while it plays");
    const auto copy = looper.copy();
    auto off = 0.0f;
    for (int i = 0; i < copy.getNumSamples(); ++i)
        off = juce::jmax (off, std::abs (copy.getSample (0, i) - both[(size_t) i]));
    check (copy.getNumSamples() == (int) sr && off < 1e-5f, "Looper: ... and the copy is the loop");
    const auto peaks = looper.overview (50);
    check (peaks.size() == 50 && *std::max_element (peaks.begin(), peaks.end()) > 0.25f, "Looper: its peaks can be drawn");
    looper.clear();
    play (p, block, &silence);

    // Waiting for the first note
    looper.autoStart = true;
    looper.thresholdDb = -40;
    looper.press();
    play (p, (int) sr, &silence);
    check (looper.state() == Looper::State::armed, "Looper: armed, it waits");
    auto quiet = noise (4800, 0.001f, 3);
    play (p, 4800, &quiet);
    check (looper.state() == Looper::State::armed, "Looper: ... through noise");
    Signal late ((size_t) sr);
    std::copy (a.begin(), a.begin() + 24000, late.begin() + 24000);
    play (p, (int) sr, &late);
    check (looper.state() == Looper::State::recording, "Looper: ... and records from the first note");
    looper.press();
    play (p, block, &silence);
    checkNear (looper.length(), 0.5, 0.02, "Looper: the wait is not in the loop (s)");
    looper.clear();
    play (p, block, &silence);
    looper.press();
    play (p, block, &silence);
    looper.press(); // without waiting any longer
    play (p, block, &silence);
    check (looper.state() == Looper::State::recording, "Looper: a second press starts at once");
    looper.clear();
    play (p, block, &silence);
    looper.press();
    play (p, block, &silence);
    looper.stop();
    play (p, block, &silence);
    check (looper.state() == Looper::State::empty, "Looper: Stop ends the wait");
}

void testJamTracks (TempFolder& t)
{
    const auto file = t.folder.getChildFile ("jamtracks.xml");
    JamTracks jam (file);
    check (jam.tracks.empty() && jam.matching ({}).empty(), "Jam tracks: the app brings none of its own");
    const auto idOf = [] (int i) { return "testVideo" + juce::String (i).paddedLeft ('0', 2); };
    for (int i = 0; i < 48; ++i)
        jam.add ({ idOf (47 - i), (i % 3 == 0 ? "Slow jam " : "Groove ") + juce::String (i), "Channel " + juce::String (i % 5), i % 4 == 0 ? "Am" : i % 4 == 1 ? "Bb" : i % 4 == 2 ? "D dorian" : "", i % 6 == 0 ? 0 : 50 + i * 3, { i % 3 == 0 ? 0 : 9 + i % 3 } });
    check (jam.tracks.size() == 48 && jam.tracks[0].id == idOf (0), "Jam tracks: the newest is in front");

    JamTracks::Filter f;
    const auto all = jam.matching (f).size();
    auto agree = all == jam.tracks.size();
    for (int facet = 0; facet < JamTracks::numFacets; ++facet)
    {
        const auto options = jam.options (f, (JamTracks::Facet) facet);
        agree = agree && options.size() > 1;
        for (size_t i = 0; i < juce::jmin ((size_t) 12, options.size()); ++i)
        {
            auto g = f;
            g.chosen[(size_t) facet] = options[i].value;
            agree = agree && (int) jam.matching (g).size() == options[i].count && options[i].count > 0;
        }
    }
    check (agree, "Jam tracks: every choice leaves as many as it says");
    f.search = "  MINOR  blues slow ";
    const auto one = jam.matching (f);
    f.search = "slow blues minor";
    check (! one.empty() && one == jam.matching (f), "Jam tracks: words are found in any order (" + juce::String (one.size()) + ")");

    jam.toggleFavourite (jam.tracks[5].id);
    jam.toggleFavourite (jam.tracks[9].id);
    jam.toggleFavourite (jam.tracks[5].id);
    for (int i = 0; i < 40; ++i)
        jam.noteRecent (jam.tracks[(size_t) i].id);
    jam.noteRecent (jam.tracks[20].id);
    jam.volume = 40;
    jam.scale = music::dorian;
    jam.instrument = 2;
    jam.tuning = 1;
    jam.save();
    {
        JamTracks again (file);
        check (again.matching ({ JamTracks::View::favourites }) == std::vector<int> { 9 } && again.matching ({ JamTracks::View::recent }).size() == 30 && again.matching ({ JamTracks::View::recent })[0] == 20
                   && again.volume == 40 && again.scale == music::dorian && again.instrument == 2 && again.tuning == 1, "Jam tracks: stars, recent ones and choices are kept");
    }
    file.replaceWithText ("<JAMTRACKS favourites=\"../../x testVideo01 javascript:\" scale=\"99\" root=\"-4\" instrument=\"7\" tuning=\"88\" volume=\"900\"><TRACK id=\"testVideo01\" name=\"ok\"/><TRACK id=\"&quot;&gt;&lt;script&gt;\" name=\"x\"/><TRACK id=\"testVideo02\"/></JAMTRACKS>");
    JamTracks odd (file);
    check (odd.tracks.size() == 1 && odd.matching ({ JamTracks::View::favourites }).size() == 1 && odd.scale < (int) music::scales().size() && odd.root == 0 && odd.volume == 100 && odd.tuning < (int) music::instruments()[(size_t) odd.instrument].tunings.size(), "Jam tracks: a damaged file does no harm");
    // The player's own
    {
        for (auto* link : { "https://www.youtube.com/watch?v=abcDEF_-123", "youtu.be/abcDEF_-123?si=x", "https://m.youtube.com/watch?app=desktop&v=abcDEF_-123&t=30s", "https://www.youtube.com/shorts/abcDEF_-123",
                            "look: https://youtube.com/embed/abcDEF_-123", "  abcDEF_-123 ", "https://music.youtube.com/watch?v=abcDEF_-123" })
            check (JamTracks::videoIdIn (link) == "abcDEF_-123", juce::String ("Own jam tracks: the video in ") + link);
        for (auto* link : { "", "hello", "https://example.com/watch?v=abcDEF_-123", "https://notyoutube.com/watch?v=abcDEF_-123", "https://youtu.be/abcDEF_-1234", "https://www.youtube.com/playlist?list=abcDEF_-123", "abc DEF_-123" })
            check (JamTracks::videoIdIn (link).isEmpty(), juce::String ("Own jam tracks: no video in \"") + link + "\"");
        using Kind = JamTrack::Kind;
        struct Link { const char* text; Kind kind; };
        for (auto& x : { Link { "https://vimeo.com/76979871", Kind::vimeo }, { "https://vimeo.com/channels/staffpicks/76979871?x=1", Kind::vimeo }, { "https://player.vimeo.com/video/76979871?h=abc123", Kind::vimeo }, { "https://vimeo.com/about", Kind::stream },
                         { "https://soundcloud.com/someone/a-jam", Kind::soundcloud }, { "HTTPS://example.com/a%20jam.mp3?token=1&b=2", Kind::stream }, { "http://radio.example.com:8000/live", Kind::stream }, { "https://notsoundcloud.com/a/b", Kind::stream } })
        {
            const auto id = JamTracks::idIn (x.text);
            check (id.isNotEmpty() && JamTracks::isId (id) && JamTrack::kindOf (id) == x.kind, juce::String ("Own jam tracks: takes ") + x.text);
        }
        for (auto* text : { "", "hello", "example.com/a.mp3", "ftp://example.com/a.mp3", "https://", "https:///x.mp3", "javascript:alert(1)", "https://a.com/\"><script>", "https://a.com/a b.mp3", "file:///C:/Windows/win.ini", "https://www.youtube.com/playlist?list=abcDEF_-123", "data:text/html,x" })
            check (JamTracks::idIn (text).isEmpty(), juce::String ("Own jam tracks: not \"") + text + "\"");
        {
            auto good = true;
            for (auto* name : { u8"블루스 잼 #1 (A+B) 100%.mp3", u8"a & b's; x=1.flac", u8"100%25 jam.wav" })
            {
                const auto f = t.folder.getChildFile (juce::String (name));
                f.replaceWithText ("x");
                const auto id = JamTracks::idIn ("\"" + f.getFullPathName() + "\""); // quoted, as Explorer copies it
                JamTrack track;
                track.id = id;
                good = good && JamTracks::isId (id) && track.kind() == Kind::file && track.file() == f && JamTracks::nameFrom (id) == f.getFileNameWithoutExtension();
            }
            check (good, "Own jam tracks: files with any name are found again");
            const auto text = t.folder.getChildFile ("notes.txt");
            text.replaceWithText ("x");
            check (JamTracks::idIn (text.getFullPathName()).isEmpty() && JamTracks::idIn (t.folder.getChildFile ("gone.mp3").getFullPathName()).isEmpty(), "Own jam tracks: no other files, and none that isn't there");
            const auto list = t.folder.getChildFile ("mixed.xml");
            const auto id = JamTracks::idOf (t.folder.getChildFile (juce::String (u8"블루스 잼 #1 (A+B) 100%.mp3")));
            {
                JamTracks mixed (list);
                mixed.add ({ id, "File", {}, "Am", 0, {} });
                mixed.add ({ "http://radio.example.com:8000/live", "Radio", {}, {}, 0, {} });
                mixed.toggleFavourite (id);
                mixed.noteRecent ("http://radio.example.com:8000/live");
            }
            JamTracks mixed (list);
            check (mixed.tracks.size() == 2 && mixed.find (id) != nullptr && mixed.matching ({ JamTracks::View::favourites }).size() == 1 && mixed.matching ({ JamTracks::View::recent }).size() == 1, "Own jam tracks: files and streams are kept with their stars");
            check (JamTracks::titleService ("https://vimeo.com/76979871").toString (true).contains ("url=https%3A%2F%2Fvimeo.com%2F76979871") && JamTracks::titleService (id).isEmpty(), "Own jam tracks: only a site is asked for a title");
        }
        struct Title { const char* text; const char* key; int bpm; };
        for (auto& x : { Title { "Slow Blues Backing Track in A minor (60 bpm)", "Am", 60 }, { "Funk Rock Guitar Backing Track Jam in Em", "Em", 0 }, { "Bb Major Ballad 72BPM", "Bb", 72 }, { "Dorian groove - D Dorian | 110 BPM", "D dorian", 110 },
                         { "Blues in the key of G", "G", 0 }, { "C# minor Metal", "C#m", 0 }, { "F sharp minor jam", "F#m", 0 }, { "A major headache", "A", 0 }, { "Have a minor groove", "", 0 }, { "A Groove Jam 2024", "", 0 } })
        {
            const auto d = JamTracks::readTitle (x.text);
            check (d.key == x.key && d.bpm == x.bpm, juce::String ("Own jam tracks: \"") + x.text + "\" is in " + (d.key.isEmpty() ? juce::String ("no known key") : d.key) + ", " + juce::String (d.bpm) + " BPM");
        }
        check (JamTracks::readTitle ("Blues Rock Backing Track").styles == std::vector<int> { 2 } && JamTracks::readTitle ("Funk / Soul Jam").styles == (std::vector<int> { 7, 8 }), "Own jam tracks: styles from the title");

        const auto own = t.folder.getChildFile ("own.xml");
        JamTracks mine (own);
        mine.add ({ "testVideo01", "First", {}, {}, 0, {} });
        const auto before = mine.tracks.size();
        const auto korean = juce::String (u8"내 <블루스> & \"잼\"");
        check (mine.add ({ "abcDEF_-123", korean, juce::String (u8"채널"), "Bbm", 72, { 0 } }) && mine.tracks.size() == before + 1 && mine.tracks[0].id == "abcDEF_-123", "Own jam tracks: one is added");
        check (! mine.add ({ "testVideo01", "x", {}, {}, 0, {} }) && ! mine.add ({ "short", "x", {}, {}, 0, {} }) && ! mine.add ({ "abcDEF_-124", "  ", {}, {}, 0, {} }), "Own jam tracks: not one that is there, without a video or without a title");
        mine.toggleFavourite ("abcDEF_-123");
        JamTracks again (own);
        const auto* x = again.find ("abcDEF_-123");
        check (x != nullptr && x->name == korean && x->keyName() == "Bb minor" && x->bpm == 72 && x->styles == std::vector<int> { 0 } && again.channels[x->channel] == juce::String (u8"채널") && again.isFavourite (x->id), "Own jam tracks: kept with everything");
        check (again.matching ({ JamTracks::View::all, juce::String (u8"블루스") }).size() == 1 && again.matching ({ JamTracks::View::all, "bbm" }).size() == 1, "Own jam tracks: searched");
        again.change ({ "abcDEF_-123", "Changed", {}, "nonsense", 0, { 99, 1, 1 } });
        check (again.tracks.size() == before + 1 && again.find ("abcDEF_-123")->name == "Changed" && ! again.find ("abcDEF_-123")->key && again.find ("abcDEF_-123")->styles == std::vector<int> { 1 } && again.matching ({ JamTracks::View::all, "changed" }).size() == 1, "Own jam tracks: changed");
        again.remove ("abcDEF_-123");
        check (again.tracks.size() == before && ! again.isFavourite ("abcDEF_-123") && JamTracks (own).tracks.size() == before, "Own jam tracks: deleted");

        check (! again.change ({ "abcDEF_-999", "x", {}, {}, 0, {} }), "Own jam tracks: one that isn't there can't be changed");
    }

    // Scales
    const auto notes = [] (int root, int scale) { juce::StringArray n; for (auto s : music::scales()[(size_t) scale].steps) n.add (music::noteName (root + s, music::usesFlats (root, scale))); return n.joinIntoString (" "); };
    check (notes (11, music::majorPentatonic) == "B C# D# F# G#" && notes (9, music::minorPentatonic) == "A C D E G" && notes (0, music::minorPentatonic) == "C Eb F G Bb" && notes (5, music::major) == "F G A Bb C D E"
               && notes (2, music::dorian) == "D E F G A B C" && notes (10, music::mixolydian) == "Bb C D Eb F G Ab" && notes (4, music::harmonicMinor) == "E F# G A B C D#",
           "Scales: notes and their names: " + notes (11, music::majorPentatonic) + " / " + notes (0, music::minorPentatonic));
    check (music::parseKey ("Bbm")->root == 10 && music::parseKey ("F# dorian")->mode == music::Mode::dorian && ! music::parseKey ("H") && ! music::parseKey ("") && ! music::parseKey ("Cx"), "Scales: keys are read");
}

void testSongBook (TempFolder& t)
{
    const auto file = t.folder.getChildFile ("songs.xml");
    const auto song = [&t] (int i) { return juce::Array<juce::File> { t.folder.getChildFile (juce::String (u8"노래 ") + juce::String (i) + ".wav") }; };
    {
        SongBook book (file);
        for (int i = 0; i < 25; ++i)
            book.opened (song (i));
        book.addPart (song (20), { "b", 5, 9 });
        book.addPart (song (20), { "a", 1, 2 });
        book.addPart (song (20), { "backwards", 4, 3 });
        book.addPart (song (1), { "forgotten", 1, 2 });
        book.opened (song (20));
    }
    SongBook book (file);
    check (book.songs().size() == SongBook::mostSongs && book.find (song (20)) == &book.songs()[0] && book.find (song (1)) == nullptr, "Songs: the last ones are kept, newest first");
    check (book.songs()[0].parts.size() == 2 && book.songs()[0].parts[0].name == "a", "Songs: with their loops, in order");
    book.removePart (song (20), 0);
    check (SongBook (file).songs()[0].parts.size() == 1, "Songs: a loop can be deleted");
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

/** Runs the tools in blocks of `size`, adding what was heard. */
Signal playIn (Practice& p, const Signal& guitar, size_t from, size_t n, size_t size)
{
    Signal l (guitar.begin() + (std::ptrdiff_t) from, guitar.begin() + (std::ptrdiff_t) (from + n)), r = l;
    for (size_t pos = 0; pos < n; pos += size)
        p.process (l.data() + pos, r.data() + pos, nullptr, (int) juce::jmin (size, n - pos));
    return l;
}

void testCountIn (TempFolder& t)
{
    // Every sample of this guitar is a different number, so what a take begins with tells when it began
    const auto guitar = noise ((int) sr * 14, 0.2f, 21);
    const auto beganAt = [&] (const Signal& take) -> int
    {
        for (size_t i = 0; take.size() > 64 && i + 64 < guitar.size(); ++i)
            if (std::abs (guitar[i] - take[0]) < 1e-6f && std::abs (guitar[i + 1] - take[1]) < 1e-6f && std::abs (guitar[i + 63] - take[63]) < 1e-6f)
                return (int) i;
        return -1;
    };
    const auto loopOf = [] (Practice& p)
    {
        const auto b = p.looper.copy();
        return b.getNumSamples() == 0 ? Signal() : Signal (b.getReadPointer (0), b.getReadPointer (0) + b.getNumSamples());
    };
    const auto clicksIn = [&] (const Signal& heard, size_t from)
    {
        auto x = heard;
        for (size_t i = 0; i < x.size(); ++i)
            x[i] = std::abs (x[i] - guitar[from + i]) < 1e-6f ? 0.0f : 1.0f;
        std::vector<int> starts;
        for (int i = 0, last = -9999; i < (int) x.size(); ++i)
            if (x[(size_t) i] != 0)
            {
                if (i - last > 3000)
                    starts.push_back (i);
                last = i;
            }
        return starts;
    };

    for (const size_t size : { (size_t) 64, (size_t) 441, (size_t) 1024 })
    {
        std::atomic<float> bpm { 97 };
        Practice p (bpm);
        p.prepare ({ sr, 1024 });
        p.countInBars = 2;
        p.pressLooper (97);
        check (p.isCounting (Practice::looperTake) && p.isActive() && p.looper.state() == Looper::State::empty, "Count-in: the looper waits");
        const auto heard = playIn (p, guitar, 0, (size_t) sr * 6, size);
        const auto beat = 60 * sr / 97;
        const auto clicks = clicksIn (heard, 0);
        auto exact = clicks.size() == 8;
        for (size_t k = 0; exact && k < 8; ++k)
            exact = clicks[k] == (int) std::floor ((double) k * beat + 1e-6);
        check (exact, "Count-in: two bars are eight clicks, each in its sample, in blocks of " + juce::String (size) + ": " + list (clicks, 9));
        check (! p.isCounting() && p.looper.state() == Looper::State::recording, "... then the looper records");
        p.pressLooper (97);
        playIn (p, guitar, 0, size, size);
        const auto at = beganAt (loopOf (p));
        check (at == (int) std::floor (8 * beat + 1e-6), "... from the sample of the ninth beat on, with no click in the loop: " + juce::String (at) + " of " + str (8 * beat));
    }

    // Along with a rhythm: from its bar line, on its beats, however it swings and whenever one presses
    auto right = 0, tries = 0;
    juce::StringArray wrong;
    for (const auto* id : { "click-8ths", "click", "rock" })
        for (const auto tempo : { 83.0f, 120.0f, 171.3f, 300.0f })
            for (const size_t before : { (size_t) 64, (size_t) 10048, (size_t) 31040 })
            {
                std::atomic<float> bpm { tempo };
                Practice p (bpm);
                p.prepare ({ sr, 512 });
                auto pattern = builtIn (id);
                pattern.swing = 0.7f;
                p.rhythm.setPattern (pattern);
                p.rhythm.gainDb = -60; // out of the way
                p.rhythm.start();
                p.countInBars = 1;
                playIn (p, guitar, 0, before, 64);
                p.pressLooper (55); // not this tempo: the rhythm's
                playIn (p, guitar, before, (size_t) sr * 9 - before, 448);
                p.pressLooper (55);
                playIn (p, guitar, 0, 448, 448);
                const auto bar = 60 * sr / tempo * pattern.beatsPerBar;
                const auto expected = (int) std::floor ((std::ceil ((double) before / bar) + 1) * bar + 1e-3);
                const auto at = beganAt (loopOf (p));
                ++tries;
                if (std::abs (at - expected) <= 1 && p.looper.bars() > 0)
                    ++right;
                else
                    wrong.add (juce::String (id) + " " + str (tempo) + " +" + juce::String (before) + ": " + juce::String (at) + " not " + juce::String (expected));
            }
    check (right == tries, "Count-in: with the rhythm running, takes begin on its bar line (" + juce::String (right) + " of " + juce::String (tries) + ") " + wrong.joinIntoString ("; "));

    // A take with a song, and a marked part of it
    std::atomic<float> bpm { 120 };
    Practice p (bpm);
    p.prepare ({ sr, 512 });
    Signal song ((size_t) sr * 6);
    for (size_t i = 0; i < song.size(); ++i)
        song[i] = (float) (i % 30000) / 65536.0f;
    writeWav (t.folder.getChildFile ("counted.wav"), song, song, 24);
    loadSong (p.player, { t.folder.getChildFile ("counted.wav") });
    p.countInBars = 1;
    p.player.seek (1);
    playIn (p, guitar, 0, 512, 512);
    const auto folder = t.folder.getChildFile ("counted take");
    juce::String error, done = "pending";
    p.player.beginTake (0, true);
    check (p.recorder.start (folder, 0, 0, error, true) && p.recorder.isRecording() && p.recorder.isWaiting() && ! p.player.isPlaying(), "Count-in: the take waits, and so does the song");
    p.countIn (Practice::recorderTake, 120);
    playIn (p, guitar, 0, (size_t) sr * 3, 448);
    check (! p.recorder.isWaiting() && p.player.isPlaying(), "... and both begin");
    p.player.endTake();
    p.recorder.stop ([&] (juce::String e) { done = e; });
    pumpUntil ([&] { return done != "pending"; });
    const auto g = readWav (folder.getChildFile ("Guitar.wav")), b = readWav (folder.getChildFile ("Backing.wav"));
    check (g.l.size() == 48000 && beganAt (g.l) == 96000, "Count-in: the take begins a bar later, to the sample (" + juce::String (beganAt (g.l)) + ")");
    const Signal part (song.begin() + 48000, song.begin() + 96000);
    check (b.l.size() == 48000 && maxDifference (b.l, part) < 1e-4, "... with the song from where it stood, and no click in Backing.wav (" + str (maxDifference (b.l, part), 6) + ")");
    checkNear (p.takeStart.load(), 1, 1e-6, "... which is noted as the take's place");

    p.player.setLoop (2, 3);
    p.player.seek (2);
    p.countIn (Practice::songLoop, 120);
    const auto heard = playIn (p, guitar, 0, (size_t) sr * 5 / 2, 448);
    Signal looped ((size_t) sr / 4), expected (looped.size());
    for (size_t i = 0; i < looped.size(); ++i)
    {
        looped[i] = heard[96000 + i] - guitar[96000 + i];
        expected[i] = song[96000 + i];
    }
    check (p.player.isPlaying() && maxDifference (looped, expected) < 0.01, "Count-in: a marked part starts at its first sample after the last beat (" + str (maxDifference (looped, expected), 4) + ")");
    p.player.pause();

    // Second thoughts
    const auto none = t.folder.getChildFile ("no take");
    p.recorder.start (none, 0, 0, error, true);
    p.countIn (Practice::recorderTake, 120);
    p.pressLooper (120);
    playIn (p, guitar, 0, 48000, 448);
    check (p.countedBeat() == 2 + (48000 > 24000 * 2 ? 1 : 0) && p.isCounting (Practice::looperTake) && p.isCounting (Practice::recorderTake), "Count-in: two things can wait for one count, at beat " + juce::String (p.countedBeat()));
    check (p.cancelCount (Practice::recorderTake) && ! p.cancelCount (Practice::recorderTake) && p.recorder.isWaiting(), "... and one of them can be cancelled, once");
    done = "pending";
    p.recorder.stop ([&] (juce::String e) { done = e; });
    check (done.isEmpty() && ! none.exists() && ! p.recorder.isRecording() && ! p.recorder.isWaiting(), "... which leaves no files");
    playIn (p, guitar, 48000, 48000 + 448, 448);
    check (p.looper.state() == Looper::State::recording && ! p.recorder.isRecording(), "... while the other starts");
    p.looper.clear();
    playIn (p, guitar, 0, 448, 448);
    p.pressLooper (120);
    playIn (p, guitar, 0, 30000, 448);
    p.pressLooper (120);
    playIn (p, guitar, 0, 448, 448);
    p.pressLooper (120);
    playIn (p, guitar, 0, 90000, 448);
    check (p.isCounting() && p.looper.state() == Looper::State::empty, "A press while it counts cancels; the next one counts from the start");
    p.prepare ({ 44100, 512 });
    check (! p.isCounting(), "Another device ends the count");
    p.countInBars = 0;
    p.pressLooper (120);
    playIn (p, guitar, 0, 448, 448);
    check (p.looper.state() == Looper::State::recording, "Without a count-in it starts at once");
    p.looper.clear();
    p.countInBars = 1;
    p.looper.autoStart = true;
    p.pressLooper (120);
    playIn (p, Signal (448), 0, 448, 448);
    check (! p.isCounting() && p.looper.state() == Looper::State::armed, "Waiting for the first note needs no count-in");
}

void testPunch (TempFolder& t)
{
    const auto file = [&] (const char* name) { return t.folder.getChildFile (name); };
    const auto old = quantised (noise (48000, 0.3f, 41)), fresh = quantised (noise (30000, 0.3f, 42));
    writeWav (file ("old.wav"), old, old, 24);
    writeWav (file ("fresh.wav"), fresh, fresh, 24);
    const auto load = [&] { std::vector<float> x; Player::readMono (file ("joined.wav"), sr, x); return x; };
    const auto off = [] (const Signal& a, size_t i, const Signal& b, size_t j, size_t n) { float d = 0; for (size_t k = 0; k < n; ++k) d = juce::jmax (d, std::abs (a[i + k] - b[j + k])); return d; };
    const auto power = [] (const Signal& a, size_t i, size_t n) { double sum = 0; for (size_t k = 0; k < n; ++k) sum += a[i + k] * a[i + k]; return std::sqrt (sum / (double) n); };
    constexpr size_t fade = 480;

    auto to = 0.5;
    auto error = Recorder::punch (file ("old.wav"), file ("fresh.wav"), file ("joined.wav"), 2, 0.1, 0.25, to);
    auto x = load();
    check (error.isEmpty() && x.size() == old.size() && to == 0.5, "Punch-in: the take stays as long as it was " + error);
    check (off (x, 0, old, 0, 12000 - fade) < 1e-6f && off (x, 24000 + fade, old, 24000 + fade, 24000 - fade) < 1e-6f, "... and around the part as it was, sample for sample");
    check (off (x, 12000, fresh, 12000 - 4800, 12000) < 1e-6f, "... the part is the new recording, where it was played");
    checkNear (power (x, 12000 - fade, fade) / power (old, 0, 48000), 1, 0.1, "... and neither joint is louder or softer");
    checkNear (power (x, 24000, fade) / power (old, 0, 48000), 1, 0.1, "... nor the other");

    to = 1.6; // past the end of both: as far as was played
    error = Recorder::punch (file ("old.wav"), file ("fresh.wav"), file ("joined.wav"), 1, 0.9, 0.95, to);
    x = load();
    check (error.isEmpty() && x.size() == 43200 + 30000 && std::abs (to - (73200 - 480) / sr) < 1e-9 && off (x, 45600, fresh, 2400, 27000) < 1e-6f, "Punch-in: a take can grow at its end, and a part that ended early is kept");
    to = 0.2; // before its start
    error = Recorder::punch (file ("old.wav"), file ("fresh.wav"), file ("joined.wav"), 2, -0.3, -0.2, to);
    x = load();
    check (error.isEmpty() && x.size() == 48000 + 9600 && off (x, 9600 + 9600 + fade, old, 9600 + fade, 30000) < 1e-6f && off (x, 0, fresh, 4800, 19000) < 1e-6f, "... and at its start");
    file ("joined.wav").deleteFile();
    to = 0.9;
    check (Recorder::punch (file ("old.wav"), file ("fresh.wav"), file ("joined.wav"), 2, 0.1, 0.8, to).isEmpty() && to < 0.8 && ! file ("joined.wav").existsAsFile(), "Punch-in: stopped before the part, nothing is written");
    check (Recorder::punch (file ("none.wav"), file ("fresh.wav"), file ("joined.wav"), 2, 0, 0.1, to).isNotEmpty(), "... and a take that is gone gives an error");

    // An old take at another sample rate
    const auto tone = sine (440, 44100, 44100, 0.3f);
    {
        std::unique_ptr<juce::OutputStream> stream = file ("slow.wav").createOutputStream();
        auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (44100).withNumChannels (1).withBitsPerSample (24));
        const float* ch[] { tone.data() };
        writer->writeFromFloatArrays (ch, 1, (int) tone.size());
    }
    to = 0.5;
    error = Recorder::punch (file ("slow.wav"), file ("fresh.wav"), file ("joined.wav"), 1, 0.1, 0.25, to);
    x = load();
    const auto wanted = sine (440, sr, 48000, 0.3f);
    check (error.isEmpty() && x.size() == 48000 && off (x, 30000, wanted, 30000, 17000) < 0.02f && off (x, 12000, fresh, 7200, 12000) < 1e-6f, "Punch-in: a take made at another sample rate keeps its pitch and place (" + str (off (x, 30000, wanted, 30000, 17000), 4) + ")");
}

void testReamp (TempFolder& t)
{
    Engine e;
    e.start ({ sr, block });
    auto& p = e.practice;
    const auto silence = Signal ((size_t) sr * 3, 0.0f);
    writeWav (t.folder.getChildFile ("reamp song.wav"), silence, silence);
    loadSong (p.player, { t.folder.getChildFile ("reamp song.wav") });
    const auto live = noise ((int) sr * 3, 0.3f, 31); // what is plugged in meanwhile, which mustn't be heard
    Signal dry ((size_t) sr);
    for (size_t i = 0; i < dry.size(); ++i) // plucked notes
        dry[i] = 0.25f * (float) (std::sin ((double) i * 0.0288) * std::exp (-(double) (i % 12000) / 5000.0));
    writeWav (t.folder.getChildFile ("DI.wav"), dry, dry, 24);
    const auto wait = [&] (const std::function<void (std::function<void (juce::String)>)>& start)
    {
        juce::String error = "pending";
        start ([&] (juce::String x) { error = x; });
        pumpUntil ([&] { return error != "pending"; });
        return error;
    };
    const auto onLane = [&] (double at, float speed)
    {
        const auto error = wait ([&] (auto done) { p.player.loadTake (0, t.folder.getChildFile ("DI.wav"), at, speed, done); });
        return error + wait ([&] (auto done) { p.player.reamp (0, t.folder.getChildFile ("DI.wav"), done); });
    };
    const auto from = [&] (double seconds, size_t n)
    {
        p.player.pause();
        p.player.seek (seconds);
        run (e, Signal ((size_t) sr / 2), block); // what was there rings out
        p.player.play();
        return run (e, Signal (live.begin(), live.begin() + (std::ptrdiff_t) n), block);
    };
    const auto off = [] (const Signal& a, size_t i, const Signal& b, size_t j, size_t n)
    {
        float d = 0;
        for (size_t k = 0; k < n; ++k)
            d = juce::jmax (d, std::abs (a[i + k] - b[j + k]));
        return d;
    };

    check (onLane (0.5, 1).isEmpty() && p.player.laneReamped() == 0, "Re-amp: a take's input is read");
    const auto all = from (0, (size_t) sr * 2);
    const auto silent = *std::max_element (all.begin() + 200, all.begin() + 24000);
    check (silent < 1e-6f && off (all, 24000, dry, 0, 48000) < 1e-5f, "Re-amp: it is heard where the take lies, once, and the guitar that is plugged in isn't (" + str (off (all, 24000, dry, 0, 48000), 7) + ")");
    p.player.pause();
    run (e, live, block);
    check (off (run (e, live, block), 0, live, 0, live.size()) < 1e-6f, "... which is back when the song stands");

    p.player.setLoop (0.7, 0.9);
    const auto looped = from (0.7, 30000); // 9600 a round
    auto worst = 0.0f;
    for (size_t round = 0; round < 3; ++round)
        worst = juce::jmax (worst, off (looped, round * 9600 + 200, dry, 9600 + 200, 9400));
    check (worst < 1e-5f, "Re-amp: a loop comes round on its sample (" + str (worst, 7) + ")");
    p.player.clearLoop();

    p.player.speed = 0.5f;
    check (onLane (0.5, 0.5f).isEmpty(), "Re-amp: a take played at half speed");
    const auto slow = from (0.5, 40000);
    auto best = 1.0f;
    for (size_t lag = 0; lag <= 64; ++lag)
        best = juce::jmin (best, off (slow, 2000, dry, 2000 + lag, 36000), off (slow, 2000 + lag, dry, 2000, 36000));
    check (best < 1e-4f, "... is heard as it was played (" + str (best, 6) + ")");
    p.player.speed = 1;
    check (off (from (0.5, 24000), 200, live, 200, 20000) < 1e-6f, "... and leaves the guitar alone at another");

    // Through a pedal with latency: live, re-amped and rendered are one and the same sound at one and the same place
    Session session (e);
    for (auto& b : Engine::Blocks (session.blocks()))
        session.remove (b->uid);
    session.add (BlockType::overdrive);
    const auto latency = session.chainLatencySamples();
    check (latency > 0, "Re-amp: the drive is " + juce::String (latency) + " samples late");
    p.player.stopReamp();
    p.player.pause();
    run (e, Signal ((size_t) sr), block);
    auto played = dry;
    played.resize (dry.size() + (size_t) sr / 2);
    const auto once = run (e, played, block);
    check (onLane (0.5, 1).isEmpty(), "Re-amp: on again");
    p.player.diAhead = latency;
    const auto again = from (0, (size_t) sr * 2);
    const auto loud = *std::max_element (once.begin(), once.end());
    check (loud > 0.02f && off (again, 24000 + 300, once, (size_t) latency + 300, 40000) < 0.01f * loud, "Re-amp: through the drive as it was live, on time (" + str (off (again, 24300, once, (size_t) latency + 300, 40000) / loud, 5) + " of its peak)");

    p.player.pause();
    e.muted = true;
    std::atomic<bool> running { true };
    std::atomic<float> device { 0 }, progress { 0 };
    std::atomic<int> silentBlocks { 0 };
    std::thread sound ([&] // a device that goes on all the while
    {
        std::vector<float> in (block, 0.2f), l (block), r (block);
        const float* i[] { in.data() };
        float* o[] { l.data(), r.data() };
        while (running)
        {
            e.process (i, 1, o, 2, block);
            silentBlocks += *std::max_element (l.begin(), l.end()) == 0 ? 1 : 0;
            juce::Thread::sleep (1);
        }
    });
    Signal made;
    const auto before = juce::Time::getMillisecondCounter();
    const auto keep = [&] (const float* l, const float*, int n) { made.insert (made.end(), l, l + n); return true; };
    const auto rendered = e.render (played, latency, keep, progress);
    const auto took = juce::Time::getMillisecondCounter() - before;
    check (rendered && made.size() == played.size() && progress == 1.0f, "Render: as long as what went in, in " + juce::String (took) + " ms");
    check (off (made, 300, once, (size_t) latency + 300, 60000) < 0.01f * loud && silentBlocks > 0, "Render: the sound it had live, on time, muted or not (" + str (off (made, 300, once, (size_t) latency + 300, 60000) / loud, 5) + " of its peak)");
    check (! e.render (played, latency, [] (const float*, const float*, int) { return false; }, progress), "Render: can be stopped");
    std::atomic<int> result { -1 };
    const Signal longer ((size_t) sr * 600, 0.1f);
    std::thread worker ([&] { result = e.render (longer, 0, [] (const float*, const float*, int) { return true; }, progress) ? 1 : 0; });
    while (progress < 0.001f || progress > 0.9f)
        juce::Thread::sleep (1);
    running = false;
    sound.join();
    e.start ({ 44100, block });
    worker.join();
    check (result == 0, "Render: another device ends it");
    check (pumpUntil ([&] { return p.player.take (0) && ! p.player.isLoading(); }) && p.player.laneReamped() == 0, "Re-amp: ... and the input is read again at its rate");
    e.muted = false;
    p.player.clearTake (0);
    check (p.player.laneReamped() == -1, "Re-amp: ends with its take");
    check (! e.render (played, 0, keep, progress), "Render: without a device that runs there is none");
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
    p.countInBars = 1;
    p.pressLooper (120);
    juce::String error;
    p.recorder.start (t.folder.getChildFile ("alloc take"), 256, 0, error, true);
    p.countIn (Practice::recorderTake, 120);
    juce::String read = "pending";
    Engine other; // a take can't be recorded and re-amped at once
    other.start ({ sr, block });
    auto& op = other.practice.player;
    op.loadTake (0, t.folder.getChildFile ("alloc.wav"), 0, 1, [&] (juce::String) { op.reamp (0, t.folder.getChildFile ("alloc.wav"), [&] (juce::String x) { read = x; }); });
    pumpUntil ([&] { return read != "pending"; });
    op.setLoop (0.1, 0.3);
    op.play();
    const auto guitar = noise (block, 0.2f);
    std::vector<float> l (block), r (block);
    const float* i[] { guitar.data() };
    float* o[] { l.data(), r.data() };
    trackedAllocations = 0;
    for (int k = 0; k < (int) (3 * sr) / block; ++k)
    {
        if (k % 375 == 0 && ! p.isCounting())
            p.looper.press(); // record, play, overdub, play...
        trackAllocations = true;
        e.process (i, 1, o, 2, block);
        other.process (i, 1, o, 2, block);
        trackAllocations = false;
    }
    other.stop();
    check (trackedAllocations == 0, "No new/delete on the audio thread with drums, slowed and transposed backing, looper and recorder ("
                                    + juce::String (trackedAllocations.load()) + ")");
    check (! p.recorder.failed() && ! p.recorder.isWaiting() && p.looper.state() != Looper::State::empty, "All of them ran");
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
    a.countInBars = 2;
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
    {
        // Punch-in: beside the part the lane's old take goes on, to play along with
        const auto begin = p.player.take (1)->start;
        p.player.setPunch (begin + 8000 / sr, begin + 16000 / sr);
        const auto x = record (1, begin - 5.0 * block / sr, Signal (24000, 0.0f));
        p.player.clearPunch();
        const auto off = [&] (size_t a, size_t b, const Signal& y) { float d = 0; for (auto i = a; i < b; ++i) d = juce::jmax (d, std::abs (x[i] - y[i])); return d; };
        check (off (0, 7900, both) < 1e-6f && off (8000 + 2 * block, 15900, guitar) < 1e-6f && off (16000 + 2 * block, 23900, both) < 1e-6f, "Punch-in: the old take is silent in the part only");
        record (1, begin - 5.0 * block / sr, second);
    }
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
    testLooperMore();
    testJamTracks (t);
    testSongBook (t);
    testRecorder (t);
    testTakes (t);
    testCountIn (t);
    testPunch (t);
    testReamp (t);
    testOffAndAllocations (t);
    testStretchCost (t);
    testState();
}
