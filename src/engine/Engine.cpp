#include "Engine.h"
#include "Blocks.h"
#include "PluginBlock.h"

using juce::Decibels;

Engine::Engine()
{
    work.setSize (2, spec.maxBlock);
    laneB.setSize (2, spec.maxBlock);
}

Engine::~Engine()
{
    jassert (! running);
    delete pending.exchange (nullptr);
    delete retired.exchange (nullptr);
}

AudioSpec Engine::getSpec() const
{
    const juce::ScopedLock lock (control);
    return spec;
}

void Engine::setChain (Blocks blocks)
{
    auto next = std::make_unique<Chain>();
    next->blocks = std::move (blocks);
    for (size_t i = 0; i < next->blocks.size(); ++i)
    {
        next->lanes.push_back (next->blocks[i]->lane);
        if (next->blocks[i]->type == BlockType::mix)
            next->mix = (int) i;
    }

    const juce::ScopedLock lock (control);
    // Blocks that are already playing were prepared by start(), so this only ever touches new ones.
    prepareAll (*next);

    if (running)
        delete pending.exchange (next.release()); // a non-null result was never picked up, so it's ours
    else
        current = std::move (next);
}

void Engine::prepareAll (Chain& chain)
{
    for (auto& b : chain.blocks)
    {
        if (auto* p = dynamic_cast<PluginBlock*> (b.get()); p != nullptr && p->getInstance() != nullptr)
            p->getInstance()->setPlayHead (this);
        if (b->tempo != &bpm)
            b->tempo = &bpm;
        if (b->metering != &measuring)
        {
            b->metering = &measuring;
            b->wakeWanted = &wakeWanted;
            b->standingBy = &standingBy;
        }
        if (! b->isPrepared() || ! (b->spec() == spec))
            b->prepareBlock (spec);
    }
}

void Engine::collectGarbage() { delete retired.exchange (nullptr); }

void Engine::start (AudioSpec s)
{
    const juce::ScopedLock lock (control);
    spec = s;
    if (auto* p = pending.exchange (nullptr))
        current.reset (p);
    prepareAll (*current);

    work.setSize (2, s.maxBlock);
    laneB.setSize (2, s.maxBlock);
    inGain.reset (s.sampleRate, 0.02);
    outGain.reset (s.sampleRate, 0.03);
    inGain.setCurrentAndTargetValue (Decibels::decibelsToGain (inputGainDb.load()));
    outGain.setCurrentAndTargetValue (0.0f);
    fade = 1;
    practice.prepare (s);
    limiter.prepare (s.sampleRate);
    quietSamples = 0;
    awake = 1;
    standingBy = false;
    running = true;
}

void Engine::stop()
{
    const juce::ScopedLock lock (control);
    running = false;
}

void Engine::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    deviceLatencySamples = device->getInputLatencyInSamples() + device->getOutputLatencyInSamples();
    start ({ device->getCurrentSampleRate(), juce::jmax (16, device->getCurrentBufferSizeSamples()) });
}

void Engine::audioDeviceStopped()
{
    practice.recorder.deviceStopped();
    stop();
}

void Engine::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut, int n, const juce::AudioIODeviceCallbackContext&)
{
    process (in, numIn, out, numOut, n);
}

void Engine::startMeasuring()
{
    measureReset = true;
    measuredSamples = 0;
    measuring = true;
}

void Engine::updateStandby (float rawPeak, int n) noexcept
{
    const auto limit = (juce::int64) ((double) standbyMinutes.load (std::memory_order_relaxed) * 60.0 * spec.sampleRate);
    if (rawPeak > standbyThreshold || limit <= 0 || measuring.load (std::memory_order_relaxed) || wakeWanted.exchange (false, std::memory_order_relaxed))
        quietSamples = 0;
    else
        quietSamples += n;
    if (const auto rest = limit > 0 && quietSamples >= limit; rest != standingBy.load (std::memory_order_relaxed))
        standingBy.store (rest, std::memory_order_relaxed);
}

void Engine::process (const float* const* in, int numIn, float* const* out, int numOut, int numSamples) noexcept
{
    const juce::ScopedNoDenormals noDenormals;
    const auto channel = juce::jlimit (0, juce::jmax (0, numIn - 1), inputChannel.load (std::memory_order_relaxed));
    const auto* source = numIn > 0 ? in[channel] : nullptr;

    // Some drivers deliver more than they announced, so split rather than trust them.
    for (int pos = 0; pos < numSamples;)
    {
        const auto n = juce::jmin (spec.maxBlock, numSamples - pos);
        auto *l = work.getWritePointer (0), *r = work.getWritePointer (1);

        inGain.setTargetValue (Decibels::decibelsToGain (inputGainDb.load (std::memory_order_relaxed)));
        float peak = 0, rawPeak = 0;
        for (int i = 0; i < n; ++i)
        {
            auto x = source != nullptr ? source[pos + i] : 0.0f;
            if (! std::isfinite (x))
                x = 0;
            rawPeak = juce::jmax (rawPeak, std::abs (x));
            x *= inGain.getNextValue();
            l[i] = r[i] = x;
            peak = juce::jmax (peak, std::abs (x));
        }
        if (peak > inputPeak.load (std::memory_order_relaxed))
            inputPeak.store (peak, std::memory_order_relaxed);

        if (tunerActive.load (std::memory_order_relaxed) || tunerListening.load (std::memory_order_relaxed))
        {
            const auto scope = tunerFifo.write (n);
            std::copy_n (l, scope.blockSize1, tunerData.data() + scope.startIndex1);
            std::copy_n (l + scope.blockSize1, scope.blockSize2, tunerData.data() + scope.startIndex2);
        }

        updateStandby (rawPeak, n);
        processChunk (n);

        if (measuring.load (std::memory_order_relaxed))
        {
            if (measureReset.exchange (false, std::memory_order_relaxed))
            {
                measuredSamples.store (0, std::memory_order_relaxed);
                measuredEnergy.store (0, std::memory_order_relaxed);
                measuredPeak.store (0, std::memory_order_relaxed);
                playing = 0;
            }
            playing = rawPeak > 0.01f ? (int) (0.25 * spec.sampleRate) : playing - n; // -40 dBFS: a string, not hum
            if (playing > 0)
            {
                double energy = 0;
                float loudest = 0;
                for (int i = 0; i < n; ++i)
                {
                    energy += (double) l[i] * l[i] + (double) r[i] * r[i];
                    loudest = juce::jmax (loudest, std::abs (l[i]), std::abs (r[i]));
                }
                measuredEnergy.store (measuredEnergy.load (std::memory_order_relaxed) + energy, std::memory_order_relaxed);
                measuredPeak.store (juce::jmax (measuredPeak.load (std::memory_order_relaxed), loudest), std::memory_order_relaxed);
                measuredSamples.store (measuredSamples.load (std::memory_order_relaxed) + n, std::memory_order_relaxed);
            }
        }

        const auto silent = muted.load (std::memory_order_relaxed) || tunerActive.load (std::memory_order_relaxed);
        outGain.setTargetValue (silent ? 0.0f : Decibels::decibelsToGain (outputGainDb.load (std::memory_order_relaxed)) * Decibels::decibelsToGain (chainLevelDb.load (std::memory_order_relaxed)));
        for (int i = 0; i < n; ++i)
        {
            const auto g = outGain.getNextValue();
            l[i] *= g;
            r[i] *= g;
        }
        practice.process (l, r, source != nullptr ? source + pos : nullptr, n);
        peak = 0;
        for (int i = 0; i < n; ++i)
            peak = juce::jmax (peak, std::abs (l[i]), std::abs (r[i]));
        if (limiterOn.load (std::memory_order_relaxed))
            limiter.process (l, r, n);
        for (int i = 0; i < n; ++i)
        {
            // A hard ceiling, for the sake of ears and speakers.
            l[i] = juce::jlimit (-1.0f, 1.0f, l[i]);
            r[i] = juce::jlimit (-1.0f, 1.0f, r[i]);
        }
        if (peak > outputPeak.load (std::memory_order_relaxed))
            outputPeak.store (peak, std::memory_order_relaxed);

        for (int ch = 0; ch < numOut; ++ch)
        {
            if (out[ch] == nullptr)
                continue;
            if (numOut == 1)
                for (int i = 0; i < n; ++i)
                    out[0][pos + i] = 0.5f * (l[i] + r[i]);
            else if (ch < 2)
                std::copy_n (work.getReadPointer (ch), n, out[ch] + pos);
            else
                std::fill_n (out[ch] + pos, n, 0.0f);
        }

        pos += n;
        samplePosition.fetch_add (n, std::memory_order_relaxed);
    }
}

void Engine::processChunk (int n) noexcept
{
    // Wait for the previous chain to be collected, so there is always somewhere to put this one.
    auto swapWanted = pending.load (std::memory_order_acquire) != nullptr && retired.load (std::memory_order_acquire) == nullptr;
    if (swapWanted && fade == 0.0f)
    {
        if (auto* next = pending.exchange (nullptr, std::memory_order_acq_rel))
        {
            retired.store (current.release(), std::memory_order_release);
            current.reset (next);
        }
        swapWanted = false;
    }

    juce::AudioBuffer<float> view (work.getArrayOfWritePointers(), 2, n);
    juce::AudioBuffer<float> other (laneB.getArrayOfWritePointers(), 2, n);
    const auto& chain = *current;
    auto isSplit = false;
    const auto resting = standingBy.load (std::memory_order_relaxed);
    if (resting && awake == 0.0f)
        view.clear();
    else
    for (int i = 0; i < (int) chain.blocks.size(); ++i)
    {
        auto& block = *chain.blocks[(size_t) i];
        const auto lane = i < chain.mix ? chain.lanes[(size_t) i] : Lane::main;
        if (! isSplit && (lane != Lane::main || i == chain.mix))
        {
            for (int ch = 0; ch < 2; ++ch)
                other.copyFrom (ch, 0, view, ch, 0, n);
            isSplit = true;
        }
        if (i == chain.mix)
            static_cast<MixBlock&> (block).feed (view, other);
        block.processBlock (lane == Lane::b ? other : view);
    }

    if (const auto wanted = resting ? 0.0f : 1.0f; awake != wanted)
    {
        const auto step = (float) (1.0 / ((resting ? 0.2 : 0.002) * spec.sampleRate)) * (resting ? -1.0f : 1.0f);
        for (int i = 0; i < n; ++i)
        {
            awake = juce::jlimit (0.0f, 1.0f, awake + step);
            view.getWritePointer (0)[i] *= awake;
            view.getWritePointer (1)[i] *= awake;
        }
    }

    const auto target = swapWanted ? 0.0f : 1.0f;
    if (fade != target)
    {
        const auto step = (float) (1.0 / (0.008 * spec.sampleRate)) * (target > fade ? 1.0f : -1.0f);
        auto *l = view.getWritePointer (0), *r = view.getWritePointer (1);
        for (int i = 0; i < n; ++i)
        {
            fade = juce::jlimit (0.0f, 1.0f, fade + step);
            l[i] *= fade;
            r[i] *= fade;
        }
    }
}

void Engine::readTunerWindow (std::vector<float>& window)
{
    window.resize (PitchDetector::windowSize, 0.0f);
    const auto ready = tunerFifo.getNumReady();
    const auto scope = tunerFifo.read (ready);
    const auto append = [&window] (const float* data, int n)
    {
        const auto size = (int) window.size();
        if (n >= size)
            std::copy_n (data + n - size, size, window.begin());
        else
        {
            std::move (window.begin() + n, window.end(), window.begin());
            std::copy_n (data, n, window.end() - n);
        }
    };
    append (tunerData.data() + scope.startIndex1, scope.blockSize1);
    append (tunerData.data() + scope.startIndex2, scope.blockSize2);
}

juce::Optional<juce::AudioPlayHead::PositionInfo> Engine::getPosition() const
{
    // A free-running transport, so tempo-synced delays and modulation work.
    const auto pos = samplePosition.load (std::memory_order_relaxed);
    const auto tempo = (double) bpm.load (std::memory_order_relaxed);
    const auto seconds = (double) pos / spec.sampleRate;
    const auto ppq = seconds * tempo / 60.0;
    PositionInfo info;
    info.setTimeInSamples (pos);
    info.setTimeInSeconds (seconds);
    info.setBpm (tempo);
    info.setTimeSignature (TimeSignature { 4, 4 });
    info.setPpqPosition (ppq);
    info.setPpqPositionOfLastBarStart (std::floor (ppq / 4.0) * 4.0);
    info.setIsPlaying (true);
    return info;
}
