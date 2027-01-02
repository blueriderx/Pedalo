#include "Practice.h"

bool Practice::isLooping() const
{
    const auto loop = looper.state();
    return loop == Looper::State::armed || loop == Looper::State::recording || loop == Looper::State::playing || loop == Looper::State::overdubbing;
}

void Practice::countIn (Counted what, double tempo)
{
    for (auto now = counting.load();; now = counting.load())
    {
        if ((now & starting) != 0)
        {
            juce::Thread::yield();
            continue;
        }
        const auto idle = (now & anything) == 0;
        if (idle)
        {
            countTempo = juce::jlimit (20.0, 400.0, std::isfinite (tempo) ? tempo : 120.0);
            beat = 0;
        }
        if (counting.compare_exchange_strong (now, (idle ? (now + 16) & 0x7ffffff0 : now) | what))
            return;
    }
}

bool Practice::cancelCount (int what)
{
    for (auto now = counting.load(); (now & (what | starting)) != 0; now = counting.load())
    {
        if ((now & starting) != 0)
            juce::Thread::yield();
        else if (counting.compare_exchange_strong (now, now & ~what))
            return true;
    }
    return false;
}

void Practice::pressLooper (double tempo)
{
    if (cancelCount (looperTake))
        return;
    if (looper.state() == Looper::State::empty && countInBars > 0 && ! looper.autoStart)
    {
        looper.allocate();
        countIn (looperTake, tempo);
    }
    else
        looper.press();
}

void Practice::stopLooper()
{
    if (! cancelCount (looperTake))
        looper.stop();
}

void Practice::prepare (AudioSpec spec)
{
    counting = counting & ~(anything | starting); // the device changed: nobody is counting along any more
    clickAmp = 0;
    sampleRate = spec.sampleRate;
    backing.setSize (2, spec.maxBlock);
    rhythm.prepare (spec.sampleRate);
    player.prepare (spec.sampleRate, spec.maxBlock);
    looper.prepare (spec.sampleRate);
    recorder.prepare (spec.sampleRate, spec.maxBlock);
}

void Practice::process (float* l, float* r, const float* dry, int n) noexcept
{
    // While counting, the block is cut at the beats, so that what was waiting starts on its very sample
    for (int pos = 0, length; pos < n; pos += length)
    {
        length = n - pos;
        if (const auto now = counting.load(); (now & anything) != 0)
        {
            if (const auto number = now / 16; number != count)
            {
                count = number;
                beatsDone = 0;
                beatsToCount = juce::jmax (1, countInBars.load()) * juce::jmax (1, rhythm.barBeats());
                beatLength = 60.0 * sampleRate / countTempo;
                toBeat = 0;
                justCounted = false;
            }
            if (rhythm.isRunning() && ! justCounted) // the rhythm has to get past a beat before it can tell the next
            {
                toBeat = rhythm.samplesToBeat (beatsDone == 0);
                beatLength = rhythm.barSamples() / juce::jmax (1, rhythm.barBeats());
            }
            justCounted = false;
            if (toBeat < 1)
            {
                onBeat();
                toBeat += beatLength;
                justCounted = true;
                length = juce::jmin (length, 16);
            }
            else if (toBeat > 32) // the last few samples are asked for again: by then the rhythm knows them exactly
                length = (int) juce::jmin ((double) length, toBeat - 16);
            else
                length = juce::jmin (length, (int) toBeat);
            toBeat -= length;
        }
        run (l + pos, r + pos, dry != nullptr ? dry + pos : nullptr, length);
    }
}

void Practice::onBeat() noexcept
{
    if (beatsDone == beatsToCount)
        return startCounted();
    const auto first = beatsDone % juce::jmax (1, rhythm.barBeats()) == 0;
    clickAmp = first ? 1.0f : 0.6f;
    clickEnv = 1;
    clickPhase = 0;
    clickFrequency = first ? 1600.0f : 1000.0f;
    beat = ++beatsDone;
}

void Practice::startCounted() noexcept
{
    auto now = counting.load();
    do
        if ((now & anything) == 0)
            return; // cancelled just now
    while (! counting.compare_exchange_weak (now, now | starting));
    if ((now & looperTake) != 0)
        looper.begin();
    if ((now & recorderTake) != 0)
        recorder.begin();
    if ((now & (recorderTake | songLoop)) != 0)
        player.play();
    counting = now & ~anything;
}

void Practice::addClick (float* l, float* r, int n) noexcept
{
    const auto gain = 0.6f * clickAmp * juce::Decibels::decibelsToGain (rhythm.gainDb.load (std::memory_order_relaxed));
    const auto step = juce::MathConstants<float>::twoPi * clickFrequency / (float) sampleRate;
    const auto decay = (float) std::exp (-1.0 / (0.008 * sampleRate));
    for (int i = 0; i < n; ++i)
    {
        const auto x = gain * clickEnv * std::cos (clickPhase);
        l[i] += x;
        r[i] += x;
        clickPhase += step;
        clickEnv *= decay;
    }
    if (clickEnv < 1e-4f)
        clickAmp = 0;
}

void Practice::run (float* l, float* r, const float* dry, int n) noexcept
{
    auto *bl = backing.getWritePointer (0), *br = backing.getWritePointer (1);
    std::fill_n (bl, n, 0.0f);
    std::fill_n (br, n, 0.0f);
    auto sounded = looper.process (l, r, bl, br, n, rhythm.barSamples());
    sounded = player.process (bl, br, n) || sounded;
    sounded = rhythm.process (bl, br, n) || sounded;
    if (recorder.process (l, r, dry, bl, br, n))
        takeStart = player.blockStart();
    if (clickAmp > 0)
        addClick (l, r, n); // only now: the looper and the recorder have what they need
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
    tree.setProperty ("countIn", countInBars.load(), nullptr);
    tree.setProperty ("rhythmGain", rhythm.gainDb.load(), nullptr);
    tree.setProperty ("trainer", trainer.on, nullptr);
    tree.setProperty ("trainerAdd", trainer.addBpm, nullptr);
    tree.setProperty ("trainerEvery", trainer.everyBars, nullptr);
    tree.setProperty ("trainerTarget", trainer.targetBpm, nullptr);
    tree.setProperty ("speed", player.speed.load(), nullptr);
    tree.setProperty ("semitones", player.semitones.load(), nullptr);
    tree.setProperty ("playerGain", player.gainDb.load(), nullptr);
    tree.setProperty ("looperGain", looper.gainDb.load(), nullptr);
    tree.setProperty ("looperAutoStart", looper.autoStart.load(), nullptr);
    tree.setProperty ("looperThreshold", looper.thresholdDb.load(), nullptr);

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
    countInBars = (int) number (tree, "countIn", 0, 0, 2);
    rhythm.gainDb = number (tree, "rhythmGain", 0, -60, 12);
    const Rhythm::Trainer t;
    rhythm.setTrainer ((bool) tree.getProperty ("trainer", false), number (tree, "trainerAdd", t.addBpm, -50, 50),
                       (int) number (tree, "trainerEvery", (float) t.everyBars, 1, 64), number (tree, "trainerTarget", t.targetBpm, 20, 400));
    player.speed = number (tree, "speed", 1, 0.25f, 1.5f);
    player.semitones = number (tree, "semitones", 0, -12, 12);
    player.gainDb = number (tree, "playerGain", 0, -60, 12);
    looper.gainDb = number (tree, "looperGain", 0, -60, 12);
    looper.autoStart = (bool) tree.getProperty ("looperAutoStart", false);
    looper.thresholdDb = number (tree, "looperThreshold", -40, -70, -20);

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
