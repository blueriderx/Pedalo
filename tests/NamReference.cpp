// Runs a model straight through NeuralAmpModelerCore, as the yardstick for our wrapper.
#include <filesystem>
#include <vector>
#include "NAM/get_dsp.h"

std::vector<float> renderNamReference (const std::filesystem::path& file, std::vector<float> in, int block)
{
    auto dsp = nam::get_dsp (file);
    dsp->Reset (dsp->GetExpectedSampleRate() > 0 ? dsp->GetExpectedSampleRate() : 48000.0, block);
    std::vector<float> out (in.size());
    for (size_t pos = 0; pos < in.size(); pos += (size_t) block)
    {
        auto *i = in.data() + pos, *o = out.data() + pos;
        dsp->process (&i, &o, (int) std::min ((size_t) block, in.size() - pos));
    }
    return out;
}
