#include "PluginBlock.h"
#include "PluginReaper.h"

PluginBlock::PluginBlock (juce::PluginDescription d, juce::MemoryBlock s, std::unique_ptr<juce::AudioPluginInstance> p)
    : Block (BlockType::plugin), description (std::move (d)), instance (std::move (p)), state (std::move (s))
{
    if (instance != nullptr && ! state.isEmpty())
        instance->setStateInformation (state.getData(), (int) state.getSize());
}

PluginBlock::~PluginBlock() { PluginReaper::add (std::move (instance)); }

bool PluginBlock::configureLayout (juce::AudioPluginInstance& p)
{
    const auto stereo = juce::AudioChannelSet::stereo(), mono = juce::AudioChannelSet::mono();
    const std::pair<juce::AudioChannelSet, juce::AudioChannelSet> candidates[] { { stereo, stereo }, { mono, stereo }, { mono, mono } };

    if (p.getBusCount (true) == 0 || p.getBusCount (false) == 0)
        return false;

    for (auto& [in, out] : candidates)
    {
        auto layout = p.getBusesLayout();
        for (auto& bus : layout.inputBuses)
            bus = juce::AudioChannelSet::disabled(); // side-chains
        for (auto& bus : layout.outputBuses)
            bus = juce::AudioChannelSet::disabled();
        layout.inputBuses.getReference (0) = in;
        layout.outputBuses.getReference (0) = out;
        if (p.setBusesLayout (layout))
            return true;
    }

    // It insists on its own layout: fine, as long as audio goes both in and out.
    return p.getMainBusNumInputChannels() > 0 && p.getMainBusNumOutputChannels() > 0;
}

juce::MemoryBlock PluginBlock::currentState() const
{
    auto result = state;
    if (instance != nullptr)
    {
        result.reset();
        instance->getStateInformation (result);
    }
    return result;
}

void PluginBlock::saveExtra (juce::ValueTree& tree)
{
    if (const auto xml = description.createXml())
        tree.setProperty ("plugin", xml->toString (juce::XmlElement::TextFormat().singleLine().withoutHeader()), nullptr);
    tree.setProperty ("state", currentState().toBase64Encoding(), nullptr);
}

void PluginBlock::prepare()
{
    if (instance == nullptr)
        return;

    instance->releaseResources();
    instance->setNonRealtime (false);
    instance->setRateAndBufferSizeDetails (currentSpec.sampleRate, currentSpec.maxBlock);
    instance->prepareToPlay (currentSpec.sampleRate, currentSpec.maxBlock);
    numIns = instance->getMainBusNumInputChannels();
    numOuts = instance->getMainBusNumOutputChannels();
    scratch.setSize (juce::jmax (2, instance->getTotalNumInputChannels(), instance->getTotalNumOutputChannels()), currentSpec.maxBlock);
    midi.ensureSize (2048);
}

void PluginBlock::process (juce::AudioBuffer<float>& b) noexcept
{
    if (instance == nullptr)
        return;

    const juce::ScopedLock lock (instance->getCallbackLock());
    if (instance->isSuspended())
        return;

    const auto n = b.getNumSamples();
    juce::AudioBuffer<float> view (scratch.getArrayOfWritePointers(), scratch.getNumChannels(), n);
    view.clear();

    if (numIns == 1)
    {
        view.addFrom (0, 0, b, 0, 0, n, 0.5f); // view was cleared above
        view.addFrom (0, 0, b, 1, 0, n, 0.5f);
    }
    else
    {
        view.copyFrom (0, 0, b, 0, 0, n);
        view.copyFrom (1, 0, b, 1, 0, n);
    }

    midi.clear();
    instance->processBlock (view, midi);

    b.copyFrom (0, 0, view, 0, 0, n);
    b.copyFrom (1, 0, view, numOuts > 1 ? 1 : 0, 0, n);
}
