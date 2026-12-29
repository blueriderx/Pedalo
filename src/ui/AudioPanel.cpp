#include "AudioPanel.h"

using namespace style;

AudioPanel::AudioPanel (juce::AudioDeviceManager& d) : devices (d)
{
    viewport.setViewedComponent (new juce::AudioDeviceSelectorComponent (d, 1, 16, 1, 2, false, false, false, false));
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);
    hint.setFont (font (14));
    hint.setJustificationType (juce::Justification::centredLeft);
    hint.setMinimumHorizontalScale (1.0f);
    addAndMakeVisible (hint);
    devices.addChangeListener (this);
    setSize (580, 560);
    changeListenerCallback (nullptr);
}

AudioPanel::~AudioPanel() { devices.removeChangeListener (this); }

juce::String AudioPanel::advice (const juce::String& type, int numBufferSizes, bool asioInstalled)
{
    if (type == "ASIO")
    {
        if (numBufferSizes <= 1)
            return tr (u8"이 장치의 버퍼 크기는 드라이버의 제어판에서만 바꿀 수 있습니다. 위의 ‘Control Panel’을 눌러 64~128로 낮추면 지연이 줄고, 소리가 끊기면 높이세요. 다른 음악 프로그램에도 같이 적용됩니다.",
                       u8"This device's buffer size can only be changed in its driver's control panel. Press ‘Control Panel’ above: 64 to 128 gives low latency, and if the sound drops out, raise it. Other music software is affected too.");
    }
    else if (asioInstalled)
        return tr (u8"연주할 때 지연이 느껴지면 맨 위의 ‘Audio device type’을 ASIO로 바꾸세요. 보통 지연이 가장 짧습니다.",
                   u8"If you notice a delay while playing, change ‘Audio device type’ at the top to ASIO. It usually has the lowest latency.");
   #if JUCE_ANDROID
    // The sizes there are multiples of the device's own burst (often 96 to 960), so there are no fixed numbers to recommend.
    return tr (u8"‘Audio buffer size’가 작을수록 지연이 짧습니다. 목록의 작은 값부터 써 보고, 소리가 끊기면 한 단계씩 높이세요.",
               u8"The smaller the ‘Audio buffer size’, the lower the latency. Try the small sizes in the list first; if the sound drops out, go up one step at a time.");
   #else
    return tr (u8"‘Audio buffer size’가 작을수록 지연이 짧습니다. 64~128을 권하며, 소리가 끊기면 높이세요.",
               u8"The smaller the ‘Audio buffer size’, the lower the latency. 64 to 128 is recommended; if the sound drops out, raise it.");
   #endif
}

void AudioPanel::changeListenerCallback (juce::ChangeBroadcaster*)
{
    auto asioInstalled = false;
    for (auto* t : devices.getAvailableDeviceTypes())
        asioInstalled = asioInstalled || (t->getTypeName() == "ASIO" && ! t->getDeviceNames().isEmpty());
    auto* device = devices.getCurrentAudioDevice();
    // Without an open device there is nothing to say about its buffer sizes.
    hint.setText (advice (devices.getCurrentAudioDeviceType(), device != nullptr ? device->getAvailableBufferSizes().size() : 2, asioInstalled), juce::dontSendNotification);
}

void AudioPanel::paint (juce::Graphics& g)
{
    g.fillAll (panel);
    g.setColour (background);
    g.fillRect (hint.getBounds().expanded (16, 8));
}

void AudioPanel::resized()
{
    auto r = getLocalBounds();
    hint.setBounds (r.removeFromBottom (96).reduced (16, 8));
    viewport.setBounds (r);
    if (auto* selector = viewport.getViewedComponent())
        selector->setSize (r.getWidth() - viewport.getScrollBarThickness(), juce::jmax (1, selector->getHeight()));
}
