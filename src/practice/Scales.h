#pragma once
#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

/** Keys, scales and tunings, for the fretboard beside the jam tracks. */
namespace music
{
enum class Mode { major, minor, dorian, phrygian, lydian, mixolydian, aeolian, locrian };
inline constexpr const char* modeNames[] { "major", "minor", "dorian", "phrygian", "lydian", "mixolydian", "aeolian", "locrian" };

struct Key
{
    int root = 0; // 0 is C
    Mode mode = Mode::major;
    bool operator== (const Key&) const = default;
    int id() const { return root * 8 + (int) mode; }
    /** The major key with the same notes. */
    int parent() const
    {
        constexpr int down[] { 0, 9, 2, 4, 5, 7, 9, 11 };
        return (root - down[(int) mode] + 12) % 12;
    }
};

/** "Am", "F#", "B dorian"; nothing for anything else. */
inline std::optional<Key> parseKey (const juce::String& text)
{
    const auto letter = juce::String ("C D EF G A B").indexOfChar (text[0]);
    if (text.isEmpty() || letter < 0 || text[0] == ' ')
        return {};
    auto rest = text.substring (1);
    auto root = letter;
    if (rest.startsWithChar ('#') || rest.startsWithChar ('b'))
    {
        root += rest[0] == '#' ? 1 : 11;
        rest = rest.substring (1);
    }
    if (rest.isEmpty())
        return Key { root % 12, Mode::major };
    if (rest == "m")
        return Key { root % 12, Mode::minor };
    for (int m = 0; m < (int) std::size (modeNames); ++m)
        if (rest == juce::String (" ") + modeNames[m])
            return Key { root % 12, (Mode) m };
    return {};
}

struct Scale
{
    const char* name;
    std::vector<int> steps; // semitones above the root
    int parent;             // the root lies this far above the major scale that spells its notes
};
enum ScaleIndex { majorPentatonic, minorPentatonic, minorBlues, majorBlues, major, naturalMinor, dorian, phrygian, lydian, mixolydian, locrian, harmonicMinor, melodicMinor };
inline const std::vector<Scale>& scales()
{
    static const std::vector<Scale> all {
        { "Major pentatonic", { 0, 2, 4, 7, 9 }, 0 },         { "Minor pentatonic", { 0, 3, 5, 7, 10 }, 9 },
        { "Minor blues", { 0, 3, 5, 6, 7, 10 }, 9 },          { "Major blues", { 0, 2, 3, 4, 7, 9 }, 0 },
        { "Major (Ionian)", { 0, 2, 4, 5, 7, 9, 11 }, 0 },    { "Natural minor (Aeolian)", { 0, 2, 3, 5, 7, 8, 10 }, 9 },
        { "Dorian", { 0, 2, 3, 5, 7, 9, 10 }, 2 },            { "Phrygian", { 0, 1, 3, 5, 7, 8, 10 }, 4 },
        { "Lydian", { 0, 2, 4, 6, 7, 9, 11 }, 5 },            { "Mixolydian", { 0, 2, 4, 5, 7, 9, 10 }, 7 },
        { "Locrian", { 0, 1, 3, 5, 6, 8, 10 }, 11 },          { "Harmonic minor", { 0, 2, 3, 5, 7, 8, 11 }, 9 },
        { "Melodic minor", { 0, 2, 3, 5, 7, 9, 11 }, 9 } };
    return all;
}

/** A scale to begin with over this key. */
inline int suggested (const Key& k)
{
    switch (k.mode)
    {
        case Mode::major:      return majorPentatonic;
        case Mode::minor:
        case Mode::aeolian:    return minorPentatonic;
        case Mode::dorian:     return dorian;
        case Mode::phrygian:   return phrygian;
        case Mode::lydian:     return lydian;
        case Mode::mixolydian: return mixolydian;
        case Mode::locrian:    return locrian;
    }
    return majorPentatonic;
}

/** With flats in the keys that are written with flats (F, Bb, Eb, Ab, Db major and those with the same notes). */
inline juce::String noteName (int note, bool flats)
{
    static constexpr const char* sharp[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    static constexpr const char* flat[] { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
    return (flats ? flat : sharp)[((note % 12) + 12) % 12];
}
inline bool usesFlats (int root, int scale)
{
    const auto parent = (root - scales()[(size_t) scale].parent + 12) % 12;
    return parent == 5 || parent == 10 || parent == 3 || parent == 8 || parent == 1;
}

struct Tuning
{
    const char *korean, *english;
    std::vector<int> strings; // MIDI notes, the highest string first
};
struct Instrument
{
    const char *korean, *english;
    std::vector<Tuning> tunings;
};
inline const std::vector<Instrument>& instruments()
{
    static const char *standardKo = reinterpret_cast<const char*> (u8"표준");
    static const std::vector<Instrument> all {
        { reinterpret_cast<const char*> (u8"기타 6현"), "Guitar, 6 strings",
          { { standardKo, "Standard", { 64, 59, 55, 50, 45, 40 } },
            { reinterpret_cast<const char*> (u8"반음 내림"), "Half step down", { 63, 58, 54, 49, 44, 39 } },
            { reinterpret_cast<const char*> (u8"온음 내림"), "Whole step down", { 62, 57, 53, 48, 43, 38 } },
            { "Drop D", "Drop D", { 64, 59, 55, 50, 45, 38 } },
            { "DADGAD", "DADGAD", { 62, 57, 55, 50, 45, 38 } },
            { reinterpret_cast<const char*> (u8"오픈 G"), "Open G", { 62, 59, 55, 50, 43, 38 } } } },
        { reinterpret_cast<const char*> (u8"기타 7현"), "Guitar, 7 strings",
          { { standardKo, "Standard", { 64, 59, 55, 50, 45, 40, 35 } }, { "Drop A", "Drop A", { 64, 59, 55, 50, 45, 40, 33 } } } },
        { reinterpret_cast<const char*> (u8"베이스 4현"), "Bass, 4 strings",
          { { standardKo, "Standard", { 43, 38, 33, 28 } }, { "Drop D", "Drop D", { 43, 38, 33, 26 } } } },
        { reinterpret_cast<const char*> (u8"베이스 5현"), "Bass, 5 strings", { { standardKo, "Standard", { 43, 38, 33, 28, 23 } } } } };
    return all;
}
}
