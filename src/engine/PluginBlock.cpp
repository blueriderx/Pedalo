#include "PluginBlock.h"
#include "PluginReaper.h"

PluginBlock::PluginBlock (juce::PluginDescription d, juce::MemoryBlock s, std::unique_ptr<juce::AudioPluginInstance> p)
    : Block (BlockType::plugin), description (std::move (d)), instance (std::move (p)), state (std::move (s))
{
    if (instance != nullptr && ! state.isEmpty())
        instance->setStateInformation (state.getData(), (int) state.getSize());
    if (instance != nullptr)
        instance->addListener (this);
}

PluginBlock::~PluginBlock()
{
    if (instance != nullptr)
        instance->removeListener (this);
    PluginReaper::add (std::move (instance));
}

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
    for (auto& s : shown)
        tree.appendChild (juce::ValueTree ("SHOWN", { { "id", s.id }, { "name", s.name } }), nullptr);
}

void PluginBlock::loadExtra (const juce::ValueTree& tree)
{
    for (const auto t : tree)
        if (const auto id = t["id"].toString(); t.hasType ("SHOWN") && id.startsWith (prefix) && ! hasKnob (id) && (int) shown.size() < maxShown)
            shown.push_back ({ id, t["name"].toString() });
}

juce::String PluginBlock::idOf (const juce::AudioProcessorParameter& p)
{
    if (const auto* hosted = dynamic_cast<const juce::HostedAudioProcessorParameter*> (&p))
        return prefix + hosted->getParameterID();
    return prefix + juce::String (p.getParameterIndex());
}

juce::AudioProcessorParameter* PluginBlock::parameter (const juce::String& id) const
{
    if (instance != nullptr)
        for (auto* p : instance->getParameters())
            if (idOf (*p) == id)
                return p;
    return nullptr;
}

juce::String PluginBlock::knobName (const juce::String& id) const
{
    for (auto& s : shown)
        if (s.id == id)
            return s.name;
    return id;
}

void PluginBlock::turnKnob (const juce::String& id, float position)
{
    if (auto* p = parameter (id); p != nullptr && hasKnob (id))
        p->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, position));
}

BlockScene PluginBlock::capture() const
{
    BlockScene s { bypassed, {} };
    for (auto& k : shown)
        if (const auto* p = parameter (k.id))
            s.values[k.id] = p->getValue();
    return s;
}

void PluginBlock::recall (const BlockScene& s)
{
    bypassed = s.bypassed;
    for (auto& [id, position] : s.values)
        if (auto* p = parameter (id); p != nullptr && hasKnob (id) && std::abs (p->getValue() - position) > 1e-6f)
            turnKnob (id, position);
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
