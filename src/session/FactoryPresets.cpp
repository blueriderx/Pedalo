#include "FactoryPresets.h"

namespace
{
struct Setting { const char* id; float value; };
struct Part
{
    const char* type;
    std::vector<Setting> settings; // the others keep their default
    const char* lane = "";
};
struct Preset
{
    const char* name;
    std::vector<Part> chain;
};

// Amp models: 0 US Clean, 1 Tweed Crunch, 2 British Lead, 3 US Deluxe, 4 British Plexi, 5 British Chime, 6 Modern Lead.
// Cabinet models: 0 2x12 Open US, 1 2x12 Open UK, 2 4x12 Closed Vintage, 3 4x12 Closed Modern.
// Program changes choose presets by their place in this list: add new ones at the end.
// The cabinet's level makes all presets equally loud; the test "amps" measures that.
const std::vector<Preset>& presets()
{
    static const std::vector<Preset> all {
        { "US Clean", {
            { "gate", {} },
            { "compressor", { { "sustain", 3 } } },
            { "amp", { { "model", 0 }, { "gain", 4 }, { "mid", 6 } } },
            { "cabinet", { { "model", 0 }, { "level", -4 } } },
            { "reverb", { { "decay", 1.8f }, { "mix", 20 } } } } },
        { "Chorus Clean", {
            { "gate", {} },
            { "compressor", { { "sustain", 4 } } },
            { "amp", { { "model", 0 }, { "gain", 3.5f }, { "treble", 6 } } },
            { "cabinet", { { "model", 0 }, { "level", -1 } } },
            { "chorus", { { "rate", 0.7f }, { "depth", 55 } } },
            { "delay", { { "time", 380 }, { "repeat", 25 }, { "mix", 20 } } },
            { "reverb", { { "decay", 2.5f }, { "mix", 25 } } } } },
        { "Tremolo Clean", {
            { "gate", {} },
            { "compressor", { { "sustain", 3 } } },
            { "amp", { { "model", 0 }, { "gain", 4 } } },
            { "cabinet", { { "model", 0 }, { "level", -3 } } },
            { "tremolo", { { "rate", 5.5f }, { "depth", 45 } } },
            { "reverb", { { "decay", 2.8f }, { "mix", 35 } } } } },
        { "Tweed Crunch", {
            { "gate", {} },
            { "amp", { { "model", 1 }, { "gain", 6 } } },
            { "cabinet", { { "model", 1 }, { "level", -7.5f } } },
            { "reverb", { { "decay", 1.2f }, { "mix", 12 } } } } },
        { "Blues Lead", {
            { "gate", {} },
            { "overdrive", { { "drive", 4 }, { "tone", 5 }, { "level", 3 } } },
            { "amp", { { "model", 1 }, { "gain", 5 }, { "mid", 6 } } },
            { "cabinet", { { "model", 1 }, { "level", -10.5f } } },
            { "delay", { { "time", 320 }, { "repeat", 20 }, { "mix", 15 } } },
            { "reverb", { { "decay", 1.8f }, { "mix", 18 } } } } },
        { "Classic Rock", {
            { "gate", {} },
            { "amp", { { "model", 2 }, { "gain", 4.5f }, { "mid", 6 } } },
            { "cabinet", { { "model", 2 }, { "level", -8.5f } } },
            { "reverb", { { "decay", 1.2f }, { "mix", 10 } } } } },
        { "High Gain Rhythm", {
            { "gate", { { "threshold", -55 }, { "release", 50 } } },
            { "overdrive", { { "drive", 1 }, { "tone", 6 }, { "level", 8 } } }, // tightens the lows and pushes the amp
            { "amp", { { "model", 2 }, { "gain", 7 }, { "bass", 4 }, { "mid", 5 }, { "treble", 6 }, { "presence", 5 } } },
            { "cabinet", { { "model", 3 }, { "lowCut", 80 }, { "highCut", 9000 }, { "level", -8 } } } } },
        { "Singing Lead", {
            { "gate", { { "threshold", -58 } } },
            { "overdrive", { { "drive", 4 }, { "tone", 5 }, { "level", 6 } } },
            { "amp", { { "model", 2 }, { "gain", 6.5f }, { "mid", 7 } } },
            { "cabinet", { { "model", 2 }, { "lowCut", 80 }, { "level", -10 } } },
            { "delay", { { "time", 420 }, { "repeat", 32 }, { "mix", 25 } } },
            { "reverb", { { "decay", 2.2f }, { "mix", 18 } } } } },
        { "Fuzz Phase", {
            { "gate", { { "threshold", -58 } } },
            { "fuzz", { { "fuzz", 7 }, { "level", -3 } } },
            { "phaser", { { "rate", 0.4f } } },
            { "amp", { { "model", 1 }, { "gain", 4 } } },
            { "cabinet", { { "model", 2 }, { "level", -4.5f } } },
            { "delay", { { "time", 350 }, { "mix", 15 } } } } },
        { "Dual Amp", {
            { "gate", {} },
            { "amp", { { "model", 0 }, { "gain", 5 } }, "a" },
            { "cabinet", { { "model", 0 }, { "level", -1.5f } }, "a" },
            { "amp", { { "model", 2 }, { "gain", 4.5f } }, "b" },
            { "cabinet", { { "model", 2 }, { "level", -1.5f } }, "b" },
            { "mix", { { "panA", -60 }, { "panB", 60 } } },
            { "reverb", { { "decay", 1.5f }, { "mix", 15 } } } } },
        { "Deluxe Breakup", {
            { "gate", {} },
            { "amp", { { "model", 3 }, { "gain", 6.5f }, { "mid", 6 } } },
            { "cabinet", { { "model", 0 }, { "level", -10.5f } } },
            { "reverb", { { "decay", 2.0f }, { "mix", 22 } } } } },
        { "Plexi Rock", {
            { "gate", {} },
            { "amp", { { "model", 4 }, { "gain", 6 }, { "bass", 4 }, { "mid", 6 } } },
            { "cabinet", { { "model", 2 }, { "level", -11 } } },
            { "reverb", { { "decay", 1.4f }, { "mix", 12 } } } } },
        { "Chime Jangle", {
            { "gate", {} },
            { "compressor", { { "sustain", 3 } } },
            { "amp", { { "model", 5 }, { "gain", 3 }, { "treble", 6 } } },
            { "cabinet", { { "model", 1 }, { "level", -6.5f } } },
            { "delay", { { "time", 360 }, { "repeat", 22 }, { "mix", 16 } } },
            { "reverb", { { "decay", 1.8f }, { "mix", 18 } } } } },
        { "Modern Solo", {
            { "gate", { { "threshold", -55 } } },
            { "amp", { { "model", 6 }, { "gain", 5.5f }, { "bass", 4 }, { "mid", 6 } } },
            { "cabinet", { { "model", 3 }, { "lowCut", 80 }, { "highCut", 9000 }, { "level", -9 } } },
            { "delay", { { "time", 440 }, { "repeat", 30 }, { "mix", 22 } } },
            { "reverb", { { "decay", 2.0f }, { "mix", 16 } } } } },
    };
    return all;
}
}

juce::StringArray factory::presetNames()
{
    juce::StringArray names;
    for (auto& p : presets())
        names.add (p.name);
    return names;
}

juce::ValueTree factory::preset (int index)
{
    // No input and output gain: those belong to the player's guitar and speakers.
    juce::ValueTree tree ("PEDALO");
    tree.setProperty ("version", 1, nullptr);
    for (auto& part : presets()[(size_t) index].chain)
    {
        juce::ValueTree t ("BLOCK");
        t.setProperty ("type", part.type, nullptr);
        if (*part.lane != 0)
        {
            t.setProperty ("lane", part.lane, nullptr);
            tree.setProperty ("version", 2, nullptr); // as in Session::toTree
        }
        for (auto& s : part.settings)
            t.setProperty (s.id, s.value, nullptr);
        tree.appendChild (t, nullptr);
    }
    return tree;
}

void factory::writePresets (const juce::File& folder)
{
    folder.createDirectory();
    const auto names = presetNames();
    for (int i = 0; i < names.size(); ++i)
        if (const auto xml = preset (i).createXml())
            xml->writeTo (folder.getChildFile (names[i] + ".pedalo"));
}
