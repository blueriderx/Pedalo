#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <optional>

/** YIN pitch detection, for the tuner. Runs on the message thread. */
class PitchDetector
{
public:
    static constexpr int windowSize = 8192; // room for two periods of a low B even at 96 kHz

    struct Note
    {
        juce::String name;
        float cents = 0;
    };

    static std::optional<float> detect (const float* x, int size, double sampleRate, float minHz = 25.0f, float maxHz = 1400.0f)
    {
        const auto half = size / 2;
        const auto maxLag = juce::jmin (half - 2, (int) (sampleRate / minHz));
        const auto minLag = juce::jmax (2, (int) (sampleRate / maxHz));

        double energy = 0;
        for (int i = 0; i < size; ++i)
            energy += x[i] * x[i];
        if (std::sqrt (energy / size) < 0.0006) // about -64 dBFS
            return {};

        // Cumulative-mean-normalised difference function.
        std::vector<float> d ((size_t) maxLag + 2, 1.0f);
        double running = 0;
        for (int lag = 1; lag <= maxLag + 1; ++lag)
        {
            float sum = 0;
            for (int i = 0; i < half; ++i)
            {
                const auto diff = x[i] - x[i + lag];
                sum += diff * diff;
            }
            running += sum;
            d[(size_t) lag] = running > 0 ? (float) (sum * lag / running) : 1.0f;
        }

        for (int lag = minLag; lag <= maxLag; ++lag)
        {
            if (d[(size_t) lag] >= 0.15f)
                continue;
            while (lag < maxLag && d[(size_t) lag + 1] < d[(size_t) lag])
                ++lag;
            const auto a = d[(size_t) lag - 1], b = d[(size_t) lag], c = d[(size_t) lag + 1];
            const auto denominator = a - 2 * b + c;
            const auto offset = std::abs (denominator) > 1e-12f ? 0.5f * (a - c) / denominator : 0.0f;
            return (float) (sampleRate / ((float) lag + juce::jlimit (-1.0f, 1.0f, offset)));
        }
        return {};
    }

    static Note toNote (float hz, float a4 = 440.0f)
    {
        const auto midi = 69.0f + 12.0f * std::log2 (hz / a4);
        const auto nearest = juce::roundToInt (midi);
        return { juce::MidiMessage::getMidiNoteName (nearest, true, true, 4), (midi - (float) nearest) * 100.0f };
    }
};
