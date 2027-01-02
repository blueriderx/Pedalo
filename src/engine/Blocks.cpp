#include "Blocks.h"
#include <juce_audio_formats/juce_audio_formats.h>

using juce::Decibels;

static void applySmoothedGain (juce::AudioBuffer<float>& b, juce::SmoothedValue<float>& g) noexcept
{
    auto *l = b.getWritePointer (0), *r = b.getWritePointer (1);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const auto v = g.getNextValue();
        l[i] *= v;
        r[i] *= v;
    }
}

//==============================================================================
GateBlock::GateBlock()
    : Block (BlockType::gate),
      threshold (add ("threshold", "Threshold", -90, -20, -65, "dB")),
      release (add ("release", "Release", 10, 500, 80, "ms", 100)) {}

void GateBlock::prepare()
{
    envelope = gain = 0;
    hold = 0;
    isOpen = false;
    if (isLearning()) // the device has changed, and its noise with it
        learning = Learning::requested;
}

/** Audio thread: what the noise that was heard says about the threshold. */
GateBlock::Learning GateBlock::conclude() noexcept
{
    std::sort (windowPeaks.begin(), windowPeaks.end());
    const auto loudest = Decibels::gainToDecibels (windowPeaks.back(), -200.0f);
    const auto usual = Decibels::gainToDecibels (windowPeaks[windowPeaks.size() / 4], -200.0f);
    if (loudest < -110.0f) // less than the noise of any converter: nothing is connected
        return Learning::silent;
    // Hum and hiss stay within 2 or 3 dB. A string that rings dies away, and a touch on it stands out.
    if (loudest - usual > 6.0f)
        return Learning::unsteady;

    // The gate closes 6 dB below its threshold, so that is where the noise has to stay under; 3 dB more for the peaks
    // that three seconds didn't have. In steps of half a dB, upwards.
    const auto wanted = std::ceil ((loudest + 9.0f) * 2.0f) / 2.0f;
    if (wanted > threshold.max)
        return Learning::tooLoud;
    threshold.set (wanted); // no lower than the knob goes
    return Learning::learned;
}

/** Audio thread, at the end of each tenth of a second. */
void GateBlock::learn() noexcept
{
    constexpr auto lead = windowsPerSecond;
    if (window >= lead)
        windowPeaks[(size_t) (window - lead)] = windowPeak;
    ++window;
    windowsHeard.fetch_add (1, std::memory_order_relaxed);
    secondsLeft = learnSeconds - window / windowsPerSecond;
    if (window == learnSeconds * windowsPerSecond)
    {
        auto listening = Learning::listening; // unless it was cancelled just now
        learning.compare_exchange_strong (listening, conclude());
    }
}

void GateBlock::process (juce::AudioBuffer<float>& b) noexcept
{
    const auto sr = (float) currentSpec.sampleRate;
    const auto openAt = Decibels::decibelsToGain (threshold.get());
    const auto closeAt = openAt * 0.5f; // 6 dB of hysteresis stops a decaying note from chattering
    const auto envelopeFall = std::exp (-1.0f / (0.012f * sr));
    const auto attack = 1.0f - std::exp (-1.0f / (0.0007f * sr));
    const auto fall = 1.0f - std::exp (-1.0f / (0.001f * release.get() * sr));
    const auto holdSamples = (int) (0.03f * sr);
    const auto windowSamples = (int) (sr / windowsPerSecond);
    if (auto requested = Learning::requested; learning.compare_exchange_strong (requested, Learning::listening))
    {
        windowFill = window = 0;
        windowPeak = 0;
    }
    auto listening = learning.load (std::memory_order_relaxed) == Learning::listening;

    auto *l = b.getWritePointer (0), *r = b.getWritePointer (1);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        envelope = juce::jmax (std::abs (l[i]), std::abs (r[i]), envelope * envelopeFall);
        if (listening)
        {
            windowPeak = juce::jmax (windowPeak, envelope);
            if (++windowFill >= windowSamples)
            {
                learn();
                windowFill = 0;
                windowPeak = 0;
                listening = learning.load (std::memory_order_relaxed) == Learning::listening;
            }
        }
        if (envelope > openAt)
            isOpen = true;
        if (envelope > closeAt)
            hold = holdSamples;
        else if (hold > 0)
            --hold;
        else
            isOpen = false;

        gain += ((isOpen ? 1.0f : 0.0f) - gain) * (isOpen ? attack : fall);
        l[i] *= gain;
        r[i] *= gain;
    }
    open.store (isOpen, std::memory_order_relaxed);
}

//==============================================================================
NamBlock::NamBlock()
    : Block (BlockType::nam),
      input (add ("input", "Input", -24, 24, 0, "dB")),
      output (add ("output", "Output", -36, 24, 0, "dB")),
      normalise (addToggle ("normalise", "Normalize", true)) {}

bool NamBlock::loadFile (const juce::File& f, juce::String& err)
{
    std::string message;
    model = NamModel::load (std::filesystem::path (f.getFullPathName().toWideCharPointer()), message);
    if (model == nullptr)
        err = juce::String::fromUTF8 (message.c_str());
    else
        model->setLight (light);
    return model != nullptr;
}

float NamBlock::outputTarget() const noexcept
{
    auto dB = output.get();
    if (model != nullptr && normalise.get() > 0.5f && model->info().hasLoudness)
        dB += juce::jlimit (-40.0f, 40.0f, -18.0f - (float) model->info().loudness); // the reference NAM plug-in's target
    return Decibels::decibelsToGain (dB);
}

void NamBlock::prepare()
{
    monoIn.assign ((size_t) currentSpec.maxBlock, 0.0f);
    monoOut.assign ((size_t) currentSpec.maxBlock, 0.0f);
    inGain.reset (currentSpec.sampleRate, 0.02);
    outGain.reset (currentSpec.sampleRate, 0.02);
    inGain.setCurrentAndTargetValue (Decibels::decibelsToGain (input.get()));
    outGain.setCurrentAndTargetValue (outputTarget());
    if (model != nullptr)
        model->prepare (currentSpec.sampleRate, currentSpec.maxBlock);
}

void NamBlock::process (juce::AudioBuffer<float>& b) noexcept
{
    if (model == nullptr)
        return;

    inGain.setTargetValue (Decibels::decibelsToGain (input.get()));
    outGain.setTargetValue (outputTarget());

    const auto n = b.getNumSamples();
    auto *l = b.getWritePointer (0), *r = b.getWritePointer (1);
    for (int i = 0; i < n; ++i)
        monoIn[(size_t) i] = 0.5f * (l[i] + r[i]) * inGain.getNextValue();

    model->process (monoIn.data(), monoOut.data(), n);

    for (int i = 0; i < n; ++i)
        l[i] = r[i] = monoOut[(size_t) i] * outGain.getNextValue();
}

//==============================================================================
EqBlock::EqBlock()
    : Block (BlockType::eq),
      bass (add ("bass", "Bass", -15, 15, 0, "dB")),
      mid (add ("mid", "Mid", -15, 15, 0, "dB")),
      midFreq (add ("midFreq", "Mid Freq", 200, 4000, 700, "Hz", 900)),
      treble (add ("treble", "Treble", -15, 15, 0, "dB")),
      presence (add ("presence", "Presence", -15, 15, 0, "dB")),
      level (add ("level", "Level", -24, 24, 0, "dB")) {}

std::array<float, 5> EqBlock::settings() const noexcept
{
    return { bass.get(), mid.get(), midFreq.get(), treble.get(), presence.get() };
}

void EqBlock::design (Bands& b, const std::array<float, 5>& s, double sr) noexcept
{
    b[0].shelf (sr, 110, s[0], false);
    b[1].peak (sr, s[2], 0.8, s[1]);
    b[2].peak (sr, 2600, 0.7, s[3]);
    b[3].shelf (sr, 5000, s[4], true);
}

void EqBlock::prepare()
{
    for (auto& band : bands)
        band.reset();
    smoothed = designed = settings();
    design (bands, designed, currentSpec.sampleRate);
    outGain.reset (currentSpec.sampleRate, 0.02);
    outGain.setCurrentAndTargetValue (Decibels::decibelsToGain (level.get()));
}

void EqBlock::process (juce::AudioBuffer<float>& b) noexcept
{
    const auto target = settings();
    const auto total = b.getNumSamples();

    // Coefficients glide in 32-sample steps, so turning a knob doesn't zipper.
    for (int start = 0; start < total; start += 32)
    {
        const auto n = juce::jmin (32, total - start);
        const auto k = 1.0f - std::exp (-(float) n / (0.015f * (float) currentSpec.sampleRate));
        for (size_t i = 0; i < target.size(); ++i)
        {
            smoothed[i] += (target[i] - smoothed[i]) * k;
            if (std::abs (target[i] - smoothed[i]) < 0.005f)
                smoothed[i] = target[i];
        }
        if (smoothed != designed)
        {
            designed = smoothed;
            design (bands, designed, currentSpec.sampleRate);
        }
        for (auto& band : bands)
            for (int ch = 0; ch < 2; ++ch)
                band.process (b.getWritePointer (ch, start), n, ch);
    }

    outGain.setTargetValue (Decibels::decibelsToGain (level.get()));
    applySmoothedGain (b, outGain);
}

float EqBlock::magnitudeAt (double freq) const
{
    Bands b;
    design (b, settings(), currentSpec.sampleRate);
    auto m = Decibels::decibelsToGain (level.get());
    for (auto& band : b)
        m *= band.magnitude (freq, currentSpec.sampleRate);
    return m;
}

//==============================================================================
IrBlock::IrBlock()
    : Block (BlockType::ir),
      lowCut (add ("lowCut", "Low Cut", 20, 500, 20, "Hz", 100)),
      highCut (add ("highCut", "High Cut", 2000, 20000, 20000, "Hz", 8000)),
      level (add ("level", "Level", -36, 24, 0, "dB")),
      normalise (addToggle ("normalise", "Normalize", true)) {}

bool IrBlock::loadFile (const juce::File& f, juce::String& err)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (f));
    if (reader == nullptr || reader->sampleRate <= 0 || reader->numChannels < 1 || reader->lengthInSamples < 1)
    {
        err = "Not a readable audio file";
        return false;
    }

    const auto limit = (juce::int64) (maxSeconds * reader->sampleRate);
    truncated = reader->lengthInSamples > limit;
    const auto length = (int) juce::jmin (limit, reader->lengthInSamples);
    impulse.setSize (juce::jmin (2, (int) reader->numChannels), length);
    if (! reader->read (&impulse, 0, length, 0, true, true))
    {
        err = "The audio file is damaged";
        return false;
    }
    if (truncated) // fade the last 5 ms, rather than cutting a tail off abruptly
    {
        const auto fade = juce::jmin (length, (int) (0.005 * reader->sampleRate));
        impulse.applyGainRamp (length - fade, fade, 1.0f, 0.0f);
    }
    impulseRate = reader->sampleRate;

    double energy = 0;
    for (int ch = 0; ch < impulse.getNumChannels(); ++ch)
    {
        double e = 0;
        for (int i = 0; i < length; ++i)
            e += juce::square ((double) impulse.getSample (ch, i));
        energy = juce::jmax (energy, e);
    }
    if (! std::isfinite (energy) || energy < 1e-12)
    {
        err = "The impulse response is silent";
        return false;
    }

    // Unit gain for white noise. The energy of an IR depends on the rate it is sampled at, so refer it to 48 kHz.
    normaliseGain = (float) (1.0 / std::sqrt (energy * impulseRate / 48000.0));
    computeResponse();
    return true;
}

void IrBlock::computeResponse()
{
    const auto length = juce::jmin (impulse.getNumSamples(), 16384);
    response.resize (96);
    for (size_t p = 0; p < response.size(); ++p)
    {
        const auto freq = 20.0 * std::pow (1000.0, (double) p / (double) (response.size() - 1));
        const auto turn = std::polar (1.0, -juce::MathConstants<double>::twoPi * freq / impulseRate);
        std::complex<double> phase = 1, sum = 0;
        for (int i = 0; i < length; ++i)
        {
            sum += phase * (double) impulse.getSample (0, i);
            phase *= turn;
        }
        response[p] = freq < impulseRate / 2 ? (float) std::abs (sum) : 0.0f;
    }
}

float IrBlock::magnitudeAt (double freq) const
{
    if (response.empty())
        return 0;
    const auto pos = juce::jlimit (0.0, (double) response.size() - 1.001, std::log (freq / 20.0) / std::log (1000.0) * (double) (response.size() - 1));
    const auto i = (size_t) pos;
    dsputil::Biquad h, l;
    h.highPass (currentSpec.sampleRate, lowCut.get(), 0.7071);
    l.lowPass (currentSpec.sampleRate, highCut.get(), 0.7071);
    const auto cut = (lowCut.get() > 20.5f ? h.magnitude (freq, currentSpec.sampleRate) : 1.0f)
                   * (highCut.get() < 19990.0f ? l.magnitude (freq, currentSpec.sampleRate) : 1.0f);
    return juce::jmap ((float) (pos - (double) i), response[i], response[i + 1]) * cut * outputTarget();
}

float IrBlock::outputTarget() const noexcept
{
    return Decibels::decibelsToGain (level.get()) * (normalise.get() > 0.5f ? normaliseGain : 1.0f);
}

void IrBlock::prepare()
{
    hp.reset();
    lp.reset();
    hpFreq = lpFreq = 0;
    outGain.reset (currentSpec.sampleRate, 0.02);
    outGain.setCurrentAndTargetValue (outputTarget());

    convolution.reset();
    if (! hasImpulse())
        return;

    // Resampled here rather than by juce::dsp::Convolution, whose interpolation is only linear.
    auto ir = dsputil::resampleImpulse (impulse, impulseRate, currentSpec.sampleRate);
    using C = juce::dsp::Convolution;
    convolution = std::make_unique<C>();
    convolution->loadImpulseResponse (std::move (ir), currentSpec.sampleRate, isStereo() ? C::Stereo::yes : C::Stereo::no, C::Trim::no, C::Normalise::no);
    convolution->prepare ({ currentSpec.sampleRate, (juce::uint32) currentSpec.maxBlock, 2 }); // waits for the IR
}

void IrBlock::process (juce::AudioBuffer<float>& b) noexcept
{
    if (convolution == nullptr)
        return;

    juce::dsp::AudioBlock<float> block (b);
    convolution->process (juce::dsp::ProcessContextReplacing<float> (block));

    const auto n = b.getNumSamples();
    const auto low = lowCut.get(), high = highCut.get();
    if (low != hpFreq)
        hp.highPass (currentSpec.sampleRate, hpFreq = low, 0.7071);
    if (high != lpFreq)
        lp.lowPass (currentSpec.sampleRate, lpFreq = high, 0.7071);
    for (int ch = 0; ch < 2; ++ch)
    {
        if (low > 20.5f)
            hp.process (b.getWritePointer (ch), n, ch);
        if (high < 19990.0f)
            lp.process (b.getWritePointer (ch), n, ch);
    }

    outGain.setTargetValue (outputTarget());
    applySmoothedGain (b, outGain);
}

//==============================================================================
MixBlock::MixBlock()
    : Block (BlockType::mix),
      levelA (add ("levelA", "Level A", -60, 12, 0, "dB", -12)),
      levelB (add ("levelB", "Level B", -60, 12, 0, "dB", -12)),
      panA (add ("panA", "Pan A", -100, 100, 0, "")),
      panB (add ("panB", "Pan B", -100, 100, 0, "")),
      balance (add ("balance", "A - B", -100, 100, 0, "")),
      invertA (addToggle ("invertA", "Invert A", false)),
      invertB (addToggle ("invertB", "Invert B", false))
{
}

std::array<float, 4> MixBlock::targets() const noexcept
{
    // The shares add up to 1, so two equal lanes come out as loud as one.
    const auto shareB = 0.5f + balance.get() / 200.0f;
    const auto lane = [] (float share, const BlockParam& level, const BlockParam& invert)
    { return share * juce::Decibels::decibelsToGain (level.get(), -60.0f) * (invert.get() > 0.5f ? -1.0f : 1.0f); };
    const auto a = lane (1.0f - shareB, levelA, invertA), b = lane (shareB, levelB, invertB);
    const auto left = [] (const BlockParam& pan) { return juce::jmin (1.0f, 1.0f - pan.get() / 100.0f); };
    const auto right = [] (const BlockParam& pan) { return juce::jmin (1.0f, 1.0f + pan.get() / 100.0f); };
    return { a * left (panA), a * right (panA), b * left (panB), b * right (panB) };
}

void MixBlock::prepare()
{
    ring.setSize (4, ringSize);
    ring.clear();
    written = 0;
    from = to = { delays[0].load(), delays[1].load() };
    slide = 1;
    const auto t = targets();
    for (size_t i = 0; i < 4; ++i)
    {
        gains[i].reset (currentSpec.sampleRate, 0.02);
        gains[i].setCurrentAndTargetValue (t[i]);
    }
}

void MixBlock::feed (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b) noexcept
{
    const auto n = a.getNumSamples();
    const auto first = juce::jmin (n, ringSize - written);
    for (int ch = 0; ch < 4; ++ch)
    {
        const auto& source = ch < 2 ? a : b;
        ring.copyFrom (ch, written, source, ch % 2, 0, first);
        if (n > first)
            ring.copyFrom (ch, 0, source, ch % 2, first, n - first);
    }
    written = (written + n) % ringSize;
}

void MixBlock::process (juce::AudioBuffer<float>& buffer) noexcept
{
    const auto n = buffer.getNumSamples();
    const auto longest = ringSize - currentSpec.maxBlock;
    const std::array<int, 2> wanted { juce::jlimit (0, longest, delays[0].load (std::memory_order_relaxed)), juce::jlimit (0, longest, delays[1].load (std::memory_order_relaxed)) };
    if (slide >= 1.0f && wanted != to)
    {
        from = to;
        to = wanted;
        slide = 0; // crossfade between the two delays instead of jumping
    }

    const auto t = targets();
    for (size_t i = 0; i < 4; ++i)
        gains[i].setTargetValue (t[i]);

    const auto step = (float) (1.0 / (0.01 * currentSpec.sampleRate));
    const auto start = written - n + ringSize;
    auto *l = buffer.getWritePointer (0), *r = buffer.getWritePointer (1);
    for (int i = 0; i < n; ++i)
    {
        if (slide < 1.0f)
            slide = juce::jmin (1.0f, slide + step);
        const auto read = [&] (int ch)
        {
            const auto* x = ring.getReadPointer (ch);
            const auto lane = (size_t) ch / 2;
            const auto now = x[(start + i - to[lane] + ringSize) % ringSize];
            if (slide >= 1.0f)
                return now;
            const auto before = x[(start + i - from[lane] + ringSize) % ringSize];
            return before + slide * (now - before);
        };
        l[i] = read (0) * gains[0].getNextValue() + read (2) * gains[2].getNextValue();
        r[i] = read (1) * gains[1].getNextValue() + read (3) * gains[3].getNextValue();
    }
}
