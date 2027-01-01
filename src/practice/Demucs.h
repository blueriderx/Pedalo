#pragma once
#include <functional>
#include <memory>
#include <string>

/** demucs.cpp (htdemucs_6s) behind a plain interface: its Eigen, built with other settings than NAM's, stays out of the rest of the app. */
namespace demucs
{
struct Model;
struct Deleter { void operator() (Model*) const; };
using ModelPtr = std::unique_ptr<Model, Deleter>;

/** nullptr when the file can't be read. Check its size and SHA-256 first: the library exits the process on some malformed files. */
ModelPtr load (const std::string& file);

/** 44.1 kHz stereo in; 12 channels out: drums, bass, other, vocals, guitar, piano, each left and right.
    `progress` gets 0..1 and may throw to cancel. The input must not be silent: the library divides by its standard deviation. */
void separate (const Model&, const float* left, const float* right, int numSamples, float* const* out, const std::function<void (float)>& progress);
}
