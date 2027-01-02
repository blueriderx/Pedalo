#include "Looper.h"

void Looper::request (Request r)
{
    const auto at = written.load();
    requests[at % requests.size()] = r;
    written.store (at + 1, std::memory_order_release);
}

void Looper::allocate()
{
    // The audio thread only touches the buffers once a press has come through, so this is the safe moment.
    if (current == State::empty && allocatedRate != rate)
    {
        const auto frames = (int) (maxSeconds * rate);
        base.setSize (2, frames, false, true);
        dub.setSize (2, frames, false, true);
        allocatedRate = rate.load();
    }
}

void Looper::press()
{
    allocate();
    request (Request::press);
}

void Looper::stop() { request (Request::stop); }
void Looper::clear() { request (Request::clear); }
void Looper::undo() { request (Request::undo); }
void Looper::redo() { request (Request::redo); }

std::vector<float> Looper::overview (int points) const
{
    std::vector<float> result ((size_t) juce::jmax (0, points));
    const auto count = (double) shownFrames.load() / rate * peaksPerSecond;
    if (count <= 0)
        return {};
    const auto withDub = dubShown.load();
    for (int i = 0; i < points; ++i)
        for (auto k = (size_t) (i * count / points), end = juce::jmax (k + 1, (size_t) ((i + 1) * count / points)); k < end && k < basePeaks.size(); ++k)
            result[(size_t) i] = juce::jmax (result[(size_t) i], basePeaks[k].load (std::memory_order_relaxed), withDub ? dubPeaks[k].load (std::memory_order_relaxed) : 0.0f);
    return result;
}

juce::AudioBuffer<float> Looper::copy() const
{
    juce::AudioBuffer<float> b;
    if (const auto frames = (int) juce::jmin ((juce::int64) base.getNumSamples(), shownFrames.load()); canCopy() && frames > 0)
    {
        b.setSize (2, frames);
        for (int ch = 0; ch < 2; ++ch)
            b.copyFrom (ch, 0, base, ch, 0, frames);
    }
    return b;
}

void Looper::prepare (double sampleRate)
{
    if (sampleRate != rate)
    {
        reset();
        lengthSeconds = positionSeconds = 0;
    }
    rate = sampleRate;
    read = written;
}

void Looper::reset() noexcept
{
    current = State::empty;
    size = pos = dubCovered = 0;
    worked = -1;
    undoable = redoable = working = dubShown = false;
    numLayers = numBars = 0;
    shownFrames = 0;
}

void Looper::notePeak (std::vector<std::atomic<float>>& peaks, juce::int64 f, float l, float r) noexcept
{
    auto& p = peaks[juce::jmin (peaks.size() - 1, (size_t) ((double) f / rate.load (std::memory_order_relaxed) * peaksPerSecond))];
    if (const auto v = juce::jmax (std::abs (l), std::abs (r)); v > p.load (std::memory_order_relaxed))
        p.store (v, std::memory_order_relaxed);
}

bool Looper::pending (juce::int64 f) const noexcept
{
    if (worked < 0)
        return false;
    const auto relative = (f - dubStart + size) % size;
    return relative >= worked && relative < juce::jmin (dubCovered, size);
}

void Looper::startWork (float sign) noexcept
{
    workOff (size); // what is left of the one before
    workSign = sign;
    worked = 0;
    working = true;
}

void Looper::workOff (juce::int64 frames) noexcept
{
    if (worked < 0)
        return;
    const auto covered = juce::jmin (dubCovered, size);
    const auto end = juce::jmin (covered, worked + frames);
    for (int ch = 0; ch < 2; ++ch)
    {
        auto* b = base.getWritePointer (ch);
        const auto* d = dub.getReadPointer (ch);
        for (auto k = worked; k < end; ++k)
        {
            const auto f = (dubStart + k) % size;
            b[f] += workSign * d[f];
        }
    }
    worked = end;
    if (worked >= covered)
    {
        worked = -1;
        working = false;
    }
}

void Looper::startTake() noexcept
{
    reset();
    for (auto& p : basePeaks)
        p.store (0, std::memory_order_relaxed);
    numLayers = 1;
    current = State::recording;
}

void Looper::begin() noexcept
{
    if (current == State::empty && allocatedRate == rate)
        startTake();
}

void Looper::finishTake (double barSamples) noexcept
{
    size = pos;
    if (barSamples > 0)
    {
        const auto bars = juce::jmax (1.0, std::round ((double) pos / barSamples));
        size = juce::jmin ((juce::int64) base.getNumSamples(), (juce::int64) std::llround (bars * barSamples));
        numBars = (int) bars;
        for (int ch = 0; ch < 2; ++ch)
            if (size > pos)
                std::fill (base.getWritePointer (ch) + pos, base.getWritePointer (ch) + size, 0.0f);
    }
    if (size == 0)
        return reset();
    shownFrames = size;
    pos %= size;
    current = State::playing;
}

void Looper::handle (Request r, double barSamples) noexcept
{
    const auto state = current.load();
    switch (r)
    {
        case Request::press:
            if (state == State::empty && allocatedRate == rate)
            {
                if (autoStart)
                    current = State::armed;
                else
                    startTake();
            }
            else if (state == State::armed)
                startTake(); // without waiting
            else if (state == State::recording)
                finishTake (barSamples);
            else if (state == State::playing)
            {
                workOff (size);
                const auto keep = dubShown.load(); // the overdub before this one can't be undone any more
                for (size_t i = 0; i < dubPeaks.size(); ++i)
                {
                    if (keep)
                        basePeaks[i].store (juce::jmax (basePeaks[i].load (std::memory_order_relaxed), dubPeaks[i].load (std::memory_order_relaxed)), std::memory_order_relaxed);
                    dubPeaks[i].store (0, std::memory_order_relaxed);
                }
                dubShown = true;
                dubStart = pos;
                dubCovered = 0;
                undoable = true;
                redoable = false;
                ++numLayers;
                current = State::overdubbing;
            }
            else if (state == State::overdubbing)
                current = State::playing;
            else if (state == State::stopped)
            {
                pos = 0;
                current = State::playing;
            }
            break;
        case Request::stop:
            if (state == State::armed)
                reset();
            if (state == State::recording)
                finishTake (barSamples);
            if (current != State::empty)
            {
                pos = 0;
                current = State::stopped;
            }
            break;
        case Request::clear:
            reset();
            break;
        case Request::undo:
        case Request::redo:
            if (const auto out = r == Request::undo; (out ? undoable : redoable) && dubCovered > 0 && size > 0)
            {
                if (state == State::overdubbing)
                    current = State::playing;
                startWork (out ? -1.0f : 1.0f);
                undoable = ! out;
                redoable = out;
                dubShown = ! out;
                numLayers += out ? -1 : 1;
            }
            break;
        case Request::none:
            break;
    }
}

bool Looper::process (const float* guitarL, const float* guitarR, float* l, float* r, int n, double barSamples) noexcept
{
    for (const auto end = written.load (std::memory_order_acquire); read != end; ++read)
        handle (requests[read % requests.size()].load (std::memory_order_relaxed), barSamples);
    if (current.load (std::memory_order_relaxed) == State::armed)
    {
        // The whole block that the note begins in is kept, so nothing of its attack is lost
        const auto peak = juce::jmax (juce::FloatVectorOperations::findMaximum (guitarL, n), -juce::FloatVectorOperations::findMinimum (guitarL, n),
                                      juce::FloatVectorOperations::findMaximum (guitarR, n), -juce::FloatVectorOperations::findMinimum (guitarR, n));
        if (peak >= juce::Decibels::decibelsToGain (thresholdDb.load (std::memory_order_relaxed)))
            startTake();
    }
    const auto state = current.load (std::memory_order_relaxed);
    lengthSeconds = (double) (state == State::recording ? 0 : size) / rate.load (std::memory_order_relaxed);
    if (state == State::empty || state == State::armed)
    {
        positionSeconds = 0;
        return false;
    }

    if (size > 0)
        workOff (1 << 15);
    const auto target = juce::Decibels::decibelsToGain (gainDb.load (std::memory_order_relaxed));
    const auto start = gain;
    gain = target;
    auto sounded = false;
    if (state == State::recording)
    {
        const auto max = (juce::int64) base.getNumSamples();
        const auto todo = (int) juce::jmin ((juce::int64) n, max - pos);
        base.copyFrom (0, (int) pos, guitarL, todo);
        base.copyFrom (1, (int) pos, guitarR, todo);
        for (int i = 0; i < todo; ++i)
            notePeak (basePeaks, pos + i, guitarL[i], guitarR[i]);
        pos += todo;
        shownFrames = pos;
        if (pos >= max)
            finishTake (0);
    }
    else if (state == State::playing || state == State::overdubbing)
    {
        auto *bl = base.getWritePointer (0), *br = base.getWritePointer (1);
        auto *dl = dub.getWritePointer (0), *dr = dub.getWritePointer (1);
        const auto dubbing = state == State::overdubbing;
        for (int i = 0; i < n; ++i)
        {
            auto xl = bl[pos], xr = br[pos];
            if (pending (pos))
            {
                xl += workSign * dl[pos];
                xr += workSign * dr[pos];
            }
            const auto g = start + (target - start) * (float) i / (float) n;
            l[i] += g * xl;
            r[i] += g * xr;
            if (dubbing)
            {
                notePeak (dubPeaks, pos, guitarL[i], guitarR[i]);
                bl[pos] += guitarL[i];
                br[pos] += guitarR[i];
                // The first time round the dub starts from nothing, so it never needs clearing.
                if (dubCovered < size)
                {
                    dl[pos] = guitarL[i];
                    dr[pos] = guitarR[i];
                    ++dubCovered;
                }
                else
                {
                    dl[pos] += guitarL[i];
                    dr[pos] += guitarR[i];
                }
            }
            if (++pos >= size)
                pos = 0;
        }
        sounded = true;
    }
    positionSeconds = (double) pos / rate.load (std::memory_order_relaxed);
    return sounded;
}
