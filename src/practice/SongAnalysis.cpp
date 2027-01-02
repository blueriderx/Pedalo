#include "SongAnalysis.h"
#include <juce_dsp/juce_dsp.h>
#include <cmath>
#include <numeric>

// Tempo: spectral flux, its autocorrelation, and the beat whose multiples fit it best, with a mild preference for usual tempos.
// Key: peaks of long spectra gathered by pitch class (after finding how the recording is tuned), compared with the key profiles
//   of J. Albrecht, D. Shanahan, "The Use of Large Corpora to Train a New Type of Key-Finding Algorithm" (Music Perception, 2013).

namespace
{
std::vector<float> spectrum (juce::dsp::FFT& fft, juce::dsp::WindowingFunction<float>& window, const std::vector<float>& x, size_t at)
{
    const auto n = (size_t) fft.getSize();
    std::vector<float> s (n * 2, 0.0f);
    std::copy_n (x.begin() + (std::ptrdiff_t) at, n, s.begin());
    window.multiplyWithWindowingTable (s.data(), n);
    fft.performFrequencyOnlyForwardTransform (s.data(), true);
    s.resize (n / 2);
    return s;
}

double findTempo (const std::vector<float>& x, double sr)
{
    constexpr int order = 10, size = 1 << order;
    const auto hop = (size_t) juce::roundToInt (sr / 100);
    const auto frameRate = sr / (double) hop;
    if ((double) x.size() < sr * 6)
        return 0;
    juce::dsp::FFT fft (order);
    juce::dsp::WindowingFunction<float> window ((size_t) size, juce::dsp::WindowingFunction<float>::hann);

    std::vector<double> onset;
    std::vector<float> last;
    for (size_t at = 0; at + (size_t) size <= x.size(); at += hop)
    {
        auto now = spectrum (fft, window, x, at);
        for (auto& v : now)
            v = std::log1p (v);
        double rise = 0;
        if (! last.empty())
            for (size_t i = 0; i < now.size(); ++i)
                rise += juce::jmax (0.0f, now[i] - last[i]);
        onset.push_back (rise);
        last = std::move (now);
    }

    // Only what stands out from its surroundings of a second
    std::vector<double> sum (onset.size() + 1, 0.0);
    std::partial_sum (onset.begin(), onset.end(), sum.begin() + 1);
    const auto around = (size_t) (frameRate / 2);
    std::vector<double> o (onset.size());
    for (size_t i = 0; i < o.size(); ++i)
    {
        const auto a = i > around ? i - around : 0, b = juce::jmin (o.size(), i + around);
        o[i] = juce::jmax (0.0, onset[i] - (sum[b] - sum[a]) / (double) (b - a));
    }
    const auto mean = std::accumulate (o.begin(), o.end(), 0.0) / (double) o.size();
    for (auto& v : o)
        v -= mean;

    const auto longest = juce::jmin (o.size() / 2, (size_t) (frameRate * 12));
    std::vector<double> ac (longest + 2, 0.0);
    for (size_t lag = 0; lag < ac.size(); ++lag)
    {
        double s = 0;
        for (size_t i = 0; i + lag < o.size(); ++i)
            s += o[i] * o[i + lag];
        ac[lag] = s / (double) (o.size() - lag);
    }
    if (ac[0] <= 0)
        return 0;
    // The mean over the first multiples of a beat
    const auto fit = [&] (double bpm, int beats)
    {
        const auto beat = 60 * frameRate / bpm;
        double s = 0;
        int n = 0;
        for (int k = 1; k <= beats && k * beat < (double) longest; ++k, ++n)
        {
            const auto at = k * beat;
            const auto i = (size_t) at;
            s += ac[i] + (at - (double) i) * (ac[i + 1] - ac[i]);
        }
        return n > 0 ? s / n / ac[0] : 0.0;
    };
    double best = 0, bestScore = 0;
    for (double bpm = 50; bpm <= 210; bpm *= 1.002)
    {
        const auto octaves = std::log2 (bpm / 115);
        if (const auto score = fit (bpm, 4) * std::exp (-0.5 * octaves * octaves / (0.8 * 0.8)); score > bestScore)
        {
            best = bpm;
            bestScore = score;
        }
    }
    if (best == 0 || fit (best, 4) < 0.08)
        return 0;
    // Distant beats tell the tempo exactly
    for (const auto beats : { 8, 64 })
    {
        const auto centre = best, reach = beats == 8 ? 0.015 : 0.004;
        double top = -1;
        for (double bpm = centre * (1 - reach); bpm <= centre * (1 + reach); bpm += 0.01)
            if (const auto f = fit (bpm, beats); f > top)
            {
                top = f;
                best = bpm;
            }
    }
    return best;
}

void findKey (const std::vector<float>& x, double sr, SongAnalysis& found)
{
    constexpr int order = 13, size = 1 << order;
    if (x.size() < (size_t) size * 4)
        return;
    juce::dsp::FFT fft (order);
    juce::dsp::WindowingFunction<float> window ((size_t) size, juce::dsp::WindowingFunction<float>::hann);
    struct Peak { double pitch, weight; }; // semitones over C
    std::vector<Peak> peaks;
    const auto binHz = sr / size;
    double tuneX = 0, tuneY = 0;
    for (size_t at = 0; at + (size_t) size <= x.size(); at += (size_t) size / 2)
    {
        const auto s = spectrum (fft, window, x, at);
        const auto loudest = *std::max_element (s.begin(), s.end());
        if (loudest < 1)
            continue; // silence
        const auto first = peaks.size();
        double total = 0;
        for (auto i = (size_t) (60 / binHz); i < (size_t) (2000 / binHz); ++i)
            if (s[i] > s[i - 1] && s[i] >= s[i + 1] && s[i] > loudest * 0.02f)
            {
                const double a = std::log (s[i - 1] + 1e-9), b = std::log (s[i] + 1e-9), c = std::log (s[i + 1] + 1e-9);
                const auto bend = a - 2 * b + c;
                const auto hz = ((double) i + (bend < 0 ? 0.5 * (a - c) / bend : 0.0)) * binHz;
                const auto pitch = 69 + 12 * std::log2 (hz / 440);
                const auto weight = std::sqrt ((double) s[i]);
                peaks.push_back ({ pitch, weight });
                total += weight;
            }
        for (auto i = first; i < peaks.size(); ++i) // every moment counts the same
        {
            auto& p = peaks[i];
            p.weight /= total;
            tuneX += p.weight * std::cos (juce::MathConstants<double>::twoPi * p.pitch);
            tuneY += p.weight * std::sin (juce::MathConstants<double>::twoPi * p.pitch);
        }
    }
    if (peaks.empty())
        return;
    const auto tuning = std::atan2 (tuneY, tuneX) / juce::MathConstants<double>::twoPi;
    std::array<double, 12> chroma {};
    for (const auto& p : peaks)
    {
        const auto pitch = p.pitch - tuning, nearest = std::round (pitch);
        const auto off = (pitch - nearest) / 0.25;
        chroma[(size_t) ((((int) nearest) % 12 + 12) % 12)] += p.weight * std::exp (-0.5 * off * off);
    }

    constexpr std::array<double, 12> major { .238, .006, .111, .006, .137, .094, .016, .214, .009, .080, .008, .081 };
    constexpr std::array<double, 12> minor { .220, .006, .104, .123, .019, .103, .012, .214, .062, .022, .061, .052 };
    const auto correlation = [&chroma] (const std::array<double, 12>& profile, int tonic)
    {
        double mc = 0, mp = 0, cp = 0, cc = 0, pp = 0;
        for (size_t i = 0; i < 12; ++i)
        {
            mc += chroma[i] / 12;
            mp += profile[i] / 12;
        }
        for (size_t i = 0; i < 12; ++i)
        {
            const auto c = chroma[(i + (size_t) tonic) % 12] - mc, p = profile[i] - mp;
            cp += c * p;
            cc += c * c;
            pp += p * p;
        }
        return cc > 0 ? cp / std::sqrt (cc * pp) : 0.0;
    };
    double best = 0, second = 0;
    for (int k = 0; k < 24; ++k)
    {
        const auto c = correlation (k < 12 ? major : minor, k % 12);
        if (c > best)
        {
            second = best;
            found.otherTonic = found.tonic;
            found.otherMinor = found.minor;
            best = c;
            found.tonic = k % 12;
            found.minor = k >= 12;
        }
        else if (c > second)
        {
            second = c;
            found.otherTonic = k % 12;
            found.otherMinor = k >= 12;
        }
    }
    if (best < 0.5) // noise, or music without a key
        found.tonic = -1;
    if (found.tonic < 0 || best - second > 0.06)
        found.otherTonic = -1;
}
}

SongAnalysis SongAnalysis::of (const std::vector<float>& mix, const std::vector<float>& tonal, double sampleRate)
{
    SongAnalysis a;
    a.bpm = findTempo (mix, sampleRate);
    findKey (tonal, sampleRate, a);
    return a;
}

juce::String SongAnalysis::keyName (int tonic, bool minor, int semitones)
{
    if (tonic < 0)
        return {};
    constexpr const char* majors[] { "C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    constexpr const char* minors[] { "Cm", "C#m", "Dm", "Ebm", "Em", "Fm", "F#m", "Gm", "G#m", "Am", "Bbm", "Bm" };
    return (minor ? minors : majors)[((tonic + semitones) % 12 + 12) % 12];
}

juce::String SongAnalysis::tempoText (double bpm)
{
    return std::abs (bpm - std::round (bpm)) < 0.15 ? juce::String (juce::roundToInt (bpm)) : juce::String (bpm, 1);
}

juce::String SongAnalysis::heard (float speed, float semitones) const
{
    juce::StringArray parts;
    if (bpm > 0)
        parts.add (tempoText (bpm * speed) + " BPM");
    if (const auto key = keyName (tonic, minor, juce::roundToInt (semitones)); key.isNotEmpty())
        parts.add (key);
    return parts.joinIntoString (juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")));
}
