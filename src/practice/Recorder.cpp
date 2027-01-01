#include "Recorder.h"
#include "Language.h"

/** A file that remembers when the disk refused it (ThreadedWriter drops that news). */
class Recorder::Stream : public juce::OutputStream
{
public:
    Stream (std::unique_ptr<juce::FileOutputStream> s, std::shared_ptr<std::atomic<bool>> f) : out (std::move (s)), failed (std::move (f)) {}
    void flush() override
    {
        out->flush();
        if (out->getStatus().failed())
            *failed = true;
    }
    bool setPosition (juce::int64 p) override { return check (out->setPosition (p)); }
    juce::int64 getPosition() override { return out->getPosition(); }
    bool write (const void* data, size_t n) override { return check (out->write (data, n)); }

private:
    bool check (bool ok)
    {
        if (! ok)
            *failed = true;
        return ok;
    }
    std::unique_ptr<juce::FileOutputStream> out;
    std::shared_ptr<std::atomic<bool>> failed;
};

Recorder::Recorder() = default;

Recorder::~Recorder()
{
    active = false;
    while (busy)
        juce::Thread::yield();
    guitar = {};
    di = {};
    backing = {};
    thread.stopThread (2000);
}

juce::File Recorder::newTakeFolder()
{
    const auto name = juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S");
   #if JUCE_ANDROID
    // The shared Documents folder needs no permission from Android 11 on; before that only the app's own folder works.
    const auto shared = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Pedalo");
    const auto usable = shared.createDirectory().wasOk() && shared.hasWriteAccess();
    return (usable ? shared : juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Recordings")).getChildFile (name);
   #elif JUCE_IOS
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Recordings").getChildFile (name);
   #else
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Pedalo").getChildFile (name);
   #endif
}

double Recorder::seconds() const { return (double) samples.load() / rate.load(); }

void Recorder::prepare (double sampleRate, int maxBlock)
{
    deviceRate = sampleRate;
    if (! active)
        rate = sampleRate;
    else if (sampleRate != rate)
        cut = true; // the files are at the old rate: they end here
    dryCopy.setSize (1, maxBlock);
}

bool Recorder::open (File& f, const juce::String& name, int channels, int skip, juce::String& error)
{
    const auto file = take.getChildFile (name);
    file.deleteFile();
    auto fileStream = std::make_unique<juce::FileOutputStream> (file);
    if (! fileStream->openedOk())
    {
        error = tr (u8"녹음 파일을 만들 수 없습니다: ", u8"Can't create the recording: ") + file.getFullPathName();
        return false;
    }
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<Stream> (std::move (fileStream), failure);
    auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (channels).withBitsPerSample (24));
    if (writer == nullptr)
    {
        error = tr (u8"녹음 파일을 만들 수 없습니다: ", u8"Can't create the recording: ") + file.getFullPathName();
        return false;
    }
    f.writer = std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (writer.release(), thread, (int) (4 * rate)); // four seconds of slack for a slow disk
    f.writer->setFlushInterval ((int) rate.load());
    f.skip = juce::jmax (0, skip);
    return true;
}

bool Recorder::start (const juce::File& folder, int latencySamples, int chainLatencySamples, juce::String& error)
{
    if (active)
        return true;
    take = folder;
    rate = deviceRate.load();
    cut = false;
    *failure = false;
    samples = 0;
    heardBacking = false;
    if (const auto made = folder.createDirectory(); made.failed() || ! folder.isDirectory())
    {
        error = tr (u8"녹음 폴더를 만들 수 없습니다: ", u8"Can't create the recording folder: ") + folder.getFullPathName();
        return false;
    }
    thread.startThread();
    if (! open (guitar, "Guitar.wav", 2, latencySamples, error)
        || ! open (di, "DI.wav", 1, latencySamples - chainLatencySamples, error)
        || ! open (backing, "Backing.wav", 2, 0, error))
    {
        guitar = {};
        di = {};
        backing = {};
        return false;
    }
    active = true;
    return true;
}

void Recorder::stop (std::function<void (juce::String)> done)
{
    if (! active && guitar.writer == nullptr)
    {
        if (done)
            done ({});
        return;
    }
    active = false;
    while (busy) // the audio thread may be in the middle of a write
        juce::Thread::yield();
    guitar = {};
    di = {};
    backing = {}; // each writes out what it still holds
    if (! heardBacking)
        take.getChildFile ("Backing.wav").deleteFile();

    const auto failedNow = failure->load(), cutNow = cut.exchange (false);
    juce::Thread::launch ([folder = take, done, failedNow, cutNow]
    {
        juce::String error;
        if (failedNow)
            error = tr (u8"디스크에 쓰지 못해 녹음이 멈췄습니다. 그때까지의 녹음은 남아 있습니다.", u8"Recording stopped: the disk couldn't be written. What was recorded until then is kept.");
        else if (cutNow)
            error = tr (u8"오디오 장치가 멈추거나 샘플레이트가 바뀌어 녹음이 멈췄습니다. 그때까지의 녹음은 남아 있습니다.", u8"Recording stopped: the audio device stopped or changed its sample rate. What was recorded until then is kept.");
        juce::WavAudioFormat wav;
        const auto open = [&wav, &folder] (const char* name) -> std::unique_ptr<juce::AudioFormatReader>
        {
            auto in = folder.getChildFile (name).createInputStream();
            return in == nullptr ? nullptr : std::unique_ptr<juce::AudioFormatReader> (wav.createReaderFor (in.release(), true));
        };
        const auto g = open ("Guitar.wav"), b = open ("Backing.wav");
        const auto mixFile = folder.getChildFile ("Mix.wav");
        mixFile.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = mixFile.createOutputStream();
        auto writer = stream == nullptr || g == nullptr ? nullptr
                    : wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (g->sampleRate).withNumChannels (2).withBitsPerSample (24));
        if (writer == nullptr)
        {
            if (error.isEmpty())
                error = tr (u8"Mix.wav를 만들 수 없습니다.", u8"Can't create Mix.wav.");
        }
        else
        {
            const auto length = juce::jmax (g->lengthInSamples, b != nullptr ? b->lengthInSamples : 0);
            juce::AudioBuffer<float> x (2, 1 << 16), y (2, 1 << 16);
            for (juce::int64 at = 0; at < length; at += x.getNumSamples())
            {
                const auto n = (int) juce::jmin ((juce::int64) x.getNumSamples(), length - at);
                g->read (&x, 0, n, at, true, true); // reads past the end give silence
                if (b != nullptr)
                {
                    b->read (&y, 0, n, at, true, true);
                    for (int ch = 0; ch < 2; ++ch)
                        x.addFrom (ch, 0, y, ch, 0, n);
                }
                if (! writer->writeFromAudioSampleBuffer (x, 0, n))
                {
                    error = tr (u8"Mix.wav를 쓰다 실패했습니다. 디스크 공간을 확인하세요.", u8"Writing Mix.wav failed. Check the free disk space.");
                    break;
                }
            }
        }
        writer.reset();
        juce::MessageManager::callAsync ([done, error] { if (done) done (error); });
    });
}

void Recorder::write (File& f, const float* const* data, int n) noexcept
{
    const auto drop = juce::jmin (f.skip, n);
    f.skip -= drop;
    const float* shifted[] { data[0] + drop, data[1] != nullptr ? data[1] + drop : nullptr };
    if (n > drop && ! f.writer->write (shifted, n - drop))
        failure->store (true, std::memory_order_relaxed); // the disk fell four seconds behind
}

bool Recorder::process (const float* guitarL, const float* guitarR, const float* dry, const float* backingL, const float* backingR, int n) noexcept
{
    busy = true;
    auto first = false;
    if (active.load() && ! cut.load (std::memory_order_relaxed) && ! failure->load (std::memory_order_relaxed))
    {
        auto* d = dryCopy.getWritePointer (0);
        for (int i = 0; i < n; ++i)
            d[i] = dry != nullptr && std::isfinite (dry[i]) ? dry[i] : 0.0f;
        if (! heardBacking.load (std::memory_order_relaxed))
            for (int i = 0; i < n; ++i)
                if (backingL[i] != 0 || backingR[i] != 0)
                {
                    heardBacking.store (true, std::memory_order_relaxed);
                    break;
                }
        const float* g[] { guitarL, guitarR };
        const float* m[] { d, nullptr };
        const float* b[] { backingL, backingR };
        write (guitar, g, n);
        write (di, m, n);
        write (backing, b, n);
        first = samples.fetch_add (n, std::memory_order_relaxed) == 0;
        auto loudest = peak.load (std::memory_order_relaxed);
        for (int i = 0; i < n; ++i)
            loudest = juce::jmax (loudest, std::abs (guitarL[i]), std::abs (guitarR[i]));
        peak.store (loudest, std::memory_order_relaxed);
    }
    busy = false;
    return first;
}
