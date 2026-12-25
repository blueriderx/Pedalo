#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "Style.h"

/** JUCE's device settings, with advice on the buffer size below them. */
class AudioPanel : public juce::Component,
                   private juce::ChangeListener
{
public:
    explicit AudioPanel (juce::AudioDeviceManager&);
    ~AudioPanel() override;
    void paint (juce::Graphics&) override;
    void resized() override;

    /** What to do about latency with this type of device, which offers this many buffer sizes. */
    static juce::String advice (const juce::String& deviceType, int numBufferSizes, bool asioInstalled);

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    juce::AudioDeviceManager& devices;
    juce::Viewport viewport;
    juce::Label hint;
};
