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

bool Recorder::start (const juce::File& folder, int latencySamples, int chainLatencySamples, juce::String& error, bool wait)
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
    waiting = wait;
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
    if (waiting.exchange (false)) // nothing was recorded
    {
        for (auto* name : { "Guitar.wav", "DI.wav", "Backing.wav" })
            take.getChildFile (name).deleteFile();
        if (take.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 0)
            take.deleteFile();
        cut = false;
        if (done)
            done ({});
        return;
    }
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
    if (active.load() && ! waiting.load() && ! cut.load (std::memory_order_relaxed) && ! failure->load (std::memory_order_relaxed))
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

juce::String Recorder::punch (const juce::File& old, const juce::File& fresh, const juce::File& result, int channels, double freshAt, double from, double& to)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> was (formats.createReaderFor (old)), now (formats.createReaderFor (fresh));
    for (const auto& [reader, file] : { std::pair { was.get(), old }, std::pair { now.get(), fresh } })
        if (reader == nullptr || reader->sampleRate <= 0)
            return tr (u8"열 수 없는 파일입니다: ", u8"Can't open this file: ") + file.getFileName();

    // Everything in frames of the new recording; the result begins with the earlier of the old take and the part
    const auto sr = now->sampleRate;
    const auto frames = [sr] (double seconds) { return (juce::int64) std::llround (seconds * sr); };
    const auto lead = juce::jmax ((juce::int64) 0, -frames (from)); // the part begins before the old take
    const auto oldEnd = lead + (juce::int64) std::ceil ((double) was->lengthInSamples * sr / was->sampleRate);
    const auto freshStart = lead + frames (freshAt), freshEnd = freshStart + now->lengthInSamples;
    const auto a = juce::jmax (freshStart, lead + frames (from));
    auto fade = juce::jmax ((juce::int64) 1, frames (punchFade));
    const auto b = juce::jmin (lead + frames (to), freshEnd - fade);
    to = (double) (b - lead) / sr;
    if (b <= a)
        return {};
    fade = juce::jmin (fade, b - a);
    const auto in = juce::jmax (freshStart, a - fade); // without room before the part (after a count-in) the fade is in it, and brief
    const auto fadeIn = juce::jmax (a - in, juce::jmin (fade, frames (0.003))), total = juce::jmax (oldEnd, b + fade);

    result.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = result.createOutputStream();
    auto writer = stream == nullptr ? nullptr
                : juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (channels).withBitsPerSample (24));
    if (writer == nullptr)
        return tr (u8"파일을 쓸 수 없습니다: ", u8"Can't write the file: ") + result.getFullPathName();

    constexpr int chunk = 1 << 14;
    juce::AudioFormatReaderSource source (was.get(), false);
    juce::ResamplingAudioSource resampler (&source, false, 2);
    const auto same = juce::exactlyEqual (was->sampleRate, sr); // then the samples stay as they are
    resampler.setResamplingRatio (was->sampleRate / sr);
    resampler.prepareToPlay (chunk, sr);
    juce::AudioBuffer<float> x (2, chunk), y (2, chunk);
    for (juce::int64 at = 0; at < total; at += chunk)
    {
        const auto n = (int) juce::jmin ((juce::int64) chunk, total - at);
        x.clear();
        y.clear();
        if (const auto skip = (int) juce::jlimit ((juce::int64) 0, (juce::int64) n, lead - at); skip < n)
        {
            if (same)
                was->read (&x, skip, n - skip, at + skip - lead, true, true); // reads past the end give silence
            else
                resampler.getNextAudioBlock (juce::AudioSourceChannelInfo (&x, skip, n - skip));
        }
        if (at + n > in && at < b + fade)
            now->read (&y, 0, n, at - freshStart, true, true);
        for (int i = 0; i < n; ++i)
        {
            const auto f = at + i;
            if (f < in || f >= b + fade)
                continue;
            // Two performances don't match in phase: with these curves their sum stays as loud
            const auto share = f < in + fadeIn ? (float) (f - in + 1) / (float) (fadeIn + 1) : f >= b ? 1 - (float) (f - b + 1) / (float) (fade + 1) : 1.0f;
            const auto angle = share * juce::MathConstants<float>::halfPi;
            const auto fresher = share >= 1 ? 1.0f : std::sin (angle), older = share >= 1 ? 0.0f : std::cos (angle);
            for (int ch = 0; ch < 2; ++ch)
                x.setSample (ch, i, x.getSample (ch, i) * older + y.getSample (ch, i) * fresher);
        }
        if (channels == 1)
            for (int i = 0; i < n; ++i)
                x.setSample (0, i, 0.5f * (x.getSample (0, i) + x.getSample (1, i)));
        if (! writer->writeFromAudioSampleBuffer (x, 0, n))
            return tr (u8"파일을 쓰다 실패했습니다. 디스크 공간을 확인하세요.", u8"Writing the file failed. Check the free disk space.");
    }
    return {};
}
