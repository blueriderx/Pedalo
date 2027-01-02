#pragma once
#include <juce_core/juce_core.h>
#include <cmath>

// Arithmetic that the circuits of Pedals.cpp and Drives.cpp share.
namespace pedals
{
inline constexpr double thermal = 0.02585; // V

/** An audio-taper pot: a tenth of its resistance at noon. */
inline double audioTaper (double x) noexcept { return (std::pow (81.0, x) - 1) / 80; }

/** Two diodes back to back (silicon, 1N914/1N4148, unless told otherwise) next to a conductance g, fed with a current: the voltage across them.

    Solves g v + 2 Is sinh (v / nVt) = i. Each half of the sum alone would need at least the voltage we look for,
    so the smaller of the two is above it, and from there Newton's method comes down without overshooting. */
inline constexpr double twoIs = 2 * 2.52e-9, nVt = 1.752 * thermal;
inline double diodePair (double g, double i, double twoIs = pedals::twoIs, double nVt = pedals::nVt) noexcept
{
    const auto wanted = std::abs (i);
    auto v = juce::jmin (wanted / g, nVt * std::asinh (wanted / twoIs));
    for (int k = 0; k < 8; ++k)
    {
        const auto e = std::exp (v / nVt), inverse = 1 / e;
        const auto change = (g * v + twoIs * 0.5 * (e - inverse) - wanted) / (g + twoIs / nVt * 0.5 * (e + inverse));
        v -= change;
        if (std::abs (change) < 1e-7)
            break;
    }
    return i < 0 ? -v : v;
}

/** The mean of a curve while its input goes from one value to the next in a straight line: the integral's difference over the
    distance. Sampling the curve itself instead would misplace every steep edge by up to a sample, which is heard as aliasing. */
inline double meanBetween (double from, double to, double integralFrom, double integralTo, double middle) noexcept
{
    return std::abs (to - from) < 1e-5 ? middle : (integralTo - integralFrom) / (to - from);
}
}
