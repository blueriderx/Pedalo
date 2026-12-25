#pragma once
#include <juce_audio_basics/juce_audio_basics.h>

/** Which footswitch: a controller, note or program number on one channel. */
struct MidiTrigger
{
    enum class Kind { none, cc, note, program };
    Kind kind = Kind::none;
    int channel = 1, number = 0;

    bool operator== (const MidiTrigger&) const = default;
    explicit operator bool() const { return kind != Kind::none; }

    juce::String describe() const
    {
        if (kind == Kind::none)
            return {};
        return juce::String (kind == Kind::cc ? "CC " : kind == Kind::note ? "Note " : "PC ") + juce::String (number) + juce::String (u8" · ch ") + juce::String (channel);
    }

    juce::String toString() const { return kind == Kind::none ? juce::String() : juce::String ((int) kind) + ":" + juce::String (channel) + ":" + juce::String (number); }

    static MidiTrigger fromString (const juce::String& s)
    {
        const auto p = juce::StringArray::fromTokens (s, ":", {});
        if (p.size() != 3)
            return {};
        const auto k = p[0].getIntValue(), c = p[1].getIntValue(), n = p[2].getIntValue();
        if (k < 1 || k > 3 || c < 1 || c > 16 || n < 0 || n > 127)
            return {};
        return { (Kind) k, c, n };
    }
};
