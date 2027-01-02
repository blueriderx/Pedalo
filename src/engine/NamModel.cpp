#include "NamModel.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

#include "NAM/get_dsp.h"
#include "NAM/slimmable.h"

// The resampler comes from iPlug2 and still expects these two of its definitions.
namespace iplug { static constexpr double PI = 3.14159265358979323846; }
static constexpr int DEFAULT_BLOCK_SIZE = 1024;
#include "dsp/ResamplingContainer/ResamplingContainer.h"

struct NamModel::Impl
{
    std::unique_ptr<nam::DSP> dsp;
    std::unique_ptr<dsp::ResamplingContainer<float, 1, 12>> resampler;
    std::function<void (float**, float**, int)> run;
};

NamModel::NamModel() : impl (std::make_unique<Impl>()) {}
NamModel::~NamModel() = default;

static std::string metaString (const nlohmann::json& meta, const char* key)
{
    if (meta.is_object())
        if (auto it = meta.find (key); it != meta.end() && it->is_string())
            return it->get<std::string>();
    return {};
}

std::unique_ptr<NamModel> NamModel::load (const std::filesystem::path& file, std::string& error)
{
    try
    {
        std::unique_ptr<NamModel> model (new NamModel());
        nam::dspData data;
        nam::DspLoadOptions options;
        options.prewarm = false; // prepare() does it, once the block size is known
        model->impl->dsp = nam::get_dsp (file, data, options);
        auto& dsp = *model->impl->dsp;

        if (dsp.NumInputChannels() != 1 || dsp.NumOutputChannels() != 1)
        {
            error = "Only mono models are supported";
            return nullptr;
        }

        dsp.SetPrewarmOnReset (true);

        auto& info = model->information;
        info.architecture = data.architecture;
        // Early captures don't state a rate; they were all made at 48 kHz.
        const auto rate = dsp.GetExpectedSampleRate();
        info.sampleRate = rate > 0.0 ? rate : 48000.0;
        info.hasLoudness = dsp.HasLoudness();
        info.loudness = info.hasLoudness ? dsp.GetLoudness() : 0.0;
        if (auto* slimmable = dynamic_cast<nam::SlimmableModel*> (&dsp))
            info.hasLight = ! slimmable->GetSlimmableSizeBreakpoints().empty();
        info.name = metaString (data.metadata, "name");
        info.gear = metaString (data.metadata, "gear_make");
        if (const auto gearModel = metaString (data.metadata, "gear_model"); ! gearModel.empty())
            info.gear += (info.gear.empty() ? "" : " ") + gearModel;
        info.tone = metaString (data.metadata, "tone_type");
        return model;
    }
    catch (const std::exception& e)
    {
        error = e.what();
    }
    catch (...)
    {
        error = "Unknown error";
    }
    return nullptr;
}

void NamModel::prepare (double sampleRate, int maxBlockSize)
{
    impl->resampler.reset();
    auto modelBlock = maxBlockSize;

    if (std::abs (sampleRate - information.sampleRate) > 0.5)
    {
        modelBlock = (int) std::ceil (maxBlockSize * information.sampleRate / sampleRate) + 1;
        impl->resampler = std::make_unique<dsp::ResamplingContainer<float, 1, 12>> (information.sampleRate);
        impl->resampler->Reset (sampleRate, maxBlockSize);
        impl->run = [d = impl->dsp.get()] (float** in, float** out, int n) { d->process (in, out, n); };
    }

    impl->dsp->Reset (information.sampleRate, modelBlock);
    if (isLight())
    {
        dynamic_cast<nam::SlimmableModel&> (*impl->dsp).SetSlimmableSize (0.0);
        // Some switch over in the next process(), and free the large model there: have that happen here
        std::vector<float> silence ((size_t) modelBlock), ignored ((size_t) modelBlock);
        auto *in = silence.data(), *out = ignored.data();
        impl->dsp->process (&in, &out, modelBlock);
        impl->dsp->Reset (information.sampleRate, modelBlock);
    }
}

void NamModel::process (const float* in, float* out, int numSamples) noexcept
{
    try
    {
        auto* input = const_cast<float*> (in);
        if (impl->resampler != nullptr)
            impl->resampler->ProcessBlock (&input, &out, numSamples, impl->run);
        else
            impl->dsp->process (&input, &out, numSamples);
    }
    catch (...)
    {
        std::fill_n (out, numSamples, 0.0f);
    }
}

int NamModel::latencySamples() const noexcept
{
    return impl->resampler != nullptr ? impl->resampler->GetLatency() : 0;
}
