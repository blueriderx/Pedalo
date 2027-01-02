#pragma once
// Helpers shared by the test files. operator new/delete, which count into trackedAllocations, live in Tests.cpp.
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <complex>
#include <iostream>
#include <vector>
#include "engine/Block.h"

inline thread_local bool trackAllocations = false;
inline std::atomic<int> trackedAllocations { 0 };

inline int failures = 0, checks = 0;
inline void check (bool ok, const juce::String& what)
{
    ++checks;
    if (! ok)
        ++failures;
    std::cout << (ok ? "  ok    " : "  FAIL  ") << what << std::endl;
}
inline void checkNear (double value, double expected, double tolerance, const juce::String& what)
{
    check (std::abs (value - expected) <= tolerance, what + ": " + juce::String (value, 5) + " (expected " + juce::String (expected, 5) + " +/- " + juce::String (tolerance, 5) + ")");
}

inline std::vector<float> sine (double f, double sr, int n, float a = 0.3f)
{
    std::vector<float> v ((size_t) n);
    for (int i = 0; i < n; ++i)
        v[(size_t) i] = a * (float) std::sin (juce::MathConstants<double>::twoPi * f * i / sr);
    return v;
}
inline std::vector<float> noise (int n, float a, int seed = 1)
{
    juce::Random r (seed);
    std::vector<float> v ((size_t) n);
    for (auto& x : v)
        x = a * (r.nextFloat() * 2 - 1);
    return v;
}
/** Amplitude of one frequency, measured over the tail of a signal (Hann window). */
inline double amplitude (const std::vector<float>& x, double f, double sr, int tail)
{
    std::complex<double> sum = 0;
    double weight = 0;
    const auto start = x.size() - (size_t) tail;
    for (int i = 0; i < tail; ++i)
    {
        const auto w = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / tail);
        sum += w * (double) x[start + (size_t) i] * std::polar (1.0, -juce::MathConstants<double>::twoPi * f * i / sr);
        weight += w;
    }
    return 2 * std::abs (sum) / weight;
}
inline double dB (double g) { return 20 * std::log10 (juce::jmax (1e-12, g)); }

inline std::vector<float> run (Block& b, const std::vector<float>& in, int block, std::vector<float>* right = nullptr)
{
    std::vector<float> l = in, r = in;
    for (size_t pos = 0; pos < in.size(); pos += (size_t) block)
    {
        float* ch[] { l.data() + pos, r.data() + pos };
        juce::AudioBuffer<float> view (ch, 2, (int) juce::jmin ((size_t) block, in.size() - pos));
        b.processBlock (view);
    }
    if (right != nullptr)
        *right = r;
    return l;
}
inline double maxDifference (const std::vector<float>& a, const std::vector<float>& b, size_t from = 0)
{
    double m = 0;
    for (size_t i = from; i < juce::jmin (a.size(), b.size()); ++i)
        m = juce::jmax (m, (double) std::abs (a[i] - b[i]));
    return m;
}

/** Gate, NAM, EQ and IR, waiting for files. (The app itself starts with a built-in amp and cabinet.) */
template <typename Session>
void loadFileChain (Session& s)
{
    while (! s.blocks().empty())
        s.remove (s.blocks()[0]->uid);
    for (auto type : { BlockType::gate, BlockType::nam, BlockType::eq, BlockType::ir })
        s.add (type);
}

void testEffects(); // EffectTests.cpp
void testBuiltInRigs(); // AmpTests.cpp
void testPractice(); // PracticeTests.cpp
void testSeparator(); // SeparatorTests.cpp
void testUpdater();
void testTone3000 (const juce::File& snapshots);
void testRig (const juce::File& snapshots); // UpdaterTests.cpp
int updateCommand (const juce::String& pretendedVersion);
int screenshotsCommand (const juce::File& folder); // Screenshots.cpp
int separateCommand (const juce::File& data, const juce::File& song);
