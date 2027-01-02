#include "Rhythm.h"

namespace
{
using Rows = std::initializer_list<std::pair<Drum, const char*>>;

/** A row is one character per step: '.' or '0' nothing, '1' soft, '2' normal, '3' accent. */
Pattern make (const char* id, const char8_t* korean, const char8_t* english, int stepsPerBeat, int beatsPerBar, float swing, Rows rows)
{
    Pattern p;
    p.id = id;
    p.korean = juce::String::fromUTF8 ((const char*) korean);
    p.english = juce::String::fromUTF8 ((const char*) english);
    p.stepsPerBeat = stepsPerBeat;
    p.beatsPerBar = beatsPerBar;
    p.swing = swing;
    p.steps = 0;
    for (auto [drum, row] : rows)
    {
        const auto length = (int) std::strlen (row);
        jassert (length <= Pattern::maxSteps);
        p.steps = juce::jmax (p.steps, length);
        for (int s = 0; s < length; ++s)
            p.hits[(size_t) drum][(size_t) s] = (juce::uint8) (row[s] >= '1' && row[s] <= '3' ? row[s] - '0' : 0);
    }
    return p;
}
}

const std::vector<Pattern>& Rhythm::builtIn()
{
    using enum Drum;
    static const std::vector<Pattern> patterns {
        make ("click-4-4", u8"메트로놈 4/4", u8"Metronome 4/4", 1, 4, 0, { { click, "3222" } }),
        make ("click-2-4", u8"메트로놈 2/4", u8"Metronome 2/4", 1, 2, 0, { { click, "32" } }),
        make ("click-3-4", u8"메트로놈 3/4", u8"Metronome 3/4", 1, 3, 0, { { click, "322" } }),
        make ("click-5-4", u8"메트로놈 5/4", u8"Metronome 5/4", 1, 5, 0, { { click, "32222" } }),
        make ("click-6-8", u8"메트로놈 6/8", u8"Metronome 6/8", 3, 2, 0, { { click, "311211" } }),
        make ("click-7-8", u8"메트로놈 7/8", u8"Metronome 7/8", 1, 7, 0, { { click, "3121211" } }),
        make ("click-8ths", u8"메트로놈 8분음표", u8"Metronome eighths", 2, 4, 0, { { click, "31212121" } }),
        make ("click-triplets", u8"메트로놈 셋잇단", u8"Metronome triplets", 3, 4, 0, { { click, "311211211211" } }),
        make ("click-16ths", u8"메트로놈 16분음표", u8"Metronome sixteenths", 4, 4, 0, { { click, "3111211121112111" } }),
        make ("rock", u8"록", u8"Rock", 4, 4, 0,
              { { kick, "3.......3.3....." }, { snare, "....3.......3..." }, { closedHat, "2.2.2.2.2.2.2.2." } }),
        make ("hard-rock", u8"하드 록", u8"Hard Rock", 4, 4, 0,
              { { kick, "3.....3.3.3....." }, { snare, "....3.......3..." }, { openHat, "2.2.2.2.2.2.2.2." }, { crash, "3..............." } }),
        make ("punk", u8"펑크 록", u8"Punk", 4, 4, 0,
              { { kick, "3...3...3...3..." }, { snare, "..3...3...3...3." }, { closedHat, "2.2.2.2.2.2.2.2." } }),
        make ("metal", u8"메탈 (투베이스)", u8"Metal (double kick)", 4, 4, 0,
              { { kick, "2222222222222222" }, { snare, "....3.......3..." }, { ride, "2...2...2...2..." }, { crash, "3..............." } }),
        make ("ballad", u8"발라드", u8"Ballad", 4, 4, 0,
              { { kick, "3......2..3....." }, { snare, "....3.......3..." }, { closedHat, "2.1.2.1.2.1.2.1." } }),
        make ("blues-shuffle", u8"블루스 셔플", u8"Blues Shuffle", 3, 4, 0,
              { { kick, "3.....3....." }, { snare, "...3.....3.." }, { ride, "2.12.12.12.1" } }),
        make ("funk", u8"펑크", u8"Funk", 4, 4, 0,
              { { kick, "3..2..3...2.2..." }, { snare, "....3..1.1..3..1" }, { closedHat, "2121212121212121" } }),
        make ("reggae", u8"레게 (원 드롭)", u8"Reggae (one drop)", 4, 4, 0,
              { { kick, "........3......." }, { snare, "........3......." }, { closedHat, "..2...2...2...2." } }),
        make ("disco", u8"디스코", u8"Disco", 4, 4, 0,
              { { kick, "3...3...3...3..." }, { snare, "....3.......3..." }, { closedHat, "2...2...2...2..." }, { openHat, "..2...2...2...2." } }),
        make ("bossa-nova", u8"보사노바", u8"Bossa Nova", 4, 4, 0,
              { { kick, "3..23..23..23..2" }, { click, "1..1..1...1..1.." }, { closedHat, "2.2.2.2.2.2.2.2." } }),
        make ("jazz-swing", u8"재즈 스윙", u8"Jazz Swing", 2, 4, 1,
              { { ride, "3.323.32" }, { closedHat, "..3...3." }, { kick, "1.1.1.1." } }),
        make ("waltz", u8"왈츠", u8"Waltz", 2, 3, 0,
              { { kick, "3....." }, { snare, "..2.2." }, { closedHat, "2.2.2." } }),
        make ("slow-6-8", u8"6/8 슬로", u8"6/8 Slow", 3, 2, 0,
              { { kick, "3....." }, { snare, "...3.." }, { closedHat, "211211" } }),
    };
    return patterns;
}

const char* Rhythm::drumId (Drum d)
{
    static const char* ids[] { "kick", "snare", "closedHat", "openHat", "ride", "tom", "crash", "click" };
    return ids[juce::jlimit (0, numDrums - 1, (int) d)];
}

Rhythm::Rhythm (std::atomic<float>& tempo) : bpm (tempo)
{
    setPattern (builtIn().front());
}

void Rhythm::setPattern (const Pattern& p)
{
    chosen = p;
    chosen.steps = juce::jlimit (1, Pattern::maxSteps, p.steps);
    chosen.stepsPerBeat = juce::jlimit (1, 8, p.stepsPerBeat);
    chosen.beatsPerBar = juce::jlimit (1, 16, p.beatsPerBar);
    chosen.swing = std::isfinite (p.swing) ? juce::jlimit (0.0f, 1.0f, p.swing) : 0.0f;
    for (auto& row : chosen.hits)
        for (auto& v : row)
            v = juce::jmin (v, (juce::uint8) 3);

    for (int d = 0; d < numDrums; ++d)
        for (int s = 0; s < Pattern::maxSteps; ++s)
            hits[(size_t) d][(size_t) s] = chosen.hits[(size_t) d][(size_t) s];
    steps = chosen.steps;
    stepsPerBeat = chosen.stepsPerBeat;
    beatsPerBar = chosen.beatsPerBar;
    swing = chosen.swing;
}

void Rhythm::setHit (Drum d, int s, int velocity)
{
    if (! juce::isPositiveAndBelow ((int) d, numDrums) || ! juce::isPositiveAndBelow (s, Pattern::maxSteps))
        return;
    const auto v = (juce::uint8) juce::jlimit (0, 3, velocity);
    chosen.hits[(size_t) d][(size_t) s] = v;
    hits[(size_t) d][(size_t) s] = v;
}

void Rhythm::start (int countInBars)
{
    startRequest = juce::jlimit (0, 8, countInBars) + 1;
    countingIn = countInBars > 0;
    running = true;
}

void Rhythm::stop()
{
    running = false;
    countingIn = false;
}

void Rhythm::setTrainer (bool on, float addBpm, int everyBars, float targetBpm)
{
    trainerAdd = std::isfinite (addBpm) ? juce::jlimit (-50.0f, 50.0f, addBpm) : 0.0f;
    trainerEvery = juce::jlimit (1, 64, everyBars);
    trainerTarget = std::isfinite (targetBpm) ? juce::jlimit (20.0f, 400.0f, targetBpm) : 120.0f;
    trainerOn = on;
}

Rhythm::Trainer Rhythm::trainer() const { return { trainerOn, trainerAdd, trainerEvery, trainerTarget }; }

void Rhythm::prepare (double sr)
{
    sampleRate = sr;
    for (auto& v : voices)
        v.amp = 0;
}

double Rhythm::barSamples() const noexcept
{
    if (! running.load (std::memory_order_relaxed))
        return 0;
    return 60.0 * sampleRate / juce::jlimit (20.0, 400.0, (double) bpm.load (std::memory_order_relaxed)) * beatsPerBar.load (std::memory_order_relaxed);
}

double Rhythm::samplesToBeat (bool barLine) const noexcept
{
    if (startRequest.load (std::memory_order_relaxed) > 0)
        return 0; // it starts with the next block
    const auto spb = juce::jmax (1, stepsPerBeat.load (std::memory_order_relaxed));
    const auto every = barLine ? juce::jmax (1, spb * beatsPerBar.load (std::memory_order_relaxed)) : spb;
    const auto steps = (every - counter % every) % every;
    const auto length = 60.0 * sampleRate / (juce::jlimit (20.0, 400.0, (double) bpm.load (std::memory_order_relaxed)) * spb);
    const auto late = spb % 2 == 0 && counter % 2 == 1 ? swing.load (std::memory_order_relaxed) * length / 3 : 0.0;
    return toHit - late + (double) steps * length;
}

void Rhythm::trigger (Drum d, float amp) noexcept
{
    auto* v = &voices[0];
    for (auto& candidate : voices)
        if (candidate.amp == 0 || candidate.age > v->age)
        {
            v = &candidate;
            if (candidate.amp == 0)
                break;
        }

    const auto decayOf = [this] (double seconds) { return (float) std::exp (-1.0 / (seconds * sampleRate)); };
    noiseSeed = noiseSeed * 1664525u + 1013904223u;
    *v = {};
    v->drum = d;
    v->amp = amp;
    v->seed = noiseSeed | 1;
    v->env = 1;
    switch (d)
    {
        case Drum::kick:      v->decay = decayOf (0.18); v->sweep = 1; v->sweepDecay = decayOf (0.03); v->frequency = 48; break;
        case Drum::snare:     v->decay = decayOf (0.09); v->sweep = 1; v->sweepDecay = decayOf (0.05); v->frequency = 185; break;
        case Drum::closedHat: v->decay = decayOf (0.018); break;
        case Drum::openHat:   v->decay = decayOf (0.22); break;
        case Drum::ride:      v->decay = decayOf (0.6); v->sweep = 1; v->sweepDecay = decayOf (0.12); v->frequency = 470; break;
        case Drum::tom:       v->decay = decayOf (0.2); v->sweep = 1; v->sweepDecay = decayOf (0.05); v->frequency = 105; break;
        case Drum::crash:     v->decay = decayOf (0.8); break;
        case Drum::click:
        case Drum::numDrums:  v->decay = decayOf (0.008); v->frequency = amp >= 1 ? 1600.0f : 1000.0f; break;
    }
}

float Rhythm::render (Voice& v) noexcept
{
    constexpr auto twoPi = juce::MathConstants<float>::twoPi;
    v.seed = v.seed * 1664525u + 1013904223u;
    const auto white = (float) (juce::int32) v.seed * (1.0f / 2147483648.0f);
    const auto bright = 0.5f * (white - v.previous); // a crude high-pass, enough for cymbals
    v.previous = white;
    const auto step = twoPi / (float) sampleRate;
    float out = 0;
    switch (v.drum)
    {
        case Drum::kick:
            v.phase += step * (v.frequency + 110 * v.sweep);
            out = std::sin (v.phase) * v.env + (v.age < 96 ? 0.3f * white : 0.0f);
            break;
        case Drum::snare:
            v.phase += step * v.frequency;
            out = 0.5f * std::sin (v.phase) * v.sweep + 0.7f * white * v.env;
            break;
        case Drum::closedHat: out = 0.6f * bright * v.env; break;
        case Drum::openHat:   out = 0.45f * bright * v.env; break;
        case Drum::ride:
            v.phase += step * v.frequency;
            out = 0.07f * (std::sin (v.phase) + std::sin (1.483f * v.phase) + std::sin (2.13f * v.phase) + std::sin (3.07f * v.phase)) * v.env
                + 0.15f * bright * v.sweep;
            break;
        case Drum::tom:
            v.phase += step * (v.frequency + 50 * v.sweep);
            out = 0.8f * std::sin (v.phase) * v.env;
            break;
        case Drum::crash: out = 0.45f * bright * v.env; break;
        case Drum::click:
        case Drum::numDrums:
            out = 0.6f * std::cos (v.phase) * v.env; // a cosine, so the click starts on its own sample
            v.phase += step * v.frequency;
            break;
    }
    v.env *= v.decay;
    v.sweep *= v.sweepDecay;
    ++v.age;
    const auto result = out * v.amp;
    if (v.env < 1e-4f && v.sweep < 1e-4f)
        v.amp = 0;
    return result;
}

bool Rhythm::process (float* l, float* r, int n) noexcept
{
    if (const auto request = startRequest.exchange (0, std::memory_order_acquire); request > 0)
    {
        counter = 0;
        toHit = 0;
        barsDone = 0;
        countInSteps = (request - 1) * juce::jmax (1, stepsPerBeat.load() * beatsPerBar.load());
    }
    const auto on = running.load (std::memory_order_relaxed);
    if (! on)
        step.store (-1, std::memory_order_relaxed);

    auto sounding = on;
    for (auto& v : voices)
        sounding = sounding || v.amp > 0;
    if (! sounding)
        return false;

    static constexpr float velocities[] { 0, 0.3f, 0.6f, 1.0f };
    const auto spb = juce::jmax (1, stepsPerBeat.load (std::memory_order_relaxed));
    const auto perBar = juce::jmax (1, spb * beatsPerBar.load (std::memory_order_relaxed));
    const auto swingSamples = [&] (juce::int64 k, double stepLength)
    {
        return spb % 2 == 0 && k % 2 == 1 ? swing.load (std::memory_order_relaxed) * stepLength / 3 : 0.0;
    };

    const auto target = juce::Decibels::decibelsToGain (gainDb.load (std::memory_order_relaxed));
    const auto start = gain;
    for (int i = 0; i < n; ++i)
    {
        while (on && toHit < 1)
        {
            const auto k = counter++;
            if (k < countInSteps)
            {
                if (k % spb == 0)
                    trigger (Drum::click, k % perBar == 0 ? 1.0f : 0.6f);
            }
            else
            {
                const auto p = k - countInSteps;
                if (p == 0)
                    countingIn.store (false, std::memory_order_relaxed);
                const auto s = (int) (p % juce::jlimit (1, Pattern::maxSteps, steps.load (std::memory_order_relaxed)));
                step.store (s, std::memory_order_relaxed);
                for (int d = 0; d < numDrums; ++d)
                    if (const auto v = juce::jmin ((int) hits[(size_t) d][(size_t) s].load (std::memory_order_relaxed), 3); v > 0)
                        trigger ((Drum) d, velocities[v]);

                if (p > 0 && p % perBar == 0 && trainerOn.load (std::memory_order_relaxed)
                    && ++barsDone % juce::jmax (1, trainerEvery.load (std::memory_order_relaxed)) == 0)
                {
                    const auto add = trainerAdd.load (std::memory_order_relaxed), goal = trainerTarget.load (std::memory_order_relaxed);
                    auto tempo = bpm.load (std::memory_order_relaxed);
                    if (add > 0 && tempo < goal)
                        tempo = juce::jmin (tempo + add, goal);
                    else if (add < 0 && tempo > goal)
                        tempo = juce::jmax (tempo + add, goal);
                    bpm.store (tempo, std::memory_order_relaxed);
                }
            }
            const auto stepLength = 60.0 * sampleRate / (juce::jlimit (20.0, 400.0, (double) bpm.load (std::memory_order_relaxed)) * spb);
            toHit += stepLength + swingSamples (k + 1, stepLength) - swingSamples (k, stepLength);
        }
        toHit -= 1;

        float x = 0;
        for (auto& v : voices)
            if (v.amp > 0)
                x += render (v);
        x *= start + (target - start) * (float) i / (float) n;
        l[i] += x;
        r[i] += x;
    }
    gain = target;
    return true;
}
