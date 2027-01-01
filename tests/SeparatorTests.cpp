// Splitting songs into stems, without the model: pieces and crossfades, the cache, errors, cancelling.
#include "Harness.h"
#include "Platform.h"
#include "practice/Separator.h"

namespace
{
// shortcut: copies of the helpers in Tests.cpp, which are static there.
bool pumpUntil (std::function<bool()> done, int timeoutMs)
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
    juce::File folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (juce::String (u8"Pedalo 테스트 ") + juce::Uuid().toString());
};
bool writeWav (const juce::File& f, const juce::AudioBuffer<float>& b, double sr, int bits = 32)
{
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = f.createOutputStream();
    auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (b.getNumChannels()).withBitsPerSample (bits)
                                                                      .withSampleFormat (bits == 32 ? juce::AudioFormatWriterOptions::SampleFormat::floatingPoint : juce::AudioFormatWriterOptions::SampleFormat::automatic));
    return writer != nullptr && writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}
juce::AudioBuffer<float> readWav (const juce::File& f, double* rate = nullptr)
{
    juce::WavAudioFormat wav;
    const std::unique_ptr<juce::AudioFormatReader> r (wav.createReaderFor (f.createInputStream().release(), true));
    juce::AudioBuffer<float> b;
    if (r != nullptr)
    {
        b.setSize ((int) r->numChannels, (int) r->lengthInSamples);
        r->read (&b, 0, b.getNumSamples(), 0, true, true);
        if (rate != nullptr)
            *rate = r->sampleRate;
    }
    return b;
}

struct Outcome
{
    bool arrived = false;
    juce::Array<juce::File> stems;
    juce::String error;
};
Outcome separate (Separator& s, const juce::File& song, int timeoutMs = 60000)
{
    Outcome o;
    s.onFinished = [&] (auto stems, auto error) { o = { true, stems, error }; };
    s.separate (song);
    pumpUntil ([&] { return o.arrived; }, timeoutMs);
    return o;
}

/** Stem s = input * (s + 1) / 8, so that mixing up stems or pieces shows. */
Separator::Network identity (std::atomic<int>& calls)
{
    return [&calls] (const juce::AudioBuffer<float>& in, juce::AudioBuffer<float>& out, const std::function<void (float)>& progress)
    {
        ++calls;
        double energy = 0;
        for (int i = 0; i < in.getNumSamples(); ++i)
            energy += std::abs (in.getSample (0, i) - in.getSample (0, 0)) + std::abs (in.getSample (1, i) - in.getSample (0, 0));
        if (energy == 0)
            throw std::runtime_error ("silent input reached the model");
        for (int s = 0; s < 6; ++s)
            for (int c = 0; c < 2; ++c)
            {
                out.copyFrom (2 * s + c, 0, in, c, 0, in.getNumSamples());
                out.applyGain (2 * s + c, 0, in.getNumSamples(), (float) (s + 1) / 8);
            }
        progress (1);
    };
}

juce::AudioBuffer<float> noiseSong (int n, int seed)
{
    juce::AudioBuffer<float> b (2, n);
    juce::Random r (seed);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < n; ++i)
            b.setSample (c, i, 0.5f * (r.nextFloat() * 2 - 1));
    return b;
}

/** Largest difference between each stem and what the identity network makes of `song`. */
double stemError (const juce::Array<juce::File>& stems, const juce::AudioBuffer<float>& song)
{
    double worst = stems.size() == 6 ? 0 : 1e9;
    for (int s = 0; s < stems.size(); ++s)
    {
        const auto b = readWav (stems[s]);
        if (b.getNumChannels() != 2 || b.getNumSamples() != song.getNumSamples())
            return 1e9;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < b.getNumSamples(); ++i)
                worst = juce::jmax (worst, (double) std::abs (b.getSample (c, i) - song.getSample (c, i) * (float) (s + 1) / 8));
    }
    return worst;
}
}

void testSeparator()
{
    TempFolder t;
    const auto stemsFolder = t.folder.getChildFile ("Stems");
    std::atomic<int> calls { 0 };

    {
        Separator s (t.folder);
        s.network = identity (calls);
        s.pieceSeconds = 2;
        s.overlapSeconds = 0.5;

        // 7.3 s: pieces start at 0, 2, 4 and 6 s; the last is needed because 6 + 0.5 < 7.3.
        const auto song = noiseSong (321930, 1);
        const auto file = t.folder.getChildFile (juce::String (u8"노래 1.wav"));
        writeWav (file, song, 44100);
        auto o = separate (s, file);
        check (o.arrived && o.error.isEmpty() && o.stems.size() == 6, "Separates: " + o.error);
        check (calls == 4, "In four pieces: " + juce::String (calls.load()));
        checkNear (stemError (o.stems, song), 0, 1.0 / (1 << 22), "Pieces and crossfades put the signal back together (24-bit stems)");
        check (o.stems.size() == 6 && o.stems[4].getFileName() == "Guitar.wav" && o.stems[0].getParentDirectory().getFileName().startsWith (juce::String (u8"노래 1-"))
                   && o.stems[0].getParentDirectory().getFileName().length() == juce::String (u8"노래 1-").length() + 8,
               "Stems in <song>-<hash>/: " + (o.stems.isEmpty() ? juce::String() : o.stems[0].getParentDirectory().getFileName()));
        check (stemsFolder.getNumberOfChildFiles (juce::File::findDirectories) == 1, "No temporary folder left behind");
        check (s.state() == Separator::State::idle, "Idle again");

        {
            // Each piece answers with a level of its own (where it starts in a ramp): between two pieces that level has to glide.
            TempFolder own;
            Separator ramp (own.folder);
            ramp.pieceSeconds = 2;
            ramp.overlapSeconds = 0.5;
            ramp.network = [] (const juce::AudioBuffer<float>& in, juce::AudioBuffer<float>& out, const std::function<void (float)>&)
            {
                for (int c = 0; c < 12; ++c)
                    juce::FloatVectorOperations::fill (out.getWritePointer (c), in.getSample (0, 0), out.getNumSamples());
            };
            const int total = song.getNumSamples(), step = 88200, overlap = 22050;
            juce::AudioBuffer<float> rising (2, total);
            for (int i = 0; i < total; ++i)
                rising.setSample (0, i, (float) i / (float) total), rising.setSample (1, i, (float) i / (float) total);
            const auto rampFile = own.folder.getChildFile ("ramp.wav");
            writeWav (rampFile, rising, 44100);
            const auto r = separate (ramp, rampFile);
            const auto drums = r.stems.isEmpty() ? juce::AudioBuffer<float>() : readWav (r.stems[0]);
            double worst = drums.getNumSamples() == total ? 0 : 1e9;
            for (int i = 0; i < drums.getNumSamples(); ++i)
            {
                const auto k = juce::jmin (i / step, 3), j = i - k * step;
                const auto level = [&] (int piece) { return (float) (piece * step) / (float) total; };
                const auto w = ((float) j + 0.5f) / (float) overlap;
                const auto expected = k > 0 && j < overlap ? level (k - 1) * (1 - w) + level (k) * w : level (k);
                worst = juce::jmax (worst, (double) std::abs (drums.getSample (1, i) - expected));
            }
            checkNear (worst, 0, 1e-6, "Crossfades from one piece to the next");
        }

        calls = 0;
        const auto again = separate (s, file);
        check (calls == 0 && again.stems == o.stems && again.error.isEmpty(), "The same song again comes from the cache");

        // An earlier run that stopped half way: a stem is missing, and its temporary folder is still there.
        const auto folder = o.stems[0].getParentDirectory();
        o.stems[3].deleteFile();
        folder.getSiblingFile (folder.getFileName() + ".part").createDirectory();
        calls = 0;
        o = separate (s, file);
        check (calls == 4 && stemError (o.stems, song) < 1e-6 && stemsFolder.getNumberOfChildFiles (juce::File::findDirectories) == 1,
               "An incomplete folder is done again, and the leftover cleaned up");

        // Silence in the middle: the library would divide by zero there.
        auto gap = noiseSong (321930, 2);
        gap.clear ((int) (1.9 * 44100), (int) (2.7 * 44100)); // the whole second piece, 2 to 4.5 s
        const auto gapFile = t.folder.getChildFile ("gap.wav");
        writeWav (gapFile, gap, 44100);
        calls = 0;
        o = separate (s, gapFile);
        check (o.error.isEmpty() && calls == 3 && stemError (o.stems, gap) < 1e-6, "A silent piece is not given to the model: " + o.error + " " + juce::String (calls.load()));

        juce::AudioBuffer<float> quiet (2, 44100);
        quiet.clear();
        const auto quietFile = t.folder.getChildFile ("quiet.wav");
        writeWav (quietFile, quiet, 44100);
        calls = 0;
        o = separate (s, quietFile);
        check (o.error.isEmpty() && calls == 0 && stemError (o.stems, quiet) == 0, "A silent song gives silent stems");

        // Mono at 48 kHz: resampled to 44.1 kHz, both channels the same.
        const auto tone = sine (440, 48000, 3 * 48000, 0.5f);
        juce::AudioBuffer<float> mono (1, (int) tone.size());
        mono.copyFrom (0, 0, tone.data(), (int) tone.size());
        const auto monoFile = t.folder.getChildFile ("mono.wav");
        writeWav (monoFile, mono, 48000);
        o = separate (s, monoFile);
        double rate = 0;
        const auto guitar = o.stems.size() == 6 ? readWav (o.stems[4], &rate) : juce::AudioBuffer<float>();
        const std::vector<float> left (guitar.getReadPointer (0), guitar.getReadPointer (0) + guitar.getNumSamples());
        check (rate == 44100 && guitar.getNumSamples() == 3 * 44100 && guitar.getNumChannels() == 2
                   && maxDifference (left, std::vector<float> (guitar.getReadPointer (1), guitar.getReadPointer (1) + guitar.getNumSamples())) == 0,
               "Mono at 48 kHz becomes stereo at 44.1 kHz: " + juce::String (guitar.getNumSamples()));
        checkNear (amplitude (left, 440, 44100, 44100), 0.5 * 5 / 8, 0.01, "... with the tone kept");

        // Longer than 15 minutes.
        juce::AudioBuffer<float> longSong (1, 8000 * (15 * 60 + 1));
        longSong.clear();
        const auto longFile = t.folder.getChildFile ("long.wav");
        writeWav (longFile, longSong, 8000, 16);
        o = separate (s, longFile);
        check (o.error.isNotEmpty() && o.stems.isEmpty(), "Refuses songs over 15 minutes: " + o.error);

        t.folder.getChildFile ("text.wav").replaceWithText ("not audio");
        o = separate (s, t.folder.getChildFile ("text.wav"));
        check (o.error.isNotEmpty() && o.stems.isEmpty(), "Reports a file that isn't audio: " + o.error);
    }

    {
        // The real model path: missing, too short, or the right size with the wrong content. None may reach the library.
        TempFolder other;
        Separator s (other.folder);
        check (! s.hasModel(), "No model in a new data folder");
        const auto song = other.folder.getChildFile ("song.wav");
        writeWav (song, noiseSong (44100, 3), 44100);
        auto o = separate (s, song);
        check (o.error.isNotEmpty() && o.stems.isEmpty(), "Missing model: " + o.error);

        s.modelFile().getParentDirectory().createDirectory();
        s.modelFile().replaceWithText ("dmc6 truncated");
        o = separate (s, song);
        check (! s.hasModel() && o.error.isNotEmpty(), "Truncated model: " + o.error);

        juce::MemoryBlock zeros ((size_t) Separator::modelSize, true);
        s.modelFile().replaceWithData (zeros.getData(), zeros.getSize());
        o = separate (s, song);
        check (s.hasModel() && o.error.isNotEmpty() && o.stems.isEmpty(), "Right size, wrong content: refused by its hash: " + o.error);
        check (other.folder.getChildFile ("Stems").getNumberOfChildFiles (juce::File::findDirectories) == 0, "... and nothing left in Stems");
    }

    {
        // Cancelling: the network reports often, like the library, and stops when a report throws.
        TempFolder other;
        const auto song = other.folder.getChildFile ("song.wav");
        writeWav (song, noiseSong (10 * 44100, 4), 44100);
        std::atomic<int> started { 0 };
        const Separator::Network slow = [&] (const juce::AudioBuffer<float>&, juce::AudioBuffer<float>& out, const std::function<void (float)>& progress)
        {
            ++started;
            for (int i = 0; i < 1000; ++i)
            {
                juce::Thread::sleep (10);
                progress ((float) i / 1000);
            }
            out.clear();
        };
        {
            Separator s (other.folder);
            s.network = slow;
            s.pieceSeconds = 2;
            s.overlapSeconds = 0.5;
            Outcome o;
            s.onFinished = [&] (auto stems, auto error) { o = { true, stems, error }; };
            s.separate (song);
            pumpUntil ([&] { return started > 0; }, 5000);
            check (s.state() == Separator::State::separating && s.progress() < 0.5f, "Busy");
            const auto t0 = juce::Time::getMillisecondCounter();
            s.cancel();
            pumpUntil ([&] { return o.arrived; }, 5000);
            check (o.arrived && o.stems.isEmpty() && o.error.isEmpty() && s.state() == Separator::State::idle,
                   "Cancels, in " + juce::String (juce::Time::getMillisecondCounter() - t0) + " ms");
            check (other.folder.getChildFile ("Stems").getNumberOfChildFiles (juce::File::findDirectories) == 0, "... and leaves nothing behind");
        }
        auto s = std::make_unique<Separator> (other.folder);
        s->network = slow;
        bool called = false;
        s->onFinished = [&] (auto, auto) { called = true; };
        started = 0;
        s->separate (song);
        pumpUntil ([&] { return started > 0; }, 5000);
        const auto t0 = juce::Time::getMillisecondCounter();
        s.reset();
        const auto took = juce::Time::getMillisecondCounter() - t0;
        pumpUntil ([] { return false; }, 50);
        check (took < 2000 && ! called, "Destroying it while busy stops the work, without a callback: " + juce::String (took) + " ms");
    }
}

/** PedaloTests separate <data folder> <song>: the real thing. Downloads the model into the folder first when it isn't there. */
int separateCommand (const juce::File& data, const juce::File& song)
{
    Separator s (data);
    if (! s.hasModel())
    {
        std::cout << "downloading " << Separator::modelUrl << std::endl;
        juce::String error = "?";
        bool arrived = false;
        s.onDownloaded = [&] (auto e) { error = e, arrived = true; };
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        s.downloadModel();
        pumpUntil ([&] { return arrived; }, 600000);
        std::cout << "download: " << (error.isEmpty() ? "ok" : error) << " in " << juce::String ((juce::Time::getMillisecondCounterHiRes() - t0) / 1000, 1) << " s" << std::endl;
        if (error.isNotEmpty())
            return 1;
    }
    std::cout << Separator::numWorkers() << " workers" << std::endl;
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    float shown = 0;
    Outcome o;
    s.onFinished = [&] (auto stems, auto error) { o = { true, stems, error }; };
    s.separate (song);
    pumpUntil ([&]
    {
        if (s.progress() >= shown + 0.1f)
            std::cout << "  " << juce::roundToInt (100 * (shown = s.progress())) << " %" << std::endl;
        return o.arrived;
    }, 3600000);
    std::cout << "separate: " << (o.error.isEmpty() ? "ok" : o.error) << " in " << juce::String ((juce::Time::getMillisecondCounterHiRes() - t0) / 1000, 1) << " s" << std::endl;
    for (auto& f : o.stems)
        std::cout << "  " << f.getFullPathName() << std::endl;
    return o.error.isEmpty() && o.stems.size() == 6 ? 0 : 1;
}
