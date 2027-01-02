#include "Tone.h"

using juce::Decibels;

void ToneBlock::prepare()
{
    for (size_t i = 0; i < knobs.size(); ++i)
        now[i] = knobs[i]->get();
    for (auto& f : filters)
        f.reset();
    design (now);
    outGain.reset (currentSpec.sampleRate, 0.02);
    outGain.setCurrentAndTargetValue (Decibels::decibelsToGain (level->get()));
}

void ToneBlock::process (juce::AudioBuffer<float>& b) noexcept
{
    const auto total = b.getNumSamples();
    auto *l = b.getWritePointer (0), *r = b.getWritePointer (1);
    for (int start = 0; start < total; start += 8)
    {
        const auto n = juce::jmin (8, total - start);
        bool moved = false;
        for (size_t i = 0; i < knobs.size(); ++i)
            if (const auto to = knobs[i]->get(); now[i] != to)
            {
                now[i] += (to - now[i]) * (1.0f - std::exp (-(float) n / (0.015f * (float) currentSpec.sampleRate)));
                if (std::abs (to - now[i]) < 0.005f)
                    now[i] = to;
                moved = true;
            }
        if (moved)
            design (now);
        for (size_t i = 0; i < used; ++i)
        {
            filters[i].process (l + start, n, 0);
            filters[i].process (r + start, n, 1);
        }
    }
    outGain.setTargetValue (Decibels::decibelsToGain (level->get()));
    for (int i = 0; i < total; ++i)
    {
        const auto g = outGain.getNextValue();
        l[i] *= g;
        r[i] *= g;
    }
}

//==============================================================================
CleanBoostBlock::CleanBoostBlock() : ToneBlock (BlockType::cleanBoost)
{
    level = &add ("level", "Boost", 0, 24, 6, "dB");
    knobs = { &add ("bass", "Bass", -12, 12, 0, "dB"), &add ("treble", "Treble", -12, 12, 0, "dB") };
    used = 2;
}

void CleanBoostBlock::design (const std::array<float, most>& v) noexcept
{
    filters[0].shelf (currentSpec.sampleRate, 160, v[0], false);
    filters[1].shelf (currentSpec.sampleRate, 2500, v[1], true);
}

//==============================================================================
GraphicEqBlock::GraphicEqBlock() : ToneBlock (BlockType::graphicEq)
{
    static constexpr const char* ids[] { "b100", "b200", "b400", "b800", "b1600", "b3200", "b6400" };
    static constexpr const char* names[] { "100", "200", "400", "800", "1.6k", "3.2k", "6.4k" };
    for (size_t i = 0; i < centres.size(); ++i)
        knobs.push_back (&add (ids[i], names[i], -12, 12, 0, "dB"));
    level = &add ("level", "Level", -24, 24, 0, "dB");
    used = centres.size();
}

void GraphicEqBlock::design (const std::array<float, most>& v) noexcept
{
    for (size_t i = 0; i < centres.size(); ++i)
        filters[i].peak (currentSpec.sampleRate, centres[i], 1.4, v[i]); // 1.4: an octave wide
}

//==============================================================================
AcousticBlock::AcousticBlock() : ToneBlock (BlockType::acoustic)
{
    knobs = { &add ("body", "Body", 0, 10, 5, ""), &add ("top", "Top", 0, 10, 5, "") };
    level = &add ("level", "Level", -24, 24, 0, "dB");
    used = 6;
}

void AcousticBlock::design (const std::array<float, most>& v) noexcept
{
    // The air and the top of a dreadnought resonate near 100 and 200 Hz. All the amounts are chosen, not measured.
    const auto sr = currentSpec.sampleRate;
    filters[0].highPass (sr, 65, 0.8);
    filters[1].peak (sr, 105, 1.8, 0.9 * v[0]);
    filters[2].peak (sr, 205, 2.2, 0.7 * v[0]);
    filters[3].peak (sr, 750, 0.7, -8);
    filters[4].peak (sr, 2600, 1.0, -5); // where a pickup and its cable resonate
    filters[5].shelf (sr, 5000, 1.4 * v[1], true);
}

//==============================================================================
VolumeBlock::VolumeBlock()
    : Block (BlockType::volume),
      position (add ("position", "Position", 0, 100, 100, "%")),
      minimum (add ("minimum", "Minimum", 0, 100, 0, "%")) {}

float VolumeBlock::wanted() const noexcept
{
    // Like an audio-taper pot: half way down is about -18 dB
    const auto p = minimum.get() / 100 + (1 - minimum.get() / 100) * position.get() / 100;
    return p * p * p;
}

void VolumeBlock::prepare()
{
    gain.reset (currentSpec.sampleRate, 0.02);
    gain.setCurrentAndTargetValue (wanted());
}

void VolumeBlock::process (juce::AudioBuffer<float>& b) noexcept
{
    gain.setTargetValue (wanted());
    auto *l = b.getWritePointer (0), *r = b.getWritePointer (1);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const auto g = gain.getNextValue();
        l[i] *= g;
        r[i] *= g;
    }
}
