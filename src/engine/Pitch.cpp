// Octaver: a bank of complex second-order resonators. For a band z the octave above is z^2 / |z| and the one below
//   |z| sqrt (z / |z|), as in E. Thuillier, "Real-time polyphonic octave doubling for the guitar", Aalto University, 2016.
//   Which band speaks for a partial, and how their signs are kept together, is our own.
// Pitch pedal: a delay line read at another speed. Before the reading position runs out it jumps, by the distance at
//   which the sound is most like itself (normalised cross-correlation), with a short fade.
#include "Pitch.h"

namespace
{
constexpr float twoPi = juce::MathConstants<float>::twoPi;

/** Four points, third order (Catmull-Rom). t from b to c. */
float between (float a, float b, float c, float d, float t) noexcept
{
    return b + 0.5f * t * (c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a)));
}
}

//==============================================================================
VibratoBlock::VibratoBlock()
    : Block (BlockType::vibrato),
      rate (add ("rate", "Rate", 1, 12, 5, "Hz", 4)),
      depth (add ("depth", "Depth", 0, 100, 25, "cents")) {}

float VibratoBlock::wantedSwing() const noexcept
{
    // A delay of a sin (w t) bends the pitch by a w at most
    return (std::pow (2.0f, depth.get() / 1200) - 1) / (twoPi * rate.get()) * (float) currentSpec.sampleRate;
}

void VibratoBlock::prepare()
{
    const auto size = juce::nextPowerOfTwo ((int) (0.022 * currentSpec.sampleRate) + 16); // 100 cents at 1 Hz: 9.5 ms to either side
    for (auto& l : lines)
        l.assign ((size_t) size, 0.0f);
    mask = size - 1;
    position = 0;
    phase = 0;
    swing.reset (currentSpec.sampleRate, 0.25);
    swing.setCurrentAndTargetValue (wantedSwing());
}

void VibratoBlock::wake() noexcept
{
    for (auto& l : lines)
        std::fill (l.begin(), l.end(), 0.0f);
}

void VibratoBlock::process (juce::AudioBuffer<float>& b) noexcept
{
    swing.setTargetValue (wantedSwing());
    const auto step = (double) rate.get() / currentSpec.sampleRate;
    float* x[] { b.getWritePointer (0), b.getWritePointer (1) };
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const auto at = 2 + swing.getNextValue() * (1 + std::sin (twoPi * (float) phase));
        phase += step;
        phase -= std::floor (phase);
        const auto whole = (int) at;
        const auto t = at - (float) whole;
        for (size_t ch = 0; ch < 2; ++ch)
        {
            auto& l = lines[ch];
            l[(size_t) position] = x[ch][i];
            const auto y = [&] (int d) { return l[(size_t) ((position - d) & mask)]; };
            x[ch][i] = between (y (whole - 1), y (whole), y (whole + 1), y (whole + 2), t);
        }
        position = (position + 1) & mask;
    }
}

//==============================================================================
OctaverBlock::OctaverBlock()
    : Block (BlockType::octaver),
      dry (add ("dry", "Dry", 0, 100, 70, "%")),
      sub (add ("sub", "Sub", 0, 100, 60, "%")),
      up (add ("up", "Up", 0, 100, 0, "%")) {}

void OctaverBlock::prepare()
{
    // Wide enough to follow the playing, narrow enough to tell the notes of a chord apart.
    const auto sr = currentSpec.sampleRate;
    bands = 0;
    for (double f = 62; f < 5500 && bands < most;)
    {
        const auto spacing = 16 + 0.045 * f;
        const auto r = std::exp (-juce::MathConstants<double>::pi * spacing / sr), w = juce::MathConstants<double>::twoPi * f / sr;
        poleRe[bands] = (float) (r * std::cos (w));
        poleIm[bands] = (float) (r * std::sin (w));
        feed[bands] = (float) (1 - r);
        ++bands;
        f += spacing;
    }
    wake();
    const auto start = [sr] (juce::SmoothedValue<float>& s, const BlockParam& p) { s.reset (sr, 0.02); s.setCurrentAndTargetValue (p.get() / 100); };
    start (dryGain, dry);
    start (subGain, sub);
    start (upGain, up);
}

void OctaverBlock::wake() noexcept
{
    for (auto* row : { &re1, &im1, &re2, &im2, &halfIm })
        row->fill (0);
    halfRe.fill (1);
    size.fill (0);
    weight.fill (0);
}

void OctaverBlock::process (juce::AudioBuffer<float>& b) noexcept
{
    dryGain.setTargetValue (dry.get() / 100);
    subGain.setTargetValue (sub.get() / 100);
    upGain.setTargetValue (up.get() / 100);
    auto *l = b.getWritePointer (0), *r = b.getWritePointer (1);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const auto x = l[i] + r[i]; // half of it, times two for the half that the complex filters leave out
        for (size_t k = 0; k < bands; ++k)
        {
            const auto a = poleRe[k] * re1[k] - poleIm[k] * im1[k] + feed[k] * x, c = poleRe[k] * im1[k] + poleIm[k] * re1[k];
            re1[k] = a;
            im1[k] = c;
            const auto d = poleRe[k] * re2[k] - poleIm[k] * im2[k] + feed[k] * a, e = poleRe[k] * im2[k] + poleIm[k] * re2[k] + feed[k] * c;
            re2[k] = d;
            im2[k] = e;
            size[k + 1] = std::sqrt (d * d + e * e);
            const auto p = (d * d + e * e) * 1e3f;
            weight[k + 1] = p * p;
        }

        float below = 0, above = 0;
        for (size_t k = 0; k < bands; ++k)
        {
            const auto m = size[k + 1];
            if (m < 1e-8f)
                continue;
            // A partial is heard by two or three bands, each with a phase of its own. The loudest one speaks for it, with the level of all three.
            const auto share = weight[k + 1] / (weight[k] + weight[k + 1] + weight[k + 2] + 1e-30f);
            const auto c = re2[k] / m, s = im2[k] / m;
            auto hc = std::sqrt (juce::jmax (0.0f, 0.5f * (1 + c))), hs = std::copysign (std::sqrt (juce::jmax (0.0f, 0.5f * (1 - c))), s);
            // Half a phase has two answers. Go on with the last one; while nobody hears it, take the loudest neighbour's.
            auto toRe = halfRe[k], toIm = halfIm[k];
            if (share < 0.01f)
            {
                const auto next = size[k] > size[k + 2] ? k - 1 : k + 1; // the silent ones outside never win
                toRe = halfRe[next];
                toIm = halfIm[next];
            }
            if (hc * toRe + hs * toIm < 0)
            {
                hc = -hc;
                hs = -hs;
            }
            halfRe[k] = hc;
            halfIm[k] = hs;
            const auto amount = share * (size[k] + m + size[k + 2]) * 0.8f;
            below += amount * hc;
            above += amount * (c * c - s * s);
        }
        const auto effect = below * subGain.getNextValue() + above * upGain.getNextValue(), d = dryGain.getNextValue();
        l[i] = d * l[i] + effect;
        r[i] = d * r[i] + effect;
    }
}

//==============================================================================
PitchBlock::PitchBlock()
    : Block (BlockType::pitch),
      position (add ("position", "Position", 0, 100, 100, "%")),
      interval (add ("interval", "Interval", 0, (float) semitones.size() - 1, 6, "")),
      mix (add ("mix", "Mix", 0, 100, 100, "%"))
{
    interval.choices = { "-2 oct", "-1 oct", "-5th", "-4th", "+4th", "+5th", "+1 oct", "+2 oct" };
}

float PitchBlock::wantedShift() const noexcept
{
    if (shiftBy != nullptr)
        return shiftBy->load (std::memory_order_relaxed);
    return (float) semitones[(size_t) juce::jlimit (0, (int) semitones.size() - 1, juce::roundToInt (interval.get()))] * position.get() / 100;
}

void PitchBlock::designGuard (float ratio) noexcept
{
    guarded = ratio;
    const auto f = 0.45 * currentSpec.sampleRate / juce::jmax (1.0f, ratio);
    guard[0].lowPass (currentSpec.sampleRate, f, 0.541);
    guard[1].lowPass (currentSpec.sampleRate, f, 1.307);
}

void PitchBlock::prepare()
{
    const auto sr = currentSpec.sampleRate;
    const auto length = juce::nextPowerOfTwo ((int) (0.1 * sr));
    for (auto& l : lines)
        l.assign ((size_t) length, 0.0f);
    mask = length - 1;
    step = juce::jmax (1, juce::roundToInt (sr / 6000));
    const auto coarseLength = juce::nextPowerOfTwo (length / step + 1);
    coarse.assign ((size_t) coarseLength, 0.0f);
    coarseMask = coarseLength - 1;
    now = coarseNow = filled = 0;
    gathered = 0;
    shift = wantedShift();
    delay = oldDelay = 0.012 * sr;
    fade = 1;
    for (auto& g : guard)
        g.reset();
    designGuard (std::pow (2.0f, shift / 12));
    wetness.reset (sr, 0.01);
    wetness.setCurrentAndTargetValue (std::abs (shift) > 0.02f ? 1.0f : 0.0f);
    blend.reset (sr, 0.02);
    blend.setCurrentAndTargetValue (mix.get() / 100);
}

void PitchBlock::wake() noexcept
{
    for (auto& l : lines)
        std::fill (l.begin(), l.end(), 0.0f);
    std::fill (coarse.begin(), coarse.end(), 0.0f);
    for (auto& g : guard)
        g.reset();
}

float PitchBlock::read (size_t ch, double at) const noexcept
{
    const auto whole = (int) at;
    const auto& l = lines[ch];
    const auto y = [&] (int d) { return l[(size_t) ((now - d) & mask)]; };
    return between (y (whole - 1), y (whole), y (whole + 1), y (whole + 2), (float) (at - whole));
}

/** How far to jump (both in samples, and added to the delay) from `from`, so that what came before looks the same there. */
int PitchBlock::bestJump (int from, int shortest, int longest) const noexcept
{
    const auto direction = longest < 0 ? -1 : 1;
    const auto score = [] (auto&& a, auto&& b, int n)
    {
        float ab = 0, bb = 1e-9f;
        for (int i = 0; i < n; ++i)
        {
            const auto y = b (i);
            ab += a (i) * y;
            bb += y * y;
        }
        return ab / std::sqrt (bb);
    };
    const auto a = std::abs (shortest), z = std::abs (longest);
    // First roughly, at 6 kHz and over 9 ms, then to the sample
    const auto base = from / step;
    auto best = a / step;
    auto top = -1e9f;
    for (int lag = a / step; lag <= z / step; ++lag)
        if (const auto s = score ([&] (int i) { return coarse[(size_t) ((coarseNow - base - i) & coarseMask)]; },
                                  [&] (int i) { return coarse[(size_t) ((coarseNow - base - direction * lag - i) & coarseMask)]; }, 54); s > top)
        {
            top = s;
            best = lag;
        }
    const auto both = [&] (int d) { const auto at = (size_t) ((now - d) & mask); return lines[0][at] + lines[1][at]; };
    const auto stride = juce::jmax (1, step / 4), count = 54 * step / stride;
    auto exact = best * step;
    top = -1e9f;
    for (int lag = juce::jmax (a, best * step - step); lag <= juce::jmin (z, best * step + step); ++lag)
        if (const auto s = score ([&] (int i) { return both (from + i * stride); }, [&] (int i) { return both (from + direction * lag + i * stride); }, count); s > top)
        {
            top = s;
            exact = lag;
        }
    return direction * juce::jlimit (a, z, exact);
}

void PitchBlock::process (juce::AudioBuffer<float>& b) noexcept
{
    const auto sr = (float) currentSpec.sampleRate;
    const auto glide = 1 - std::exp (-1 / (0.008f * sr));
    const auto wanted = wantedShift();
    wetness.setTargetValue (std::abs (wanted) > 0.02f ? 1.0f : 0.0f);
    blend.setTargetValue (mix.get() / 100);
    auto ratio = std::pow (2.0f, shift / 12);
    float* x[] { b.getWritePointer (0), b.getWritePointer (1) };
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        if (shift != wanted)
        {
            shift += (wanted - shift) * glide;
            if (std::abs (wanted - shift) < 0.001f)
                shift = wanted;
            ratio = std::exp2 (shift / 12);
            if (std::abs (ratio - guarded) > 0.02f * guarded || shift == wanted)
                designGuard (ratio);
        }
        for (size_t ch = 0; ch < 2; ++ch)
        {
            auto in = x[ch][i];
            for (auto& g : guard)
                g.process (&in, 1, (int) ch);
            lines[ch][(size_t) now] = in;
            gathered += in;
        }
        if (++filled >= step)
        {
            filled = 0;
            coarseNow = (coarseNow + 1) & coarseMask;
            coarse[(size_t) coarseNow] = std::exchange (gathered, 0.0f);
        }

        if (fade >= 1)
        {
            const auto length = juce::jmin (0.006f, 0.012f / ratio) * sr; // of the fade
            const auto travel = length * std::abs (ratio - 1);
            const auto shortest = (int) juce::jmax (0.005f * sr, 1.2f * travel), longest = shortest + (int) (0.017f * sr);
            auto jump = 0;
            if (ratio > 1 && delay < travel + 4)
                jump = bestJump ((int) delay, shortest, longest);
            else if (ratio < 1 && delay > longest + 4)
                jump = bestJump ((int) delay, -shortest, -longest);
            if (jump != 0)
            {
                oldDelay = delay;
                delay += jump;
                fade = 0;
                fadeStep = 1 / length;
            }
        }
        const auto w = wetness.getNextValue() * blend.getNextValue();
        for (size_t ch = 0; ch < 2; ++ch)
        {
            auto y = read (ch, delay);
            if (fade < 1)
                y = y * fade + read (ch, oldDelay) * (1 - fade);
            x[ch][i] += w * (y - x[ch][i]);
        }
        fade = juce::jmin (1.0f, fade + fadeStep);
        const auto limit = (double) (mask - 8);
        delay = juce::jlimit (2.0, limit, delay + 1 - ratio);
        oldDelay = juce::jlimit (2.0, limit, oldDelay + 1 - ratio);
        now = (now + 1) & mask;
    }
}
