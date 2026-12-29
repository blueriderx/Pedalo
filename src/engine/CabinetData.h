#pragma once
#include <array>
#include <iterator>

/** An impulse response that comes with the app, at 48 kHz. Origin and licence are in CabinetData.cpp. */
struct CabinetData
{
    const char* name;
    const float* samples;
    int length;
};

constexpr int numCabinetIrs = 5;
extern const std::array<CabinetData, numCabinetIrs> cabinetIrs;
