#include "Looper.h"

void Looper::request (Request r)
{
    const auto at = written.load();
    requests[at % requests.size()] = r;
    written.store (at + 1, std::memory_order_release);
}

void Looper::press()
{
    // The audio thread only touches the buffers once a press has come through, so this is the safe moment.
    if (current == State::empty && allocatedRate != rate)
    {
        const auto frames = (int) (maxSeconds * rate);
        base.setSize (2, frames, false, true);
        dub.setSize (2, frames, false, true);
        allocatedRate = rate.load();
    }
    request (Request::press);
}

void Looper::stop() { request (Request::stop); }
void Looper::clear() { request (Request::clear); }
void Looper::undo() { request (Request::undo); }

void Looper::prepare (double sampleRate)
{
    if (sampleRate != rate)
    {
        current = State::empty;
        size = pos = 0;
        undone = -1;
        undoable = false;
        lengthSeconds = positionSeconds = 0;
    }
    rate = sampleRate;
    read = written;
}

bool Looper::pending (juce::int64 f) const noexcept
{
    if (undone < 0)
        return false;
    const auto relative = (f - dubStart + size) % size;
    return relative >= undone && relative < juce::jmin (dubCovered, size);
}

void Looper::workOffUndo (juce::int64 frames) noexcept
{
    if (undone < 0)
        return;
    const auto covered = juce::jmin (dubCovered, size);
    const auto end = juce::jmin (covered, undone + frames);
    for (int ch = 0; ch < 2; ++ch)
    {
        auto* b = base.getWritePointer (ch);
        const auto* d = dub.getReadPointer (ch);
        for (auto k = undone; k < end; ++k)
        {
            const auto f = (dubStart + k) % size;
            b[f] -= d[f];
        }
    }
    undone = end;
    if (undone >= covered)
    {
        undone = -1;
        dubCovered = 0;
    }
}

void Looper::finishTake (double barSamples) noexcept
{
    size = pos;
    if (barSamples > 0)
    {
        const auto bars = juce::jmax (1.0, std::round ((double) pos / barSamples));
        size = juce::jmin ((juce::int64) base.getNumSamples(), (juce::int64) std::llround (bars * barSamples));
        for (int ch = 0; ch < 2; ++ch)
            if (size > pos)
                std::fill (base.getWritePointer (ch) + pos, base.getWritePointer (ch) + size, 0.0f);
    }
    if (size == 0)
    {
        current = State::empty;
        return;
    }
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
                size = pos = 0;
                undone = -1;
                dubCovered = 0;
                undoable = false;
                current = State::recording;
            }
            else if (state == State::recording)
                finishTake (barSamples);
            else if (state == State::playing)
            {
                workOffUndo (size);
                dubStart = pos;
                dubCovered = 0;
                undoable = true;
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
            if (state == State::recording)
                finishTake (barSamples);
            if (current != State::empty)
            {
                pos = 0;
                current = State::stopped;
            }
            break;
        case Request::clear:
            size = pos = 0;
            undone = -1;
            undoable = false;
            current = State::empty;
            break;
        case Request::undo:
            if (undoable && dubCovered > 0 && size > 0)
            {
                if (state == State::overdubbing)
                    current = State::playing;
                undone = 0;
                undoable = false;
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
    const auto state = current.load (std::memory_order_relaxed);
    lengthSeconds = (double) (state == State::recording ? 0 : size) / rate.load (std::memory_order_relaxed);
    if (state == State::empty)
    {
        positionSeconds = 0;
        return false;
    }

    if (size > 0)
        workOffUndo (1 << 15);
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
        pos += todo;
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
                xl -= dl[pos];
                xr -= dr[pos];
            }
            const auto g = start + (target - start) * (float) i / (float) n;
            l[i] += g * xl;
            r[i] += g * xr;
            if (dubbing)
            {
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
