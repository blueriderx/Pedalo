#pragma once
#include <juce_core/juce_core.h>
#include <vector>

/** Finds the tempo and the key of a recording. An estimate: a tempo may come out at half or double of what one would count. */
struct SongAnalysis
{
    double bpm = 0;    // 0: no steady beat found
    int tonic = -1;    // 0 = C to 11 = B, -1: no key found
    bool minor = false;
    int otherTonic = -1; // a key that fits nearly as well, or -1
    bool otherMinor = false;

    /** mix is for the beat, tonal for the key: the same without the drums, if they are apart. Mono, at about 11 kHz. */
    static SongAnalysis of (const std::vector<float>& mix, const std::vector<float>& tonal, double sampleRate);
    /** "C", "F#m" and so on, moved up by some semitones. Empty without a key. */
    static juce::String keyName (int tonic, bool minor, int semitones = 0);
    static juce::String tempoText (double bpm); // one decimal where it matters
    /** What is heard at this speed and transposition, as in "120 BPM · Am". Empty if nothing was found. */
    juce::String heard (float speed, float semitones) const;
};
