// A small VST3 for the tests: halves the signal, reports 64 samples of latency (and really
// delays by that much), remembers its gain, and can be told to crash or hang on load.
#include <juce_audio_processors/juce_audio_processors.h>
#include "../Platform.h"

class Fixture : public juce::AudioProcessor
{
public:
    Fixture() : AudioProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo()).withOutput ("Out", juce::AudioChannelSet::stereo()))
    {
        const auto mode = juce::SystemStats::getEnvironmentVariable ("PEDALO_FIXTURE", {});
        if (mode == "crash")
            *reinterpret_cast<volatile int*> (8) = 1;
        if (mode == "crash-second") // fine to look at, deadly to load
        {
            // Counted in the environment, as statics are reset when the DLL is unloaded in between
            if (juce::SystemStats::getEnvironmentVariable ("PEDALO_FIXTURE_SEEN", {}).isNotEmpty())
                *reinterpret_cast<volatile int*> (8) = 1;
            setEnvironment ("PEDALO_FIXTURE_SEEN", "1");
        }
        if (mode == "hang")
            juce::Thread::sleep (600000);
        addParameter (gain = new juce::AudioParameterFloat ({ "gain", 1 }, "Gain", 0.0f, 1.0f, 0.5f));
        addParameter (poison = new juce::AudioParameterBool ({ "poison", 1 }, "Poison", false));
        setLatencySamples (64);
    }

    const juce::String getName() const override { return "HostFixture"; }
    void prepareToPlay (double, int) override { delay.setSize (2, 64); delay.clear(); position = 0; }
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            for (int ch = 0; ch < juce::jmin (2, b.getNumChannels()); ++ch)
            {
                const auto in = b.getSample (ch, i);
                b.setSample (ch, i, *poison ? std::numeric_limits<float>::quiet_NaN() : delay.getSample (ch, position) * *gain);
                delay.setSample (ch, position, in);
            }
            position = (position + 1) % 64;
        }
    }
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return new juce::GenericAudioProcessorEditor (*this); }
    bool hasEditor() const override { return true; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& m) override
    {
        // Like a plug-in that shows a modal dialog of its own from inside a call
        if (juce::SystemStats::getEnvironmentVariable ("PEDALO_FIXTURE", {}) == "modal")
            for (const auto end = juce::Time::getMillisecondCounter() + 1000; juce::Time::getMillisecondCounter() < end; juce::Thread::sleep (2))
                dispatchPendingMessages();
        const float g = *gain;
        m.append (&g, sizeof (g));
    }
    void setStateInformation (const void* d, int n) override { if (n == sizeof (float)) *gain = *static_cast<const float*> (d); }

private:
    juce::AudioParameterFloat* gain;
    juce::AudioParameterBool* poison;
    juce::AudioBuffer<float> delay;
    int position = 0;
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Fixture(); }
