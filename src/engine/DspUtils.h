#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <complex>

namespace dsputil
{
/** RBJ-cookbook biquad. Coefficients can be changed on the audio thread: nothing allocates. */
struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    float z1[2] {}, z2[2] {};

    void reset() noexcept { z1[0] = z1[1] = z2[0] = z2[1] = 0; }

    void process (float* x, int n, int ch) noexcept
    {
        auto s1 = z1[ch], s2 = z2[ch];
        for (int i = 0; i < n; ++i)
        {
            const auto in = x[i];
            const auto y = b0 * in + s1;
            s1 = b1 * in - a1 * y + s2;
            s2 = b2 * in - a2 * y;
            x[i] = y;
        }
        z1[ch] = s1;
        z2[ch] = s2;
    }

    float magnitude (double freq, double sr) const noexcept
    {
        const auto z = std::polar (1.0, -juce::MathConstants<double>::twoPi * freq / sr);
        return (float) std::abs (((double) b0 + (double) b1 * z + (double) b2 * z * z)
                                 / (1.0 + (double) a1 * z + (double) a2 * z * z));
    }

    void lowPass (double sr, double f, double q) noexcept
    {
        const W w (sr, f, q);
        set ((1 - w.c) / 2, 1 - w.c, (1 - w.c) / 2, 1 + w.alpha, -2 * w.c, 1 - w.alpha);
    }

    void highPass (double sr, double f, double q) noexcept
    {
        const W w (sr, f, q);
        set ((1 + w.c) / 2, -(1 + w.c), (1 + w.c) / 2, 1 + w.alpha, -2 * w.c, 1 - w.alpha);
    }

    void peak (double sr, double f, double q, double dB) noexcept
    {
        const W w (sr, f, q);
        const auto A = std::pow (10.0, dB / 40.0);
        set (1 + w.alpha * A, -2 * w.c, 1 - w.alpha * A, 1 + w.alpha / A, -2 * w.c, 1 - w.alpha / A);
    }

    void shelf (double sr, double f, double dB, bool high) noexcept
    {
        const W w (sr, f, 0.7071);
        const auto A = std::pow (10.0, dB / 40.0);
        const auto s = 2 * std::sqrt (A) * w.alpha;
        const auto k = high ? -w.c : w.c; // the high shelf mirrors the low one
        const auto sign = high ? -1.0 : 1.0;
        set (A * ((A + 1) - (A - 1) * k + s), sign * 2 * A * ((A - 1) - (A + 1) * k), A * ((A + 1) - (A - 1) * k - s),
             (A + 1) + (A - 1) * k + s, sign * -2 * ((A - 1) + (A + 1) * k), (A + 1) + (A - 1) * k - s);
    }

private:
    struct W
    {
        W (double sr, double f, double q)
        {
            const auto w = juce::MathConstants<double>::twoPi * juce::jlimit (10.0, sr * 0.49, f) / sr;
            c = std::cos (w);
            alpha = std::sin (w) / (2 * q);
        }
        double c, alpha;
    };

    void set (double nb0, double nb1, double nb2, double na0, double na1, double na2) noexcept
    {
        b0 = (float) (nb0 / na0);
        b1 = (float) (nb1 / na0);
        b2 = (float) (nb2 / na0);
        a1 = (float) (na1 / na0);
        a2 = (float) (na2 / na0);
    }
};

/** A filter up to third order, given as the transfer function of a circuit: H(s) = (b0 + b1 s + ...) / (a0 + a1 s + ...).
    Bilinear transform, without prewarping. Coefficients can be changed on the audio thread. */
struct AnalogFilter
{
    using Polynomial = std::array<double, 4>;

    void design (double sr, const Polynomial& b, const Polynomial& a) noexcept
    {
        const auto n = discretise (sr, b), d = discretise (sr, a);
        for (size_t i = 0; i < 4; ++i)
        {
            num[i] = n[i] / d[0];
            den[i] = d[i] / d[0];
        }
    }
    void reset() noexcept { z = {}; }

    double process (double x) noexcept
    {
        const auto y = num[0] * x + z[0];
        z[0] = num[1] * x - den[1] * y + z[1];
        z[1] = num[2] * x - den[2] * y + z[2];
        z[2] = num[3] * x - den[3] * y;
        return y;
    }

    double magnitude (double freq, double sr) const noexcept
    {
        const auto w = std::polar (1.0, -juce::MathConstants<double>::twoPi * freq / sr);
        return std::abs ((num[0] + w * (num[1] + w * (num[2] + w * num[3]))) / (den[0] + w * (den[1] + w * (den[2] + w * den[3]))));
    }

private:
    // s = k (1 - z) / (1 + z), everything multiplied by (1 + z)^3
    static Polynomial discretise (double sr, const Polynomial& p) noexcept
    {
        const auto k = 2 * sr;
        const auto p1 = p[1] * k, p2 = p[2] * k * k, p3 = p[3] * k * k * k;
        return { p[0] + p1 + p2 + p3, 3 * p[0] + p1 - p2 - 3 * p3, 3 * p[0] - p1 - p2 + 3 * p3, p[0] - p1 + p2 - p3 };
    }
    Polynomial num { 1, 0, 0, 0 }, den { 1, 0, 0, 0 };
    std::array<double, 3> z {};
};

/** Offline Kaiser-windowed-sinc resampling for impulse responses.

    The result is scaled so that convolving at the new rate has the same frequency
    response as convolving at the original one. */
inline juce::AudioBuffer<float> resampleImpulse (const juce::AudioBuffer<float>& in, double from, double to)
{
    if (std::abs (from - to) < 0.5 || in.getNumSamples() == 0)
        return in;

    constexpr int zeroCrossings = 32;
    constexpr double beta = 9.0;
    const auto bessel = [] (double x)
    {
        double sum = 1, term = 1;
        for (int k = 1; k < 40; ++k)
        {
            term *= (x / (2 * k)) * (x / (2 * k));
            sum += term;
        }
        return sum;
    };

    const auto step = from / to;
    const auto cutoff = juce::jmin (1.0, to / from) * 0.97;
    const auto halfWidth = zeroCrossings / cutoff;
    const auto norm = bessel (beta);

    // The window is tabulated: evaluating it per tap would make long IRs slow to load.
    std::vector<double> window (4097);
    for (size_t i = 0; i < window.size(); ++i)
    {
        const auto r = (double) i / (double) (window.size() - 1);
        window[i] = bessel (beta * std::sqrt (juce::jmax (0.0, 1 - r * r))) / norm;
    }

    const auto numIn = in.getNumSamples();
    const auto numOut = (int) std::ceil (numIn / step);
    juce::AudioBuffer<float> out (in.getNumChannels(), numOut);

    for (int n = 0; n < numOut; ++n)
    {
        const auto centre = n * step;
        const auto first = juce::jmax (0, (int) std::ceil (centre - halfWidth));
        const auto last = juce::jmin (numIn - 1, (int) std::floor (centre + halfWidth));
        double sums[2] {};

        for (int k = first; k <= last; ++k)
        {
            const auto t = centre - k;
            const auto x = juce::MathConstants<double>::pi * cutoff * t;
            const auto pos = std::abs (t) / halfWidth * (double) (window.size() - 1);
            const auto i = juce::jmin ((size_t) pos, window.size() - 2);
            const auto w = window[i] + (pos - (double) i) * (window[i + 1] - window[i]);
            const auto h = cutoff * (std::abs (x) < 1e-9 ? 1.0 : std::sin (x) / x) * w;
            for (int ch = 0; ch < juce::jmin (2, in.getNumChannels()); ++ch)
                sums[ch] += h * in.getReadPointer (ch)[k];
        }
        for (int ch = 0; ch < juce::jmin (2, in.getNumChannels()); ++ch)
            out.setSample (ch, n, (float) (sums[ch] * step));
    }
    return out;
}
} // namespace dsputil
