#include "AutoLevel.h"

using juce::Decibels;

void AutoLevel::start()
{
    if (current != State::idle)
        return;
    session.markStep();
    session.holdSteps = true;
    before = { { 0, session.engine.chainLevelDb.load() } };
    for (auto& b : session.blocks())
        before[b->uid] = b->trimDb;
    for (auto& b : session.blocks())
        b->trimDb = 0.0f;
    measure (State::blocks);
}

void AutoLevel::measure (State s)
{
    current = s;
    for (auto& b : session.blocks())
        b->peak = 0.0f;
    session.engine.startMeasuring();
}

float AutoLevel::progress() const
{
    if (current == State::idle)
        return 0;
    const auto part = juce::jmin (1.0, (double) session.engine.measuredSamples.load() / (secondsPerStep * session.engine.getSpec().sampleRate));
    return (float) (0.5 * part + (current == State::chain ? 0.5 : 0.0));
}

bool AutoLevel::update()
{
    if (current == State::idle || (double) session.engine.measuredSamples.load() < secondsPerStep * session.engine.getSpec().sampleRate)
        return false;
    if (current == State::blocks)
    {
        trimBlocks();
        measure (State::chain); // measured again rather than computed: what follows a trimmed block needn't be linear
        return false;
    }
    setChainLevel();
    session.engine.measuring = false;
    current = State::idle;
    session.holdSteps = false;
    session.sendChangeMessage();
    return true;
}

void AutoLevel::trimBlocks()
{
    auto reachedAmp = false;
    std::array<float, 3> carried {}; // how much quieter the signal already gets on the way here, by lane
    for (auto& b : session.blocks())
    {
        auto& lane = carried[(size_t) b->lane];
        if (b->type == BlockType::mix)
        {
            carried[0] = juce::jmax (carried[0] + carried[1], carried[0] + carried[2]); // the louder one
            continue;
        }
        reachedAmp = reachedAmp || isAmp (b->type);
        if (! reachedAmp || b->bypassed || b->faulted)
            continue;
        const auto upstream = lane + (b->lane == Lane::main ? 0.0f : carried[0]);
        if (const auto peak = Decibels::gainToDecibels (b->peak.load(), -100.0f) + upstream; peak > -1)
        {
            const auto trim = juce::jmax (-40.0f, -6 - peak);
            b->trimDb = trim;
            lane += trim;
        }
    }
}

void AutoLevel::setChainLevel()
{
    const auto& e = session.engine;
    const auto loudness = (float) (10 * std::log10 (juce::jmax (1e-12, e.measuredEnergy.load() / (2.0 * (double) e.measuredSamples.load()))));
    const auto peak = Decibels::gainToDecibels (e.measuredPeak.load(), -100.0f);
    if (peak > -90) // else there was nothing to hear
        session.engine.chainLevelDb = juce::jlimit (-40.0f, 24.0f, juce::jmin (targetLoudness - loudness, highestPeak - peak));
}

void AutoLevel::cancel()
{
    if (current == State::idle)
        return;
    session.engine.measuring = false;
    current = State::idle;
    session.holdSteps = false;
    undo();
}

void AutoLevel::undo()
{
    if (before.empty() || current != State::idle)
        return;
    session.engine.chainLevelDb = before[0];
    for (auto& b : session.blocks())
        if (const auto it = before.find (b->uid); it != before.end())
            b->trimDb = it->second;
    before.clear();
    session.sendChangeMessage();
}
