// Undo and redo for the chain. A step holds on to the blocks themselves, so a deleted pedal, capture or plug-in comes back at once,
// as it was, without being loaded again. Steps are found by looking at the chain rather than by reporting each change: a knob is
// turned in many places (cards, the diagram, by MIDI), and one turn of it should be one step.
#include "Session.h"
#include "Language.h"
#include <juce_gui_basics/juce_gui_basics.h>

/** Knobs that follow a controller are left out: a pedal that is always moving would fill the history, and jump when it is undone. */
static BlockScene settingsOf (const Block& b)
{
    auto s = b.capture();
    std::erase_if (s.values, [&b] (auto& v) { return b.knobMidi.contains (v.first); });
    return s;
}

Session::Step Session::takeStep() const
{
    Step s { {}, engine.chainLevelDb, scene };
    for (auto& b : chain)
    {
        const auto* p = dynamic_cast<const PluginBlock*> (b.get());
        s.blocks.push_back ({ b, b->file, b->error, b->lane, b->scenes, b->trimDb, settingsOf (*b), p != nullptr ? p->shown : std::vector<PluginBlock::Shown>() });
    }
    return s;
}

/** The knob that stands elsewhere; "" if none. A plug-in may round what it is given. */
static juce::String turned (const Block& block, const BlockScene& x, const BlockScene& y)
{
    for (auto& [id, value] : x.values)
        if (const auto it = y.values.find (id); it != y.values.end() && std::abs (it->second - value) > (block.type == BlockType::plugin ? 1e-3f : 1e-6f))
            return id;
    return {};
}

static bool sameContent (const Block& x, const Block& y)
{
    const auto *p = dynamic_cast<const PluginBlock*> (&x), *q = dynamic_cast<const PluginBlock*> (&y);
    return &x == &y || (x.type == y.type && (p == nullptr || q == nullptr || p->description.isDuplicateOf (q->description)));
}

/** What was done to get from one step to the next, in a few words; empty if they are the same. */
juce::String Session::difference (const Step& from, const Step& to)
{
    const auto find = [] (const Step& s, int uid) { return std::find_if (s.blocks.begin(), s.blocks.end(), [uid] (auto& k) { return k.block->uid == uid; }); };
    const auto about = [] (const Kept& k, const juce::String& what) { return k.block->displayName() + ": " + what; };
    const auto isMix = [] (const Kept& k) { return k.block->type == BlockType::mix; };
    // The split first: it moves others, and may take some along
    if (const auto a = std::any_of (from.blocks.begin(), from.blocks.end(), isMix), b = std::any_of (to.blocks.begin(), to.blocks.end(), isMix); a != b)
        return b ? tr (u8"A/B 두 갈래로 나누기", u8"Split into lanes A and B") : tr (u8"한 갈래로 합치기", u8"Back to one lane");
    for (auto& k : from.blocks)
        if (find (to, k.block->uid) == to.blocks.end())
            return about (k, tr (u8"삭제", u8"removed"));
    for (auto& k : to.blocks)
        if (find (from, k.block->uid) == from.blocks.end())
            return about (k, tr (u8"추가", u8"added"));
    const auto orderWithout = [] (const Step& s, int uid)
    {
        std::vector<std::pair<int, Lane>> order;
        for (auto& k : s.blocks)
            if (k.block->uid != uid)
                order.emplace_back (k.block->uid, k.lane);
        return order;
    };
    if (orderWithout (from, 0) != orderWithout (to, 0))
    {
        for (auto& k : to.blocks) // the one that makes the difference
            if (orderWithout (from, k.block->uid) == orderWithout (to, k.block->uid))
                return about (k, tr (u8"옮기기", u8"moved"));
        return tr (u8"블록 옮기기", u8"blocks moved");
    }
    for (size_t i = 0; i < to.blocks.size(); ++i)
    {
        const auto& k = to.blocks[i];
        const auto& old = from.blocks[i];
        if (old.file != k.file || ! sameContent (*old.block, *k.block))
            return about (k, k.file != juce::File() ? k.file.getFileNameWithoutExtension() : tr (u8"바꾸기", u8"changed"));
    }
    if (from.level != to.level)
        return tr (u8"레벨 맞추기", u8"levels");
    juce::StringArray changes; // a scene sets many at once
    for (size_t i = 0; i < to.blocks.size(); ++i)
    {
        const auto &k = to.blocks[i], &old = from.blocks[i];
        if (old.scenes != k.scenes)
            return tr (u8"장면", u8"scenes");
        if (const auto id = turned (*k.block, old.settings, k.settings); id.isNotEmpty())
            changes.add (about (k, k.block->knobName (id)));
        else if (old.settings.bypassed != k.settings.bypassed)
            changes.add (about (k, k.settings.bypassed ? tr (u8"끄기", u8"off") : tr (u8"켜기", u8"on")));
        else if (old.shown != k.shown)
            changes.add (about (k, tr (u8"노브 고르기", u8"choice of knobs")));
        else if (old.trim != k.trim)
            changes.add (tr (u8"레벨 맞추기", u8"levels"));
    }
    return changes.size() > 1 && from.scene != to.scene ? tr (u8"장면", u8"scene") : changes[0];
}

void Session::markStep()
{
    if (quiet > 0 || holdSteps || switching || isLoading())
        return;
    auto now = takeStep();
    unsettled = false;
    sameSince = 0;
    latest = {}; // so that it holds on to nothing
    if (steps.empty())
    {
        steps.push_back (std::move (now));
        position = 0;
        return;
    }
    auto& last = steps[position];
    if (difference (last, now).isEmpty())
    {
        for (size_t i = 0; i < now.blocks.size(); ++i) // it may have been built anew, for the smaller version of a model
            last.blocks[i].block = now.blocks[i].block;
        last.scene = now.scene;
        return;
    }
    steps.erase (steps.begin() + (std::ptrdiff_t) position + 1, steps.end());
    steps.push_back (std::move (now));
    if (steps.size() > maxSteps)
        steps.erase (steps.begin());
    position = steps.size() - 1;
}

void Session::forgetSteps()
{
    steps.clear();
    position = 0;
    unsettled = rounding = false;
    latest = {};
}

/** From the timer: a change counts once it has rested for a moment, with no mouse button or finger down. */
void Session::watchSteps()
{
    if (quiet > 0 || holdSteps || switching)
        return;
    if (isLoading())
    {
        unsettled = ! steps.empty();
        return;
    }
    if (steps.empty())
        return markStep();
    auto now = takeStep();
    if (difference (steps[position], now).isEmpty())
    {
        markStep();
        rounding = false;
        return;
    }
    if (! unsettled || difference (latest, now).isNotEmpty() || juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown())
    {
        unsettled = true;
        latest = std::move (now);
        sameSince = 0;
        return;
    }
    if (++sameSince < 4)
        return;
    if (std::exchange (rounding, false) && onlyPluginsTurned (steps[position], now))
    {
        steps[position] = std::move (now); // what a plug-in made of the values it was given is no change by the player
        unsettled = false;
        return;
    }
    markStep();
}

bool Session::onlyPluginsTurned (const Step& from, Step to)
{
    for (size_t i = 0; i < to.blocks.size() && i < from.blocks.size(); ++i)
        if (to.blocks[i].block == from.blocks[i].block && to.blocks[i].block->type == BlockType::plugin)
            to.blocks[i].settings.values = from.blocks[i].settings.values;
    return difference (from, to).isEmpty();
}

juce::String Session::undo()
{
    markStep();
    if (steps.empty() || holdSteps)
        return {};
    if (isLoading()) // what is being loaded isn't a step yet: give it up
    {
        const auto what = difference (steps[position], takeStep());
        restore (steps[position]);
        return what.isNotEmpty() ? what : tr (u8"불러오기", u8"loading");
    }
    if (position == 0)
        return {};
    --position;
    const auto what = difference (steps[position], steps[position + 1]);
    restore (steps[position]);
    return what;
}

juce::String Session::redo()
{
    markStep();
    if (holdSteps || isLoading() || position + 1 >= steps.size())
        return {};
    ++position;
    const auto what = difference (steps[position - 1], steps[position]);
    restore (steps[position]);
    return what;
}

void Session::restore (const Step& step)
{
    const juce::ScopedValueSetter<int> still (quiet, quiet + 1);
    requests.clear(); // whatever is still being loaded comes too late
    const auto before = chain;
    auto structure = before.size() != step.blocks.size();
    chain.clear();
    for (size_t i = 0; i < step.blocks.size(); ++i)
    {
        const auto& k = step.blocks[i];
        auto& b = *k.block;
        // Controllers aren't part of the history: those given since then stay
        for (auto& now : before)
            if (now->uid == b.uid && now != k.block)
            {
                b.midi = now->midi;
                b.knobMidi = now->knobMidi;
                std::erase_if (b.knobMidi, [&b] (auto& m) { return ! b.hasKnob (m.first); });
            }
        if (std::find (before.begin(), before.end(), k.block) == before.end())
            b.rested = true;
        structure = structure || before[i] != k.block || b.lane != k.lane;
        b.loading = false;
        b.file = k.file;
        if (! b.faulted)
            b.error = k.error;
        b.lane = k.lane;
        b.scenes = k.scenes;
        b.trimDb = k.trim;
        if (auto* p = dynamic_cast<PluginBlock*> (&b))
            p->shown = k.shown;
        auto settings = k.settings;
        std::erase_if (settings.values, [&b] (auto& v) { return b.knobMidi.contains (v.first); });
        b.recall (settings);
        chain.push_back (k.block);
    }
    scene = step.scene;
    engine.chainLevelDb = step.level;
    unsettled = false;
    rounding = true;
    changed (structure);
    for (auto& b : Engine::Blocks (chain)) // the setting was changed while it was away
        if (auto* nam = dynamic_cast<NamBlock*> (b.get()); nam != nullptr && nam->light != lightNam && nam->getModel() != nullptr && nam->getModel()->info().hasLight)
            loadFile (b->uid, b->file);
}
