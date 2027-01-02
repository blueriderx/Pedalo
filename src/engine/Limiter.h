#pragma once
#include <algorithm>
#include <cmath>

/** The last stage before the sound card: turns down what would clip, and leaves everything below its ceiling alone, to the bit.
    No look-ahead, and so no latency: it catches a peak on its very sample and lets go over about 80 ms. */
class Limiter
{
public:
    static constexpr float ceiling = 0.966f; // -0.3 dBFS

    void prepare (double sampleRate)
    {
        release = (float) std::exp (-1.0 / (0.08 * sampleRate));
        gain = 1;
    }

    void process (float* l, float* r, int n) noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            const auto peak = std::max (std::abs (l[i]), std::abs (r[i]));
            gain = gain > 0.9999f ? 1.0f : 1 - (1 - gain) * release;
            if (peak * gain > ceiling)
                gain = ceiling / peak;
            l[i] *= gain;
            r[i] *= gain;
        }
    }

private:
    float gain = 1, release = 0;
};
