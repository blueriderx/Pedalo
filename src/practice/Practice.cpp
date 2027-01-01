#include "Practice.h"

bool Practice::isActive() const
{
    const auto loop = looper.state();
    return rhythm.isRunning() || player.isPlaying() || recorder.isRecording()
        || loop == Looper::State::recording || loop == Looper::State::playing || loop == Looper::State::overdubbing;
}

void Practice::prepare (AudioSpec spec)
{
    backing.setSize (2, spec.maxBlock);
    rhythm.prepare (spec.sampleRate);
    player.prepare (spec.sampleRate, spec.maxBlock);
    looper.prepare (spec.sampleRate);
    recorder.prepare (spec.sampleRate, spec.maxBlock);
}

void Practice::process (float* l, float* r, const float* dry, int n) noexcept
{
    auto *bl = backing.getWritePointer (0), *br = backing.getWritePointer (1);
    std::fill_n (bl, n, 0.0f);
    std::fill_n (br, n, 0.0f);
    auto sounded = looper.process (l, r, bl, br, n, rhythm.barSamples());
    sounded = player.process (bl, br, n) || sounded;
    sounded = rhythm.process (bl, br, n) || sounded;
    recorder.process (l, r, dry, bl, br, n);
    if (! sounded)
        return;
    for (int i = 0; i < n; ++i)
    {
        l[i] += bl[i];
        r[i] += br[i];
    }
}

//==============================================================================
namespace
{
float number (const juce::ValueTree& t, const juce::Identifier& id, float fallback, float lo, float hi)
{
    const auto v = (double) t.getProperty (id, fallback);
    return std::isfinite (v) ? (float) juce::jlimit ((double) lo, (double) hi, v) : fallback;
}
}

juce::ValueTree Practice::toTree() const
{
    juce::ValueTree tree ("PRACTICE");
    const auto trainer = rhythm.trainer();
    tree.setProperty ("rhythmGain", rhythm.gainDb.load(), nullptr);
    tree.setProperty ("trainer", trainer.on, nullptr);
    tree.setProperty ("trainerAdd", trainer.addBpm, nullptr);
    tree.setProperty ("trainerEvery", trainer.everyBars, nullptr);
    tree.setProperty ("trainerTarget", trainer.targetBpm, nullptr);
    tree.setProperty ("speed", player.speed.load(), nullptr);
    tree.setProperty ("semitones", player.semitones.load(), nullptr);
    tree.setProperty ("playerGain", player.gainDb.load(), nullptr);
    tree.setProperty ("looperGain", looper.gainDb.load(), nullptr);

    const auto p = rhythm.pattern();
    juce::ValueTree pattern ("PATTERN");
    pattern.setProperty ("id", p.id, nullptr);
    pattern.setProperty ("korean", p.korean, nullptr);
    pattern.setProperty ("english", p.english, nullptr);
    pattern.setProperty ("steps", p.steps, nullptr);
    pattern.setProperty ("stepsPerBeat", p.stepsPerBeat, nullptr);
    pattern.setProperty ("beatsPerBar", p.beatsPerBar, nullptr);
    pattern.setProperty ("swing", p.swing, nullptr);
    for (int d = 0; d < numDrums; ++d)
    {
        juce::String row;
        for (int s = 0; s < p.steps; ++s)
            row << (int) p.hits[(size_t) d][(size_t) s];
        pattern.setProperty (Rhythm::drumId ((Drum) d), row, nullptr);
    }
    tree.appendChild (pattern, nullptr);
    return tree;
}

void Practice::fromTree (const juce::ValueTree& tree)
{
    if (! tree.hasType ("PRACTICE"))
        return;
    rhythm.gainDb = number (tree, "rhythmGain", 0, -60, 12);
    const Rhythm::Trainer t;
    rhythm.setTrainer ((bool) tree.getProperty ("trainer", false), number (tree, "trainerAdd", t.addBpm, -50, 50),
                       (int) number (tree, "trainerEvery", (float) t.everyBars, 1, 64), number (tree, "trainerTarget", t.targetBpm, 20, 400));
    player.speed = number (tree, "speed", 1, 0.25f, 1.5f);
    player.semitones = number (tree, "semitones", 0, -12, 12);
    player.gainDb = number (tree, "playerGain", 0, -60, 12);
    looper.gainDb = number (tree, "looperGain", 0, -60, 12);

    if (const auto pattern = tree.getChildWithName ("PATTERN"); pattern.isValid())
    {
        Pattern p;
        p.id = pattern["id"].toString().substring (0, 64);
        p.korean = pattern["korean"].toString().substring (0, 64);
        p.english = pattern["english"].toString().substring (0, 64);
        p.steps = (int) number (pattern, "steps", 4, 1, Pattern::maxSteps);
        p.stepsPerBeat = (int) number (pattern, "stepsPerBeat", 1, 1, 8);
        p.beatsPerBar = (int) number (pattern, "beatsPerBar", 4, 1, 16);
        p.swing = number (pattern, "swing", 0, 0, 1);
        for (int d = 0; d < numDrums; ++d)
        {
            const auto row = pattern[Rhythm::drumId ((Drum) d)].toString();
            for (int s = 0; s < juce::jmin (row.length(), p.steps); ++s)
                if (const auto c = row[s]; c >= '0' && c <= '3')
                    p.hits[(size_t) d][(size_t) s] = (juce::uint8) (c - '0');
        }
        rhythm.setPattern (p);
    }
}
