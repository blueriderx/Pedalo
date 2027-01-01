#include "Separator.h"
#include "Demucs.h"
#include "Language.h"
#include <juce_cryptography/juce_cryptography.h>
#include <juce_events/juce_events.h>
#include <deque>

static constexpr double rate = 44100; // the only rate the model takes

struct Separator::Job : juce::Thread
{
    explicit Job (std::function<void()> f) : Thread ("Separator"), work (std::move (f)) {}
    void run() override { work(); }
    std::function<void()> work;
};

Separator::Separator (juce::File dataFolder) : data (std::move (dataFolder)) {}

Separator::~Separator()
{
    cancelled = true;
    if (job != nullptr)
        job->stopThread (-1); // workers stop at their next progress report, seconds at most; a quitting app has exitWithin()
}

juce::File Separator::modelFile() const { return data.getChildFile ("Models/ggml-model-htdemucs-6s-f16.bin"); }
bool Separator::hasModel() const { return modelFile().getSize() == modelSize; }

int Separator::numWorkers()
{
    // Each needs 2 to 3.5 GB. Windows reports a little less memory than is installed, hence the extra GB.
    return juce::jlimit (1, 4, juce::jmin (juce::SystemStats::getNumCpus() / 3, (juce::SystemStats::getMemorySizeInMegabytes() + 1024) / 8192));
}

void Separator::start (State s, std::function<void()> work)
{
    if (current != State::idle)
        return;
    if (job != nullptr)
        job->stopThread (-1); // already past its last step
    cancelled = false;
    done = 0;
    current = s;
    job = std::make_unique<Job> (std::move (work));
    job->startThread (juce::Thread::Priority::low); // live playing comes first
}

void Separator::downloadModel()
{
    const juce::WeakReference<Separator> self (this);
    start (State::downloading, [this, self]
    {
        const auto error = download();
        juce::MessageManager::callAsync ([self, error]
        {
            if (auto* s = self.get())
            {
                s->current = State::idle;
                if (s->onDownloaded)
                    s->onDownloaded (error);
            }
        });
    });
}

void Separator::separate (const juce::File& song)
{
    const juce::WeakReference<Separator> self (this);
    start (State::separating, [this, self, song]
    {
        juce::Array<juce::File> stems;
        juce::String error;
        try
        {
            error = run (song, stems);
        }
        catch (const std::bad_alloc&)
        {
            error = tr (u8"메모리가 부족합니다.", u8"Not enough memory.");
        }
        if (cancelled)
            stems.clear(), error.clear();
        juce::MessageManager::callAsync ([self, stems, error]
        {
            if (auto* s = self.get())
            {
                s->current = State::idle;
                if (s->onFinished)
                    s->onFinished (stems, error);
            }
        });
    });
}

static juce::String diskError() { return tr (u8"파일을 쓸 수 없습니다. 디스크 공간과 권한을 확인해 주세요.", u8"Couldn't write the file. Please check the free disk space and permissions."); }

juce::String Separator::download()
{
    const auto offline = tr (u8"모델을 내려받지 못했습니다. 인터넷 연결을 확인해 주세요.", u8"Couldn't download the model. Please check the internet connection.");
    const auto target = modelFile();
    if (! target.getParentDirectory().createDirectory())
        return diskError();

    int status = 0;
    // Nothing about the user or this computer goes out: a generic agent, no cookies of ours, no parameters.
    const auto in = juce::URL (modelUrl).createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                                .withExtraHeaders ("User-Agent: Pedalo")
                                                                .withConnectionTimeoutMs (10000)
                                                                .withStatusCode (&status));
    if (in == nullptr || status != 200)
        return offline + (status != 0 ? " (HTTP " + juce::String (status) + ")" : juce::String());

    const juce::TemporaryFile temp (target);
    {
        juce::FileOutputStream out (temp.getFile());
        if (! out.openedOk())
            return diskError();
        juce::HeapBlock<char> buffer (1 << 16);
        juce::int64 got = 0;
        while (got <= modelSize)
        {
            if (cancelled)
                return {};
            const auto n = in->read (buffer, 1 << 16);
            if (n <= 0)
                break;
            if (! out.write (buffer, (size_t) n))
                return diskError();
            got += n;
            done = (float) got / (float) modelSize;
        }
        out.flush();
        if (out.getStatus().failed())
            return diskError();
        if (got != modelSize)
            return offline;
    }
    if (juce::SHA256 (temp.getFile()).toHexString() != modelSha256)
        return tr (u8"내려받은 모델 파일이 올바르지 않습니다. 다시 시도해 주세요.", u8"The downloaded model file isn't right. Please try again.");
    return temp.overwriteTargetFileWithTemporary() ? juce::String() : diskError();
}

namespace
{
struct Cancelled {};

struct Piece
{
    juce::AudioBuffer<float> in, out;
    std::atomic<float> progress { 0 };
    std::atomic<bool> finished { false };
    juce::String error;
};

/** The library divides by the standard deviation of the mono signal: nothing to find in a piece without one. */
bool silent (const juce::AudioBuffer<float>& in)
{
    const auto n = in.getNumSamples();
    double sum = 0, squares = 0;
    for (int i = 0; i < n; ++i)
    {
        const double m = 0.5 * (in.getSample (0, i) + in.getSample (1, i));
        sum += m;
        squares += m * m;
    }
    return n < 2 || (squares - sum * sum / n) / (n - 1) < 1e-12;
}

juce::Array<juce::File> stemFiles (const juce::File& folder)
{
    juce::Array<juce::File> files;
    for (auto* name : Separator::stemNames)
        files.add (folder.getChildFile (juce::String (name) + ".wav"));
    return files;
}
}

juce::String Separator::run (const juce::File& song, juce::Array<juce::File>& stems)
{
    const auto unreadable = tr (u8"이 파일은 열 수 없습니다.", u8"This file can't be opened.");
    if (! song.existsAsFile())
        return unreadable;

    // Named after the content too: a file that was changed is done again.
    const auto stemsFolder = data.getChildFile ("Stems");
    const auto folder = stemsFolder.getChildFile (juce::File::createLegalFileName (song.getFileNameWithoutExtension()) + "-"
                                                  + juce::SHA256 (song).toHexString().substring (0, 8));
    if (const auto files = stemFiles (folder); std::all_of (files.begin(), files.end(), [] (auto& f) { return f.existsAsFile(); }))
    {
        stems = files;
        return {};
    }

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (song));
    if (reader == nullptr || reader->sampleRate <= 0 || reader->lengthInSamples <= 0)
        return unreadable;
    if (reader->lengthInSamples > 15 * 60 * reader->sampleRate)
        return tr (u8"15분보다 긴 곡은 분리할 수 없습니다.", u8"Songs longer than 15 minutes can't be separated.");
    const auto total = (juce::int64) std::ceil ((double) reader->lengthInSamples * rate / reader->sampleRate);

    if (! stemsFolder.createDirectory())
        return diskError();
    if (const auto needed = total * 6 * 2 * 3 + (1 << 20); stemsFolder.getBytesFreeOnVolume() < needed)
        return tr (u8"디스크 공간이 부족합니다. 필요한 공간:", u8"Not enough disk space. Needed:") + " " + juce::String (needed / (1 << 20) + 1) + " MB";

    // Not left to the library: it exits the process on some malformed files.
    const auto damaged = tr (u8"분리 모델이 없거나 손상되었습니다. 다시 내려받아 주세요.", u8"The separation model is missing or damaged. Please download it again.");
    demucs::ModelPtr model;
    auto net = network;
    if (! net)
    {
        if (! hasModel() || juce::SHA256 (modelFile()).toHexString() != modelSha256)
            return damaged;
        if (cancelled)
            return {};
        model = demucs::load (modelFile().getFullPathName().toStdString());
        if (model == nullptr)
            return damaged;
        net = [m = model.get()] (const juce::AudioBuffer<float>& in, juce::AudioBuffer<float>& out, const std::function<void (float)>& progress)
        {
            demucs::separate (*m, in.getReadPointer (0), in.getReadPointer (1), in.getNumSamples(), out.getArrayOfWritePointers(), progress);
        };
    }

    // Written under another name, renamed when complete: an interrupted run never looks finished.
    const auto temp = folder.getSiblingFile (folder.getFileName() + ".part");
    temp.deleteRecursively();
    if (! temp.createDirectory())
        return diskError();
    const auto tempFiles = stemFiles (temp);
    std::vector<std::unique_ptr<juce::AudioFormatWriter>> writers;
    juce::WavAudioFormat wav;
    for (auto& f : tempFiles)
    {
        std::unique_ptr<juce::AudioFormatWriter> writer;
        if (std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (f); static_cast<juce::FileOutputStream&> (*stream).openedOk())
            writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (rate).withNumChannels (2).withBitsPerSample (24));
        writers.push_back (std::move (writer));
        if (writers.back() == nullptr)
        {
            writers.clear();
            temp.deleteRecursively();
            return diskError();
        }
    }
    const auto write = [&] (const juce::AudioBuffer<float>& b, int start, int n)
    {
        for (size_t s = 0; s < writers.size(); ++s)
        {
            const float* channels[] { b.getReadPointer ((int) s * 2, start), b.getReadPointer ((int) s * 2 + 1, start) };
            if (! writers[s]->writeFromFloatArrays (channels, 2, n))
                return false;
        }
        return true;
    };

    juce::AudioFormatReaderSource fileSource (reader.get(), false);
    juce::ResamplingAudioSource resampled (&fileSource, false, 2);
    resampled.setResamplingRatio (reader->sampleRate / rate);
    auto& source = reader->sampleRate == rate ? (juce::AudioSource&) fileSource : resampled;
    constexpr int block = 4096;
    source.prepareToPlay (block, rate);
    const auto read = [&] (juce::AudioBuffer<float>& into, int start, int n)
    {
        for (int pos = 0; pos < n; pos += block)
            source.getNextAudioBlock (juce::AudioSourceChannelInfo (&into, start + pos, juce::jmin (block, n - pos)));
    };

    // Pieces overlap and are crossfaded; a piece is needed while it reaches past the one before.
    const auto step = (int) (pieceSeconds * rate), overlap = (int) (overlapSeconds * rate);
    jassert (overlap > 0 && step >= overlap);
    int numPieces = 1;
    while ((juce::int64) numPieces * step + overlap < total)
        ++numPieces;

    std::atomic<bool> stop { false };
    juce::WaitableEvent wake;
    std::deque<std::unique_ptr<Piece>> pieces; // front: the next one to write. At most one per worker: memory stays bounded.
    juce::AudioBuffer<float> carry (2, overlap), tail (12, overlap), fade (12, overlap);
    juce::String error;
    const auto workers = numWorkers();
    juce::ThreadPool pool (juce::ThreadPoolOptions {}.withThreadName ("Separator worker").withNumberOfThreads (workers)
                                                     .withDesiredThreadPriority (juce::Thread::Priority::low));
    const auto joinWorkers = [&]
    {
        stop = true;
        pool.removeAllJobs (true, -1);
    };
    const juce::ScopeGuard joinOnThrow { joinWorkers }; // the jobs use everything above

    for (int k = 0, submitted = 0; k < numPieces && error.isEmpty() && ! cancelled; ++k)
    {
        for (; submitted < numPieces && submitted < k + workers; ++submitted)
        {
            const auto length = (int) juce::jmin ((juce::int64) step + overlap, total - (juce::int64) submitted * step);
            auto p = std::make_unique<Piece>();
            p->in.setSize (2, length);
            p->out.setSize (12, length);
            const auto fresh = submitted == 0 ? 0 : overlap;
            for (int c = 0; c < 2 && fresh > 0; ++c)
                p->in.copyFrom (c, 0, carry, c, 0, overlap);
            read (p->in, fresh, length - fresh);
            for (int c = 0; c < 2 && submitted + 1 < numPieces; ++c)
                carry.copyFrom (c, 0, p->in, c, length - overlap, overlap);

            pool.addJob ([&, p = p.get()]
            {
                try
                {
                    if (silent (p->in))
                        p->out.clear();
                    else
                        net (p->in, p->out, [&] (float f)
                        {
                            if (stop || cancelled)
                                throw Cancelled();
                            p->progress = juce::jlimit (0.0f, 1.0f, f);
                        });
                }
                catch (const Cancelled&) { p->error = "cancelled"; }
                catch (const std::bad_alloc&) { p->error = tr (u8"메모리가 부족합니다.", u8"Not enough memory."); }
                catch (const std::exception& e) { p->error = e.what(); }
                catch (...) { p->error = "?"; }
                p->finished = true;
                wake.signal();
            });
            pieces.push_back (std::move (p));
        }

        auto& p = *pieces.front();
        while (! p.finished && ! cancelled)
        {
            wake.wait (100);
            float running = 0;
            for (auto& q : pieces)
                running += q->finished ? 1.0f : q->progress.load();
            done = ((float) k + running) / (float) numPieces;
        }
        if (cancelled)
            break;
        if (p.error.isNotEmpty())
        {
            error = p.error;
            break;
        }

        const auto last = k + 1 == numPieces;
        if (k > 0)
        {
            for (int c = 0; c < 12; ++c)
                for (int i = 0; i < overlap; ++i)
                {
                    const auto w = ((float) i + 0.5f) / (float) overlap;
                    fade.setSample (c, i, tail.getSample (c, i) * (1 - w) + p.out.getSample (c, i) * w);
                }
        }
        const auto from = k == 0 ? 0 : overlap, to = last ? p.out.getNumSamples() : step;
        if ((k > 0 && ! write (fade, 0, overlap)) || ! write (p.out, from, to - from))
            error = diskError();
        for (int c = 0; c < 12 && ! last; ++c)
            tail.copyFrom (c, 0, p.out, c, step, overlap);
        pieces.pop_front();
    }

    joinWorkers();
    writers.clear(); // closes the files
    const auto complete = error.isEmpty() && ! cancelled
                          && std::all_of (tempFiles.begin(), tempFiles.end(), [&] (auto& f) { return f.getSize() >= total * 6; });
    if (complete)
    {
        folder.deleteRecursively(); // a leftover with files missing
        if (temp.moveFileTo (folder))
        {
            stems = stemFiles (folder);
            return {};
        }
    }
    temp.deleteRecursively();
    return cancelled ? juce::String() : error.isNotEmpty() ? error : diskError();
}
