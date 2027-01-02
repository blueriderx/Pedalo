#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "session/Session.h"
#include "Style.h"

/** The sound device, which of its channels are used, and how much work NAM models may be. */
class AudioPanel : public juce::Component,
                   private juce::ChangeListener
{
public:
    AudioPanel (juce::AudioDeviceManager&, Session&);
    ~AudioPanel() override;
    void paint (juce::Graphics&) override;
    void resized() override;

    void showInput (float peak); // the loudest since the last call; called a few times a second
    std::function<void()> onDone;

    /** What to do about latency with this type of device, which offers this many buffer sizes. */
    static juce::String advice (const juce::String& deviceType, int numBufferSizes, bool asioInstalled);

private:
    struct Caption : juce::Component
    {
        Caption (style::Icon i, const juce::String& words) : icon (i) { setName (words); }
        void paint (juce::Graphics&) override;
        const style::Icon icon;
    };
    struct LevelBar : juce::Component
    {
        void paint (juce::Graphics&) override;
        int lit = 0;
        static constexpr int count = 16;
    };

    void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }
    void refresh();
    void apply (std::function<void (juce::AudioDeviceManager::AudioDeviceSetup&)>);
    void switchEngine();
    void restart();
    void openControlPanel();
    void chooseInput (int channel);
    void layout (juce::Rectangle<int>);

    juce::AudioDeviceManager& devices;
    Session& session;

    juce::Viewport viewport;
    juce::Component content;
    Caption typeCaption, inputDeviceCaption, inputCaption, outputCaption, rateCaption, namCaption, outputCareCaption;
    juce::TextButton engineButton, testButton, controlPanel, resetButton, doneButton, namFull, namLight, limiter;
    juce::ComboBox deviceBox, typeBox, inputDeviceBox, inputBox, outputBox, rateBox, bufferBox, standbyBox;
    LevelBar level;
    juce::Label signal, fullHint, lightHint, hint;
    juce::String problem; // from the last attempt to open a device
    float shownPeak = 0;
    int shownChannel = -1, quiet = 1000; // quiet: calls since there was a signal
};
