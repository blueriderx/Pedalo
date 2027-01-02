#include "Player.h"
#include "Language.h"
#include <signalsmith-stretch/signalsmith-stretch.h>

namespace
{
constexpr int chunk = 1 << 16;
constexpr double fadeSeconds = 0.01; // at the loop's seam

juce::int16 toInt16 (float x) { return (juce::int16) juce::jlimit (-32768, 32767, juce::roundToInt (x * 32768.0f)); }

/** Reads the files at the engine's rate. Returns an error, or an empty string. */
template <typename Song>
juce::String readSong (const juce::Array<juce::File>& files, double rate, Song& song)
{
    if (files.isEmpty() || files.size() > 6)
        return tr (u8"백킹트랙은 파일 1~6개입니다.", u8"A backing track is one to six files.");
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    song.sampleRate = rate;
    for (const auto& file : files)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        if (reader == nullptr || reader->sampleRate <= 0)
            return tr (u8"열 수 없는 파일입니다: ", u8"Can't open this file: ") + file.getFileName();
        if ((double) reader->lengthInSamples / reader->sampleRate > 15 * 60)
            return tr (u8"15분이 넘는 곡은 열 수 없습니다: ", u8"Songs longer than 15 minutes can't be opened: ") + file.getFileName();

        const auto frames = (juce::int64) std::ceil ((double) reader->lengthInSamples * rate / reader->sampleRate);
        auto& data = song.data.emplace_back ((size_t) frames * 2, (juce::int16) 0);
        juce::AudioBuffer<float> buffer (2, chunk);
        const auto store = [&] (juce::int64 at, int n)
        {
            for (int i = 0; i < n; ++i)
                for (int ch = 0; ch < 2; ++ch)
                    data[(size_t) (at + i) * 2 + (size_t) ch] = toInt16 (buffer.getSample (ch, i));
        };
        if (reader->sampleRate == rate)
            for (juce::int64 at = 0; at < frames; at += chunk)
            {
                const auto n = (int) juce::jmin ((juce::int64) chunk, frames - at);
                if (! reader->read (&buffer, 0, n, at, true, true))
                    return tr (u8"파일을 읽지 못했습니다: ", u8"Couldn't read the file: ") + file.getFileName();
                store (at, n);
            }
        else
        {
            juce::AudioFormatReaderSource source (reader.get(), false);
            juce::ResamplingAudioSource resampler (&source, false, 2);
            resampler.setResamplingRatio (reader->sampleRate / rate);
            resampler.prepareToPlay (chunk, rate);
            for (juce::int64 at = 0; at < frames; at += chunk)
            {
                const auto n = (int) juce::jmin ((juce::int64) chunk, frames - at);
                resampler.getNextAudioBlock (juce::AudioSourceChannelInfo (&buffer, 0, n));
                store (at, n);
            }
        }
        song.length = juce::jmax (song.length, frames);
    }
    for (auto& data : song.data)
        data.resize ((size_t) song.length * 2, 0);
    return {};
}

/** What each track gets: its level, the player's level, and the mutes and solos. */
std::array<float, Player::maxTracks> gainsOf (const std::array<Track, Player::maxTracks>& tracks, float masterDb, bool allMuted)
{
    const auto master = allMuted ? 0.0f : juce::Decibels::decibelsToGain (masterDb);
    const auto anySolo = std::any_of (tracks.begin(), tracks.end(), [] (const Track& t) { return t.soloed.load (std::memory_order_relaxed); });
    std::array<float, Player::maxTracks> g {};
    for (size_t t = 0; t < g.size(); ++t)
    {
        const auto audible = anySolo ? tracks[t].soloed.load (std::memory_order_relaxed) : ! tracks[t].muted.load (std::memory_order_relaxed);
        g[t] = audible ? master * juce::Decibels::decibelsToGain (tracks[t].gainDb.load (std::memory_order_relaxed)) : 0.0f;
    }
    return g;
}
}

Player::Player() = default;

Player::~Player()
{
    cancelPendingUpdate();
    live = nullptr;
    for (auto& t : liveTakes)
        t = nullptr;
    liveDi = nullptr;
    while (busy)
        juce::Thread::yield();
}

int Player::numTracks() const { return song != nullptr ? (int) song->data.size() : 0; }
double Player::length() const { return song != nullptr ? (double) song->length / song->sampleRate : 0.0; }
float Player::pace() const { return song == nullptr ? 1.0f : recordingLane >= 0 ? recordingSpeed.load() : speed.load(); }

double Player::totalLength() const
{
    auto total = length();
    for (int lane = 0; lane < numGuitars; ++lane)
        if (const auto t = take (lane))
            total = juce::jmax (total, t->start + t->length);
    return total;
}

std::optional<Player::TakeInfo> Player::take (int lane) const
{
    const auto& t = takes[(size_t) lane];
    if (t == nullptr)
        return {};
    return TakeInfo { t->file, t->start, (double) t->length / t->sampleRate * t->speed, t->speed };
}

void Player::beginTake (int lane, bool wait)
{
    recordingSpeed = pace();
    recordingLane = lane;
    playing = ! wait;
}

void Player::endTake()
{
    playing = false;
    recordingLane = -1;
}

void Player::loadTake (int lane, const juce::File& wav, double startSeconds, float speedThen, std::function<void (juce::String)> done)
{
    const auto ticket = ++takeTickets[(size_t) lane];
    juce::Thread::launch ([=, this, sr = rate.load(), weak = std::weak_ptr<bool> (alive)]
    {
        Song read;
        const auto error = readSong ({ wav }, sr, read);
        auto next = std::make_shared<Take>();
        if (error.isEmpty())
        {
            next->data = std::move (read.data[0]);
            next->length = read.length;
        }
        next->sampleRate = sr;
        next->start = startSeconds;
        next->speed = speedThen;
        next->file = wav;
        juce::MessageManager::callAsync ([=, this]
        {
            if (weak.lock() == nullptr || ticket != takeTickets[(size_t) lane])
                return; // gone, or a newer take replaced this one
            if (error.isEmpty())
                publishTake (lane, next);
            if (done)
                done (error);
            if (error.isEmpty() && next->sampleRate != rate)
                triggerAsyncUpdate(); // it changed while the file was being read
        });
    });
}

void Player::clearTake (int lane)
{
    ++takeTickets[(size_t) lane];
    if (laneReamped() == lane)
        stopReamp();
    publishTake (lane, nullptr);
}

juce::String Player::readMono (const juce::File& file, double rate, std::vector<float>& x)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->sampleRate <= 0)
        return tr (u8"열 수 없는 파일입니다: ", u8"Can't open this file: ") + file.getFileName();
    if ((double) reader->lengthInSamples / reader->sampleRate > maxSeconds)
        return tr (u8"15분이 넘는 녹음은 열 수 없습니다: ", u8"Recordings longer than 15 minutes can't be opened: ") + file.getFileName();
    x.resize ((size_t) std::ceil ((double) reader->lengthInSamples * rate / reader->sampleRate));
    juce::AudioFormatReaderSource source (reader.get(), false);
    juce::ResamplingAudioSource resampler (&source, false, 2);
    resampler.setResamplingRatio (reader->sampleRate / rate);
    resampler.prepareToPlay (chunk, rate);
    juce::AudioBuffer<float> buffer (2, chunk);
    const auto same = reader->sampleRate == rate; // then the samples stay as they are
    for (size_t at = 0; at < x.size(); at += chunk)
    {
        const auto n = (int) juce::jmin ((size_t) chunk, x.size() - at);
        if (! same)
            resampler.getNextAudioBlock (juce::AudioSourceChannelInfo (&buffer, 0, n));
        else if (! reader->read (&buffer, 0, n, (juce::int64) at, true, true))
            return tr (u8"파일을 읽지 못했습니다: ", u8"Couldn't read the file: ") + file.getFileName();
        for (int i = 0; i < n; ++i)
            x[at + (size_t) i] = 0.5f * (buffer.getSample (0, i) + buffer.getSample (1, i)); // a mono file fills both
    }
    return {};
}

void Player::reamp (int lane, const juce::File& file, std::function<void (juce::String)> done)
{
    if (const auto t = take (lane))
        loadDi (lane, file, t->start, t->speed, std::move (done));
}

void Player::loadDi (int lane, const juce::File& file, double start, float speedThen, std::function<void (juce::String)> done)
{
    juce::Thread::launch ([=, this, sr = rate.load(), ticket = ++diTicket, weak = std::weak_ptr<bool> (alive)]
    {
        auto next = std::make_shared<Di>();
        const auto error = readMono (file, sr, next->data);
        next->sampleRate = sr;
        next->start = start;
        next->speed = speedThen;
        next->lane = lane;
        next->file = file;
        juce::MessageManager::callAsync ([=, this]
        {
            if (weak.lock() == nullptr || ticket != diTicket)
                return;
            if (error.isEmpty())
                publishDi (next);
            if (done)
                done (error);
            if (error.isEmpty() && next->sampleRate != rate)
                triggerAsyncUpdate();
        });
    });
}

void Player::stopReamp()
{
    ++diTicket;
    publishDi (nullptr);
}

void Player::publishDi (std::shared_ptr<Di> next)
{
    liveDi = next.get();
    while (busy) // as in publish()
        juce::Thread::yield();
    di = std::move (next);
}

void Player::publishTake (int lane, std::shared_ptr<Take> next)
{
    liveTakes[(size_t) lane] = next.get();
    while (busy) // as in publish()
        juce::Thread::yield();
    takes[(size_t) lane] = std::move (next);
}

std::vector<float> Player::takeOverview (int lane, int points) const
{
    std::vector<float> peaks ((size_t) juce::jmax (0, points), 0.0f);
    if (const auto& t = takes[(size_t) lane]; t != nullptr && points > 0)
        for (juce::int64 f = 0; f < t->length; ++f)
        {
            auto& p = peaks[(size_t) (f * points / t->length)];
            p = juce::jmax (p, std::abs ((float) t->data[(size_t) f * 2]) / 32768.0f, std::abs ((float) t->data[(size_t) f * 2 + 1]) / 32768.0f);
        }
    return peaks;
}

void Player::setLoop (double a, double b)
{
    if (! (b > a) || a < 0)
        return;
    loopStart = a;
    loopEnd = b;
    passes = 0;
}

void Player::load (const juce::Array<juce::File>& list, std::function<void (juce::String)> done)
{
    const auto reload = list == loadedFiles && song != nullptr;
    const auto ticket = ++generation;
    ++loading;
    lastDone = done;
    juce::Thread::launch ([list, reload, ticket, done, sr = rate.load(), weak = std::weak_ptr<bool> (alive), this]
    {
        auto next = std::make_shared<Song>();
        auto error = readSong (list, sr, *next);
        juce::MessageManager::callAsync ([=, this, next = std::move (next)]
        {
            if (weak.lock() == nullptr)
                return;
            --loading;
            if (ticket != generation)
                return; // a newer load replaced this one
            if (error.isEmpty())
            {
                const auto at = position();
                publish (next);
                loadedFiles = list;
                for (int t = 0; t < maxTracks; ++t)
                {
                    auto& track = tracks[(size_t) t];
                    track.name = t < list.size() ? list[t].getFileNameWithoutExtension() : juce::String();
                    if (! reload)
                    {
                        track.gainDb = 0;
                        track.muted = false;
                        track.soloed = false;
                    }
                }
                seek (reload ? at : 0.0);
                if (! reload)
                {
                    clearLoop();
                    playing = false;
                    analyse();
                }
            }
            if (done)
                done (error);
        });
    });
}

void Player::unload()
{
    ++generation;
    playing = false;
    publish (nullptr);
    ++analysisTicket;
    analysing = false;
    found = {};
    loadedFiles.clear();
    for (auto& t : tracks)
        t.name.clear();
    clearLoop();
    seek (0);
}

/** Tempo and key, in the background; the song can be played meanwhile. */
void Player::analyse()
{
    found = {};
    analysing = true;
    std::vector<bool> drums;
    for (int t = 0; t < numTracks(); ++t)
        drums.push_back (tracks[(size_t) t].name.containsIgnoreCase ("drum") || tracks[(size_t) t].name.contains (juce::String (juce::CharPointer_UTF8 ("\xeb\x93\x9c\xeb\x9f\xbc")))); // "drum" in Korean
    juce::Thread::launch ([this, s = song, drums, ticket = ++analysisTicket, weak = std::weak_ptr<bool> (alive)]
    {
        // Down to about 11 kHz, through a windowed sinc
        const auto step = juce::jmax (1, juce::roundToInt (s->sampleRate / 11025));
        std::vector<float> taps ((size_t) step * 16 + 1);
        const auto middle = (double) (taps.size() - 1) / 2;
        for (size_t i = 0; i < taps.size(); ++i)
        {
            const auto x = ((double) i - middle) * 0.9 / step * juce::MathConstants<double>::pi;
            taps[i] = (float) ((x == 0 ? 1 : std::sin (x) / x) * (0.5 + 0.5 * std::cos (juce::MathConstants<double>::pi * ((double) i - middle) / (middle + 1))) * 0.9 / step);
        }
        const auto down = [&] (bool withDrums)
        {
            std::vector<float> whole ((size_t) s->length, 0.0f), x;
            for (size_t t = 0; t < s->data.size(); ++t)
                if (withDrums || ! drums[t])
                    for (size_t f = 0; f < whole.size(); ++f)
                        whole[f] += ((float) s->data[t][f * 2] + (float) s->data[t][f * 2 + 1]) / 65536.0f;
            for (size_t at = 0; at + taps.size() <= whole.size(); at += (size_t) step)
            {
                float v = 0;
                for (size_t i = 0; i < taps.size(); ++i)
                    v += taps[i] * whole[at + i];
                x.push_back (v);
            }
            return x;
        };
        const auto mix = down (true);
        const auto someDrums = std::find (drums.begin(), drums.end(), true) != drums.end() && drums.size() > 1;
        const auto result = SongAnalysis::of (mix, someDrums ? down (false) : mix, s->sampleRate / step);
        juce::MessageManager::callAsync ([=, this]
        {
            if (weak.lock() == nullptr || ticket != analysisTicket)
                return; // gone, or another song came
            found = result;
            analysing = false;
        });
    });
}

void Player::publish (std::shared_ptr<Song> next)
{
    live = next.get();
    while (busy) // the audio thread may still be reading the old one
        juce::Thread::yield();
    song = std::move (next);
}

void Player::handleAsyncUpdate()
{
    if (song != nullptr && song->sampleRate != rate && ! loadedFiles.isEmpty())
        load (loadedFiles, lastDone);
    for (int lane = 0; lane < numGuitars; ++lane)
        if (const auto t = takes[(size_t) lane]; t != nullptr && t->sampleRate != rate)
            loadTake (lane, t->file, t->start, t->speed, {});
    if (const auto d = di; d != nullptr && d->sampleRate != rate)
        loadDi (d->lane, d->file, d->start, d->speed, {});
}

std::vector<float> Player::overview (int points) const
{
    std::vector<float> peaks ((size_t) juce::jmax (0, points), 0.0f);
    if (song == nullptr || points <= 0 || song->length == 0)
        return peaks;
    for (juce::int64 f = 0; f < song->length; ++f)
    {
        float l = 0, r = 0;
        for (auto& data : song->data)
        {
            l += data[(size_t) f * 2] / 32768.0f;
            r += data[(size_t) f * 2 + 1] / 32768.0f;
        }
        auto& p = peaks[(size_t) (f * points / song->length)];
        p = juce::jmax (p, std::abs (l), std::abs (r));
    }
    return peaks;
}

void Player::exportMix (const juce::File& wav, std::function<void (juce::String)> done) const
{
    if (song == nullptr)
    {
        done (tr (u8"불러온 백킹트랙이 없습니다.", u8"No backing track is loaded."));
        return;
    }
    juce::Thread::launch ([wav, done, s = song, g = gainsOf (tracks, gainDb, songMuted)]
    {
        juce::String error;
        wav.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = wav.createOutputStream();
        auto writer = stream == nullptr ? nullptr
                    : juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (s->sampleRate).withNumChannels (2).withBitsPerSample (24));
        if (writer == nullptr)
            error = tr (u8"파일을 쓸 수 없습니다: ", u8"Can't write the file: ") + wav.getFullPathName();
        juce::AudioBuffer<float> buffer (2, chunk);
        for (juce::int64 at = 0; error.isEmpty() && at < s->length; at += chunk)
        {
            const auto n = (int) juce::jmin ((juce::int64) chunk, s->length - at);
            buffer.clear();
            for (size_t t = 0; t < s->data.size(); ++t)
                for (int i = 0; i < n; ++i)
                    for (int ch = 0; ch < 2; ++ch)
                        buffer.getWritePointer (ch)[i] += s->data[t][(size_t) (at + i) * 2 + (size_t) ch] * (g[t] / 32768.0f);
            if (! writer->writeFromAudioSampleBuffer (buffer, 0, n))
                error = tr (u8"파일을 쓰다 실패했습니다. 디스크 공간을 확인하세요.", u8"Writing the file failed. Check the free disk space.");
        }
        writer.reset();
        juce::MessageManager::callAsync ([done, error] { if (done) done (error); });
    });
}

void Player::exportTimeline (const juce::File& wav, double from, double to, std::function<void (juce::String)> done) const
{
    // A player of its own goes through the same steps as the one that is heard
    auto p = std::make_shared<Player>();
    p->song = song;
    p->live = song.get();
    p->speed = speed.load();
    p->semitones = semitones.load();
    p->gainDb = gainDb.load();
    p->songMuted = songMuted.load();
    const auto copy = [] (const Track& a, Track& b) { b.gainDb = a.gainDb.load(); b.muted = a.muted.load(); b.soloed = a.soloed.load(); };
    for (size_t t = 0; t < tracks.size(); ++t)
        copy (tracks[t], p->tracks[t]);
    for (size_t lane = 0; lane < guitars.size(); ++lane)
    {
        copy (guitars[lane], p->guitars[lane]);
        p->takes[lane] = takes[lane];
        p->liveTakes[lane] = takes[lane].get();
    }
    const auto sr = rate.load();
    p->prepare (sr, 512);
    p->seek (from);
    float none = 0;
    p->process (&none, &none, 0); // not playing yet: goes there, with the levels where they belong
    p->play();
    juce::Thread::launch ([wav, done, p, sr, total = (juce::int64) std::llround ((to - from) / pace() * sr)]
    {
        juce::String error;
        wav.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = wav.createOutputStream();
        auto writer = stream == nullptr ? nullptr
                    : juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2).withBitsPerSample (24));
        if (writer == nullptr)
            error = tr (u8"파일을 쓸 수 없습니다: ", u8"Can't write the file: ") + wav.getFullPathName();
        juce::AudioBuffer<float> buffer (2, 512);
        for (juce::int64 at = 0; error.isEmpty() && at < total; at += 512)
        {
            const auto n = (int) juce::jmin ((juce::int64) 512, total - at);
            buffer.clear();
            p->process (buffer.getWritePointer (0), buffer.getWritePointer (1), n);
            if (! writer->writeFromAudioSampleBuffer (buffer, 0, n))
                error = tr (u8"파일을 쓰다 실패했습니다. 디스크 공간을 확인하세요.", u8"Writing the file failed. Check the free disk space.");
        }
        writer.reset();
        juce::MessageManager::callAsync ([done, error, p] { if (done) done (error); });
    });
}

//==============================================================================
void Player::prepare (double sampleRate, int maxBlock)
{
    rate = sampleRate;
    if (stretch == nullptr)
        stretch = std::make_unique<Stretch>();
    stretch->presetDefault (2, (float) sampleRate, true); // split: the work of each FFT spread over its interval, no spikes
    const auto seekFrames = stretch->outputSeekLength (1.5f) + 16;
    input.setSize (2, juce::jmax (seekFrames, (int) std::ceil (maxBlock * 1.5) + 2));
    output.setSize (2, maxBlock);
    stretching = false;

    busy = true;
    if (const auto* s = live.load(); s != nullptr && s->sampleRate != sampleRate)
        triggerAsyncUpdate();
    for (auto& t : liveTakes)
        if (const auto* x = t.load(); x != nullptr && x->sampleRate != sampleRate)
            triggerAsyncUpdate();
    if (const auto* d = liveDi.load(); d != nullptr && d->sampleRate != sampleRate)
        triggerAsyncUpdate();
    diNext = diBefore = nowhere;
    busy = false;
}

void Player::mix (juce::int64 f, float& l, float& r) const noexcept
{
    l = r = 0;
    if (takesInMix) // here they go through the loop's seam like the song
        for (size_t lane = 0; lane < playingTakes.size(); ++lane)
            if (const auto* t = playingTakes[lane]; t != nullptr && t->speed == 1.0f)
                if (const auto at = f - (juce::int64) std::llround (t->start * t->sampleRate); at >= 0 && at < t->length)
                {
                    l += t->data[(size_t) at * 2] * (takeGains[lane] / 32768.0f);
                    r += t->data[(size_t) at * 2 + 1] * (takeGains[lane] / 32768.0f);
                }
    if (playingSong == nullptr || f < 0 || f >= playingSong->length)
        return;
    for (size_t t = 0; t < playingSong->data.size(); ++t)
    {
        const auto* d = playingSong->data[t].data() + f * 2;
        l += d[0] * (gains[t] / 32768.0f);
        r += d[1] * (gains[t] / 32768.0f);
    }
}

void Player::read (juce::int64& f, int n, float* l, float* r) noexcept
{
    const auto sr = rate.load (std::memory_order_relaxed);
    const auto a = (juce::int64) (loopStart.load (std::memory_order_relaxed) * sr);
    const auto b = juce::jmin (juce::jmax (playingSong != nullptr ? playingSong->length : 0, endOfTakes (sr)), (juce::int64) (loopEnd.load (std::memory_order_relaxed) * sr));
    const auto looping = b > a && recordingLane.load (std::memory_order_relaxed) < 0;
    const auto fade = looping ? juce::jmin ((juce::int64) (fadeSeconds * sr), (b - a) / 2) : 0;
    for (int i = 0; i < n; ++i)
    {
        if (looping && (f >= b || f < a))
        {
            if (f >= b)
                passes.fetch_add (1, std::memory_order_relaxed);
            tail = f; // what played before the jump fades out while the loop's start fades in
            tailDone = 0;
            f = a;
        }
        mix (f, l[i], r[i]);
        if (tail >= 0 && tailDone < fade)
        {
            float tl, tr;
            mix (tail++, tl, tr);
            const auto t = (float) ++tailDone / (float) (fade + 1);
            l[i] = l[i] * t + tl * (1 - t);
            r[i] = r[i] * t + tr * (1 - t);
        }
        else
            tail = -1;
        ++f;
    }
}

void Player::updateGains() noexcept
{
    targets = gainsOf (tracks, gainDb.load (std::memory_order_relaxed), songMuted.load (std::memory_order_relaxed));
    const auto* again = liveDi.load();
    const auto from = punchFrom.load (std::memory_order_relaxed), to = punchTo.load (std::memory_order_relaxed), at = positionSeconds.load (std::memory_order_relaxed);
    const auto recorded = to > from && (at < from || at >= to) ? -1 : recordingLane.load (std::memory_order_relaxed);
    for (int lane = 0; lane < numGuitars; ++lane)
    {
        auto& g = guitars[(size_t) lane];
        takeTargets[(size_t) lane] = g.muted.load (std::memory_order_relaxed) || lane == recorded || (again != nullptr && again->lane == lane)
                                         ? 0.0f : juce::Decibels::decibelsToGain (g.gainDb.load (std::memory_order_relaxed));
    }
}

juce::int64 Player::endOfTakes (double sr) const noexcept
{
    juce::int64 end = 0;
    for (auto* t : playingTakes)
        if (t != nullptr)
            end = juce::jmax (end, (juce::int64) std::ceil (t->start * sr + (double) t->length * t->speed));
    return end;
}

/** Beside the stretcher: n frames of each take, `at` being the song's position in frames. */
void Player::addTakes (double at, float speedNow, float* l, float* r, int n) noexcept
{
    for (size_t lane = 0; lane < playingTakes.size(); ++lane)
    {
        const auto* t = playingTakes[lane];
        const auto from = takeGains[lane], to = takeTargets[lane];
        takeGains[lane] = to;
        if (t == nullptr || std::abs (t->speed - speedNow) > 1.0e-4f)
            continue;
        const auto add = [&] (juce::int64 start, float g0, float g1)
        {
            for (int i = 0; i < n; ++i)
                if (const auto f = start + i; f >= 0 && f < t->length)
                {
                    const auto g = (g0 + (g1 - g0) * (float) (i + 1) / (float) n) / 32768.0f;
                    l[i] += t->data[(size_t) f * 2] * g;
                    r[i] += t->data[(size_t) f * 2 + 1] * g;
                }
        };
        // The song's position moves in whole frames and so wobbles by a few of the take's: go on evenly unless it jumped.
        const auto wanted = (juce::int64) std::llround ((at - t->start * t->sampleRate) / t->speed);
        if (std::abs (wanted - takeNext[lane]) <= 64)
            add (takeNext[lane], from, to);
        else
        {
            add (takeNext[lane], from, 0);
            add (wanted, 0, to);
            takeNext[lane] = wanted;
        }
        takeNext[lane] += n;
    }
}

bool Player::readDi (float* x, int n) noexcept
{
    busy = true;
    const auto* d = liveDi.load();
    const auto* s = live.load();
    const auto sr = rate.load (std::memory_order_relaxed);
    const auto paceNow = s == nullptr ? 1.0 : (double) juce::jlimit (0.25f, 1.5f, speed.load (std::memory_order_relaxed));
    if (d == nullptr || d->sampleRate != sr || ! playing.load (std::memory_order_relaxed) || recordingLane.load (std::memory_order_relaxed) >= 0
        || std::abs (paceNow - d->speed) > 1.0e-4)
    {
        const auto ending = diNext != nowhere && d != nullptr && d->sampleRate == sr;
        if (ending) // one short fade, so that the amp gets no click
            for (int i = 0, length = juce::jmin (n, (int) (0.003 * sr)); i < n; ++i, ++diNext)
                x[i] = i < length && diNext >= 0 && diNext < (juce::int64) d->data.size() ? d->data[(size_t) diNext] * (1 - (float) i / (float) length) : 0.0f;
        diNext = diBefore = nowhere;
        diFade = 0;
        busy = false;
        return ending;
    }

    // Where process() is going to be, in frames of the song
    const auto wantedSeconds = seekTo.load (std::memory_order_relaxed);
    auto at = std::round ((wantedSeconds >= 0 ? wantedSeconds : positionSeconds.load (std::memory_order_relaxed)) * sr);
    const auto total = juce::jmax (s != nullptr ? s->length : 0, endOfTakes (sr));
    const auto a = std::floor (loopStart.load (std::memory_order_relaxed) * sr), b = juce::jmin ((double) total, std::floor (loopEnd.load (std::memory_order_relaxed) * sr));
    const auto looping = b > a;
    if (looping && (at < a || at >= b))
        at = a;
    at += diAhead.load (std::memory_order_relaxed) * paceNow;
    while (looping && at >= b)
        at -= b - a;

    const auto fadeLength = juce::jmax (1, (int) (0.003 * sr));
    const auto sample = [d] (juce::int64 f) { return f >= 0 && f < (juce::int64) d->data.size() ? d->data[(size_t) f] : 0.0f; };
    for (int i = 0; i < n;)
    {
        auto count = n - i;
        if (looping)
            count = juce::jlimit (1, count, (int) juce::jmin (1.0e9, std::ceil ((b - at) / paceNow)));
        // At another speed the position wobbles by a few frames: go on evenly unless it jumped
        if (const auto wanted = (juce::int64) std::llround ((at - std::round (d->start * sr)) / d->speed); diNext == nowhere || std::abs (wanted - diNext) > 64)
        {
            diBefore = diNext;
            diFade = fadeLength;
            diNext = wanted;
        }
        for (const auto end = i + count; i < end; ++i)
        {
            x[i] = sample (diNext++);
            if (diFade > 0)
            {
                const auto old = (float) diFade-- / (float) (fadeLength + 1);
                x[i] += (sample (diBefore++) - x[i]) * old;
            }
        }
        at = looping ? a : at + count * paceNow;
    }
    busy = false;
    return true;
}

bool Player::process (float* l, float* r, int n) noexcept
{
    busy = true;
    const auto* s = live.load();
    if (s != playingSong)
    {
        playingSong = s;
        stretching = false;
        updateGains();
        gains = targets;
    }
    const auto sr = rate.load (std::memory_order_relaxed);
    for (size_t lane = 0; lane < playingTakes.size(); ++lane)
    {
        const auto* t = liveTakes[lane].load();
        playingTakes[lane] = t != nullptr && t->sampleRate == sr ? t : nullptr; // else it is being read again
    }
    const auto recordingNow = recordingLane.load (std::memory_order_relaxed) >= 0;
    const auto total = juce::jmax (s != nullptr ? s->length : 0, endOfTakes (sr));
    if (const auto to = seekTo.exchange (-1.0); to >= 0)
    {
        frame = juce::jlimit ((juce::int64) 0, total, (juce::int64) std::llround (to * sr));
        stretching = false;
        tail = -1;
        positionSeconds = (double) frame / sr;
    }
    startOfBlock = positionSeconds.load (std::memory_order_relaxed);
    if (total == 0 && ! recordingNow)
        playing = false;
    if ((s != nullptr && s->sampleRate != sr) || ! playing.load (std::memory_order_relaxed) || stretch == nullptr)
    {
        updateGains();
        takeGains = takeTargets;
        busy = false;
        return false;
    }

    // Move the levels to their new values over one block; the reads below use gains, so step them in slices.
    updateGains();
    const auto from = gains;
    const auto fromTakes = takeGains;
    const auto slices = juce::jmax (1, n / 16);
    const auto sliceLength = (n + slices - 1) / slices;

    const auto pace = s == nullptr ? 1.0f : juce::jlimit (0.25f, 1.5f, (recordingNow ? recordingSpeed : speed).load (std::memory_order_relaxed));
    const auto shift = s == nullptr ? 0.0f : juce::jlimit (-12.0f, 12.0f, semitones.load (std::memory_order_relaxed));
    auto *outL = output.getWritePointer (0), *outR = output.getWritePointer (1);
    if (pace == 1.0f && shift == 0.0f)
    {
        stretching = false;
        takesInMix = true;
        for (int pos = 0, k = 0; pos < n; pos += sliceLength, ++k)
        {
            for (size_t t = 0; t < gains.size(); ++t)
                gains[t] = from[t] + (targets[t] - from[t]) * (float) (k + 1) / (float) slices;
            for (size_t t = 0; t < takeGains.size(); ++t)
                takeGains[t] = fromTakes[t] + (takeTargets[t] - fromTakes[t]) * (float) (k + 1) / (float) slices;
            read (frame, juce::jmin (sliceLength, n - pos), outL + pos, outR + pos);
        }
    }
    else
    {
        gains = targets;
        takesInMix = false;
        auto* const* in = input.getArrayOfWritePointers();
        if (! stretching || shift != lastSemitones)
        {
            stretch->setTransposeSemitones (shift);
            lastSemitones = shift;
        }
        if (! stretching)
        {
            // Start from here without a run-in: the stretcher gets the audio just before and after this point.
            stretch->reset();
            const auto seekFrames = juce::jmin (stretch->outputSeekLength (pace), input.getNumSamples());
            read (frame, seekFrames, in[0], in[1]);
            stretch->outputSeek (in, seekFrames);
            stretching = true;
            owed = 0;
            takeNext.fill (-((juce::int64) 1 << 40)); // nowhere: each take fades in where it belongs
        }
        owed += n * (double) pace;
        const auto m = juce::jmin ((int) owed, input.getNumSamples());
        owed -= m;
        read (frame, m, in[0], in[1]);
        stretch->process (in, m, output.getArrayOfWritePointers(), n);
        addTakes (startOfBlock * sr, pace, outL, outR, n);
    }
    for (int i = 0; i < n; ++i)
    {
        l[i] += outL[i];
        r[i] += outR[i];
    }

    // The stretcher reads ahead of what it plays.
    auto heard = stretching ? frame - (juce::int64) stretch->outputSeekLength (pace) : frame;
    if (const auto a = (juce::int64) (loopStart.load() * sr), b = (juce::int64) (loopEnd.load() * sr); b > a && heard < a && ! recordingNow)
        heard += b - a;
    if (heard >= total && ! hasLoop() && ! recordingNow)
    {
        playing = false;
        frame = heard = 0;
        stretching = false;
    }
    positionSeconds = (double) juce::jmax ((juce::int64) 0, heard) / sr;
    busy = false;
    return true;
}
