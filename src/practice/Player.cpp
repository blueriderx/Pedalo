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
std::array<float, Player::maxTracks> gainsOf (const std::array<Track, Player::maxTracks>& tracks, float masterDb)
{
    const auto master = juce::Decibels::decibelsToGain (masterDb);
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
    while (busy)
        juce::Thread::yield();
}

int Player::numTracks() const { return song != nullptr ? (int) song->data.size() : 0; }
double Player::length() const { return song != nullptr ? (double) song->length / song->sampleRate : 0.0; }

void Player::setLoop (double a, double b)
{
    if (! (b > a) || a < 0)
        return;
    loopStart = a;
    loopEnd = b;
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
    loadedFiles.clear();
    for (auto& t : tracks)
        t.name.clear();
    clearLoop();
    seek (0);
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
    juce::Thread::launch ([wav, done, s = song, g = gainsOf (tracks, gainDb)]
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
    busy = false;
}

void Player::mix (juce::int64 f, float& l, float& r) const noexcept
{
    l = r = 0;
    if (f < 0 || f >= playingSong->length)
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
    const auto sr = playingSong->sampleRate;
    const auto a = (juce::int64) (loopStart.load (std::memory_order_relaxed) * sr);
    const auto b = juce::jmin (playingSong->length, (juce::int64) (loopEnd.load (std::memory_order_relaxed) * sr));
    const auto looping = b > a;
    const auto fade = looping ? juce::jmin ((juce::int64) (fadeSeconds * sr), (b - a) / 2) : 0;
    for (int i = 0; i < n; ++i)
    {
        if (looping && (f >= b || f < a))
        {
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

void Player::updateGains() noexcept { targets = gainsOf (tracks, gainDb.load (std::memory_order_relaxed)); }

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
    if (const auto to = seekTo.exchange (-1.0); to >= 0 && s != nullptr)
    {
        frame = juce::jlimit ((juce::int64) 0, s->length, (juce::int64) (to * s->sampleRate));
        stretching = false;
        tail = -1;
        positionSeconds = (double) frame / s->sampleRate;
    }
    if (s == nullptr || s->sampleRate != rate.load (std::memory_order_relaxed) || ! playing.load (std::memory_order_relaxed) || stretch == nullptr)
    {
        busy = false;
        return false;
    }

    // Move the levels to their new values over one block; the reads below use gains, so step them in slices.
    updateGains();
    const auto from = gains;
    const auto slices = juce::jmax (1, n / 16);
    const auto sliceLength = (n + slices - 1) / slices;

    const auto pace = juce::jlimit (0.25f, 1.5f, speed.load (std::memory_order_relaxed));
    const auto shift = juce::jlimit (-12.0f, 12.0f, semitones.load (std::memory_order_relaxed));
    auto *outL = output.getWritePointer (0), *outR = output.getWritePointer (1);
    if (pace == 1.0f && shift == 0.0f)
    {
        stretching = false;
        for (int pos = 0, k = 0; pos < n; pos += sliceLength, ++k)
        {
            for (size_t t = 0; t < gains.size(); ++t)
                gains[t] = from[t] + (targets[t] - from[t]) * (float) (k + 1) / (float) slices;
            read (frame, juce::jmin (sliceLength, n - pos), outL + pos, outR + pos);
        }
    }
    else
    {
        gains = targets;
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
        }
        owed += n * (double) pace;
        const auto m = juce::jmin ((int) owed, input.getNumSamples());
        owed -= m;
        read (frame, m, in[0], in[1]);
        stretch->process (in, m, output.getArrayOfWritePointers(), n);
    }
    for (int i = 0; i < n; ++i)
    {
        l[i] += outL[i];
        r[i] += outR[i];
    }

    // The stretcher reads ahead of what it plays.
    auto heard = stretching ? frame - (juce::int64) stretch->outputSeekLength (pace) : frame;
    if (const auto a = (juce::int64) (loopStart.load() * s->sampleRate), b = (juce::int64) (loopEnd.load() * s->sampleRate); b > a && heard < a)
        heard += b - a;
    if (heard >= s->length && ! hasLoop())
    {
        playing = false;
        frame = heard = 0;
        stretching = false;
    }
    positionSeconds = (double) juce::jmax ((juce::int64) 0, heard) / s->sampleRate;
    busy = false;
    return true;
}
