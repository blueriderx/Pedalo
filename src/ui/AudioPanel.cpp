#include "AudioPanel.h"

using namespace style;

namespace
{
constexpr int rowHeight = 38, gap = 12, margin = 20;
const juce::String dot { juce::String (u8"  ·  ") };
}

AudioPanel::AudioPanel (juce::AudioDeviceManager& d, Session& s)
    : devices (d), session (s),
      typeCaption (Icon::audio, tr (u8"오디오 시스템", u8"Audio system")),
      inputDeviceCaption (Icon::audio, tr (u8"입력 장치", u8"Input device")),
      inputCaption (Icon::guitar, tr (u8"입력 (기타)", u8"Input (guitar)")),
      outputCaption (Icon::phones, tr (u8"출력", u8"Output")),
      rateCaption (Icon::gauge, tr (u8"주파수 / 버퍼", u8"Rate / buffer")),
      namCaption (Icon::chip, tr (u8"NAM 처리", u8"NAM processing")),
      outputCareCaption (Icon::sound, tr (u8"리미터 / 대기", u8"Limiter / standby"))
{
    if (auto* type = devices.getCurrentDeviceTypeObject())
        type->scanForDevices(); // what was plugged in since the app started

    testButton.setButtonText (tr (u8"테스트", u8"Test"));
    controlPanel.setButtonText (tr (u8"제어판", u8"Control Panel"));
    resetButton.setButtonText (tr (u8"장치 재설정", u8"Reset device"));
    doneButton.setButtonText (tr (u8"완료", u8"Done"));
    namFull.setButtonText ("NAM A2 FULL");
    namLight.setButtonText ("NAM A2 LIGHT");
    fullHint.setText (tr (u8"전체 다이내믹 · 높은 CPU", u8"Full dynamics · more CPU"), juce::dontSendNotification);
    lightHint.setText (tr (u8"경량 모델 · 낮은 CPU", u8"Smaller model · less CPU"), juce::dontSendNotification);
    const auto a2Only = tr (u8"작은 모델이 함께 든 A2 파일에만 적용됩니다. 다른 NAM 파일은 그대로입니다.", u8"Only for A2 files that contain a smaller model. Other NAM files stay as they are.");
    namFull.setTooltip (a2Only);
    namLight.setTooltip (a2Only);
    for (auto* b : { &engineButton, &namFull, &namLight, &limiter, &doneButton })
        b->setColour (juce::TextButton::buttonOnColourId, active);
    doneButton.setColour (juce::TextButton::buttonColourId, active);
    doneButton.setColour (juce::TextButton::textColourOffId, background);

    limiter.setTooltip (tr (u8"소리가 한계를 넘으려 하면 찌그러뜨리지 않고 부드럽게 줄입니다.", u8"Turns the sound down smoothly where it would otherwise clip."));
    limiter.onClick = [this] { session.engine.limiterOn = ! session.engine.limiterOn; refresh(); };
    standbyBox.setTooltip (tr (u8"그동안 연주하지 않으면 블록 처리를 쉬어 CPU를 아낍니다. 다시 치면 바로 깨어납니다.", u8"After that long without playing, the blocks rest to save CPU. They wake as soon as you play."));
    standbyBox.addItem (tr (u8"자동 대기 끔", u8"No standby"), 1);
    for (auto minutes : { 5, 10, 15, 30 })
        standbyBox.addItem (tr (u8"%1분 뒤 대기", u8"Standby after %1 min").replace ("%1", juce::String (minutes)), minutes + 1);
    standbyBox.onChange = [this] { session.engine.standbyMinutes = (float) (standbyBox.getSelectedId() - 1); };
    engineButton.onClick = [this] { switchEngine(); };
    testButton.onClick = [this] { devices.playTestSound(); };
    controlPanel.onClick = [this] { openControlPanel(); };
    resetButton.onClick = [this] { restart(); };
    doneButton.onClick = [this] { if (onDone != nullptr) onDone(); };
    namFull.onClick = [this] { session.setLightNam (false); refresh(); };
    namLight.onClick = [this] { session.setLightNam (true); refresh(); };

    typeBox.onChange = [this]
    {
        problem.clear();
        devices.setCurrentAudioDeviceType (typeBox.getText(), true);
        refresh();
    };
    deviceBox.onChange = [this]
    {
        apply ([this] (auto& setup)
        {
            setup.outputDeviceName = deviceBox.getText();
            if (auto* type = devices.getCurrentDeviceTypeObject(); type != nullptr && ! type->hasSeparateInputsAndOutputs())
            {
                setup.inputDeviceName = setup.outputDeviceName;
                setup.useDefaultInputChannels = true;
            }
            setup.useDefaultOutputChannels = true;
        });
    };
    inputDeviceBox.onChange = [this]
    {
        apply ([this] (auto& setup)
        {
            setup.inputDeviceName = inputDeviceBox.getSelectedId() == 1 ? juce::String() : inputDeviceBox.getText();
            setup.useDefaultInputChannels = true;
        });
    };
    inputBox.onChange = [this] { chooseInput (inputBox.getSelectedId() - 1); };
    outputBox.onChange = [this]
    {
        apply ([first = outputBox.getSelectedId() - 1] (auto& setup)
        {
            setup.useDefaultOutputChannels = false;
            setup.outputChannels.clear();
            setup.outputChannels.setRange (first, 2, true);
        });
    };
    rateBox.onChange = [this] { apply ([rate = rateBox.getSelectedId()] (auto& setup) { setup.sampleRate = rate; }); };
    bufferBox.onChange = [this] { apply ([size = bufferBox.getSelectedId()] (auto& setup) { setup.bufferSize = size; }); };

    for (auto [box, name] : { std::pair { &deviceBox, tr (u8"장치", u8"Device") }, { &typeBox, typeCaption.getName() }, { &inputDeviceBox, inputDeviceCaption.getName() }, { &inputBox, inputCaption.getName() },
                              { &outputBox, outputCaption.getName() }, { &rateBox, tr (u8"주파수", u8"Sample rate") }, { &bufferBox, tr (u8"버퍼", u8"Buffer") }, { &standbyBox, tr (u8"자동 대기", u8"Standby") } })
    {
        box->setTitle (name);
        box->setTextWhenNothingSelected (tr (u8"없음", u8"None"));
        box->setTextWhenNoChoicesAvailable (tr (u8"없음", u8"None"));
    }
    for (auto* l : { &signal, &fullHint, &lightHint, &hint })
    {
        l->setFont (font (l == &hint ? 14.0f : 13.0f));
        l->setColour (juce::Label::textColourId, dim);
        l->setMinimumHorizontalScale (l == &hint ? 1.0f : 0.65f);
        l->setJustificationType (l == &hint ? juce::Justification::topLeft : l == &signal ? juce::Justification::centredRight : juce::Justification::centred);
    }
    for (auto* c : std::initializer_list<juce::Component*> { &engineButton, &deviceBox, &typeCaption, &typeBox, &inputDeviceCaption, &inputDeviceBox, &inputCaption, &inputBox, &level, &signal, &outputCaption, &outputBox, &testButton,
                                                            &rateCaption, &rateBox, &bufferBox, &namCaption, &namFull, &namLight, &fullHint, &lightHint, &outputCareCaption, &limiter, &standbyBox, &controlPanel, &resetButton, &hint })
        content.addAndMakeVisible (c);
    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);
    addAndMakeVisible (doneButton);

    devices.addChangeListener (this);
    refresh();
    showInput (0);
    setSize (680, 612);
}

AudioPanel::~AudioPanel() { devices.removeChangeListener (this); }

juce::String AudioPanel::advice (const juce::String& type, int numBufferSizes, bool asioInstalled)
{
    if (type == "ASIO")
    {
        if (numBufferSizes <= 1)
            return tr (u8"이 장치의 버퍼 크기는 드라이버의 제어판에서만 바꿀 수 있습니다. 위의 ‘제어판’을 눌러 64~128로 낮추면 지연이 줄고, 소리가 끊기면 높이세요. 다른 음악 프로그램에도 같이 적용됩니다.",
                       u8"This device's buffer size can only be changed in its driver's control panel. Press ‘Control Panel’ above: 64 to 128 gives low latency, and if the sound drops out, raise it. Other music software is affected too.");
    }
    else if (asioInstalled)
        return tr (u8"연주할 때 지연이 느껴지면 ‘오디오 시스템’을 ASIO로 바꾸세요. 보통 지연이 가장 짧습니다.",
                   u8"If you notice a delay while playing, change ‘Audio system’ to ASIO. It usually has the lowest latency.");
   #if JUCE_ANDROID
    // The sizes there are multiples of the device's own burst (often 96 to 960), so there are no fixed numbers to recommend.
    return tr (u8"버퍼가 작을수록 지연이 짧습니다. 목록의 작은 값부터 써 보고, 소리가 끊기면 한 단계씩 높이세요.",
               u8"The smaller the buffer, the lower the latency. Try the small sizes in the list first; if the sound drops out, go up one step at a time.");
   #else
    return tr (u8"버퍼가 작을수록 지연이 짧습니다. 64~128을 권하며, 소리가 끊기면 높이세요.",
               u8"The smaller the buffer, the lower the latency. 64 to 128 is recommended; if the sound drops out, raise it.");
   #endif
}

void AudioPanel::apply (std::function<void (juce::AudioDeviceManager::AudioDeviceSetup&)> change)
{
    auto setup = devices.getAudioDeviceSetup();
    change (setup);
    problem = devices.setAudioDeviceSetup (setup, true);
    refresh();
}

/** The engine counts the open channels only, so this one is opened if need be, along with its neighbour. */
void AudioPanel::chooseInput (int channel)
{
    auto* device = devices.getCurrentAudioDevice();
    if (device == nullptr || channel < 0)
        return;
    const auto total = device->getInputChannelNames().size();
    auto open = device->getActiveInputChannels();
    if (! open[channel])
    {
        open.clear();
        for (int i = channel & ~1; i < juce::jmin (total, (channel & ~1) + 2); ++i)
            open.setBit (i);
    }
    int index = 0;
    for (int i = 0; i < channel; ++i)
        index += open[i] ? 1 : 0;
    session.engine.inputChannel = index;
    if (open != device->getActiveInputChannels())
        apply ([open] (auto& setup)
        {
            setup.useDefaultInputChannels = false;
            setup.inputChannels = open;
        });
    else
        devices.sendChangeMessage(); // the main window shows the input as well
    refresh();
}

void AudioPanel::switchEngine()
{
    problem.clear();
    if (devices.getCurrentAudioDevice() != nullptr)
        devices.closeAudioDevice();
    else if (const auto setup = devices.getAudioDeviceSetup(); setup.inputDeviceName.isEmpty() && setup.outputDeviceName.isEmpty())
        problem = devices.initialiseWithDefaultDevices (2, 2);
    else
        problem = devices.setAudioDeviceSetup (setup, true);
    refresh();
}

void AudioPanel::restart()
{
    devices.closeAudioDevice();
    if (auto* type = devices.getCurrentDeviceTypeObject())
        type->scanForDevices();
    switchEngine();
}

void AudioPanel::openControlPanel()
{
    auto* device = devices.getCurrentAudioDevice();
    if (device == nullptr)
        return;
    const juce::Component::SafePointer<AudioPanel> self (this);
    auto changed = false;
    {
        juce::Component blocker; // the driver's window runs a loop of its own: nothing here may be clicked meanwhile
        blocker.setOpaque (true);
        blocker.addToDesktop (0);
        blocker.enterModalState();
        changed = device->showControlPanel();
    }
    if (self != nullptr && changed)
    {
        restart();
        if (auto* top = getTopLevelComponent())
            top->toFront (true);
    }
}

void AudioPanel::refresh()
{
    auto* device = devices.getCurrentAudioDevice();
    auto* type = devices.getCurrentDeviceTypeObject();
    const auto setup = devices.getAudioDeviceSetup();
    const auto separate = type != nullptr && type->hasSeparateInputsAndOutputs();
    const auto quietly = juce::dontSendNotification;

    engineButton.setToggleState (device != nullptr, quietly);
    engineButton.setButtonText (device != nullptr ? tr (u8"오디오 엔진 ON", u8"Audio engine ON") : tr (u8"오디오 엔진 OFF", u8"Audio engine OFF"));

    typeBox.clear (quietly);
    auto asioInstalled = false;
    for (auto* t : devices.getAvailableDeviceTypes())
    {
        typeBox.addItem (t->getTypeName(), typeBox.getNumItems() + 1);
        if (t == type)
            typeBox.setSelectedId (typeBox.getNumItems(), quietly);
        asioInstalled = asioInstalled || (t->getTypeName() == "ASIO" && ! t->getDeviceNames().isEmpty());
    }

    deviceBox.clear (quietly);
    inputDeviceBox.clear (quietly);
    if (type != nullptr)
    {
        const auto outputs = type->getDeviceNames (false);
        deviceBox.addItemList (outputs, 1);
        deviceBox.setSelectedId (outputs.indexOf (setup.outputDeviceName) + 1, quietly);
        const auto inputs = type->getDeviceNames (true);
        inputDeviceBox.addItem (tr (u8"없음", u8"None"), 1);
        inputDeviceBox.addItemList (inputs, 2);
        inputDeviceBox.setSelectedId (inputs.indexOf (setup.inputDeviceName) + 2, quietly);
    }

    for (auto* box : { &inputBox, &outputBox, &rateBox, &bufferBox })
    {
        box->clear (quietly);
        box->setEnabled (device != nullptr);
    }
    shownChannel = session.engine.inputChannel;
    if (device != nullptr)
    {
        const auto inputs = device->getInputChannelNames(), outputs = device->getOutputChannelNames();
        const auto open = device->getActiveInputChannels(), playing = device->getActiveOutputChannels();
        for (int i = 0, index = 0; i < inputs.size(); ++i)
        {
            inputBox.addItem (juce::String (i + 1) + dot + inputs[i], i + 1);
            if (open[i] && index++ == shownChannel)
                inputBox.setSelectedId (i + 1, quietly);
        }
        for (int i = 0; i < outputs.size(); i += 2)
        {
            const auto stereo = i + 1 < outputs.size();
            outputBox.addItem (stereo ? juce::String (i + 1) + " + " + juce::String (i + 2) + dot + tr (u8"스테레오", u8"Stereo") + "   " + outputs[i] + " / " + outputs[i + 1]
                                      : juce::String (i + 1) + dot + tr (u8"모노", u8"Mono") + "   " + outputs[i], i + 1);
        }
        if (const auto first = playing.findNextSetBit (0); first >= 0)
            outputBox.setSelectedId ((first & ~1) + 1, quietly);
        for (auto rate : device->getAvailableSampleRates())
            rateBox.addItem (juce::String (juce::roundToInt (rate)) + " Hz", juce::roundToInt (rate));
        rateBox.setSelectedId (juce::roundToInt (device->getCurrentSampleRate()), quietly);
        const auto rate = juce::jmax (1.0, device->getCurrentSampleRate());
        for (auto size : device->getAvailableBufferSizes())
            bufferBox.addItem (juce::String (size) + " samples (" + juce::String (1000.0 * size / rate, 1) + " ms)", size);
        bufferBox.setSelectedId (device->getCurrentBufferSizeSamples(), quietly);
    }
    testButton.setEnabled (device != nullptr);

    const auto showPanel = device != nullptr && device->hasControlPanel(), showTypes = typeBox.getNumItems() > 1;
    controlPanel.setVisible (showPanel);
    typeBox.setVisible (showTypes);
    typeCaption.setVisible (showTypes);
    inputDeviceBox.setVisible (separate);
    inputDeviceCaption.setVisible (separate);

    namFull.setToggleState (! session.isNamLight(), quietly);
    namLight.setToggleState (session.isNamLight(), quietly);

    limiter.setToggleState (session.engine.limiterOn, quietly);
    limiter.setButtonText (session.engine.limiterOn ? tr (u8"출력 리미터 ON", u8"Output limiter ON") : tr (u8"출력 리미터 OFF", u8"Output limiter OFF"));
    standbyBox.setSelectedId (juce::roundToInt (session.engine.standbyMinutes.load()) + 1, quietly);

    hint.setColour (juce::Label::textColourId, problem.isNotEmpty() ? danger : dim);
    hint.setText (problem.isNotEmpty() ? problem
                  : device == nullptr  ? tr (u8"오디오 엔진이 꺼져 있습니다. 장치를 고르거나 ‘오디오 엔진’을 눌러 켜세요.", u8"The audio engine is off. Choose a device, or press ‘Audio engine’ to turn it on.")
                                       : tr (u8"오디오가 준비되었습니다. 기타를 연결한 입력과 스피커나 헤드폰을 연결한 출력을 고르세요.", u8"Audio is ready. Choose the input with your guitar, and the output with your speakers or headphones.")
                                             + "\n" + advice (devices.getCurrentAudioDeviceType(), device->getAvailableBufferSizes().size(), asioInstalled), quietly);
    resized();
}

void AudioPanel::showInput (float peak)
{
    if (session.engine.inputChannel != shownChannel) // changed in the main window
        refresh();
    shownPeak = juce::jmax (peak, shownPeak * 0.8f);
    const auto lit = juce::jlimit (0, LevelBar::count, juce::roundToInt ((juce::Decibels::gainToDecibels (shownPeak, -60.0f) + 60.0f) / 60.0f * LevelBar::count));
    if (std::exchange (level.lit, lit) != lit)
        level.repaint();
    quiet = peak > 0.003f ? 0 : juce::jmin (1000, quiet + 1); // -50 dB: above the hiss of an open input
    const auto heard = quiet < 20;
    signal.setColour (juce::Label::textColourId, heard ? good : dim);
    signal.setText (heard ? tr (u8"신호 감지됨", u8"Signal detected") : tr (u8"신호 없음", u8"No signal"), juce::dontSendNotification);
}

void AudioPanel::paint (juce::Graphics& g) { g.fillAll (panel); }

void AudioPanel::Caption::paint (juce::Graphics& g)
{
    auto r = getLocalBounds();
    paintIcon (g, icon, r.removeFromLeft (22).toFloat().withSizeKeepingCentre (20, 20), text);
    r.removeFromLeft (10);
    g.setColour (text);
    g.setFont (font (14.5f));
    g.drawFittedText (getName(), r, juce::Justification::centredLeft, 1, 0.75f);
}

void AudioPanel::LevelBar::paint (juce::Graphics& g)
{
    const auto step = (float) getWidth() / count;
    for (int i = 0; i < count; ++i)
    {
        g.setColour (i >= lit ? outline : i >= count - 1 ? danger : i >= count - 3 ? accent : good);
        g.fillRoundedRectangle ((float) i * step, 0, step - 4, (float) getHeight(), 3);
    }
}

void AudioPanel::resized()
{
    auto r = getLocalBounds();
    auto foot = r.removeFromBottom (36 + 2 * 14).reduced (margin, 14);
    doneButton.setBounds (foot.removeFromRight (juce::jmin (160, foot.getWidth())));
    viewport.setBounds (r);
    layout ({ 0, 0, juce::jmax (1, r.getWidth() - viewport.getScrollBarThickness()), r.getHeight() });
}

void AudioPanel::layout (juce::Rectangle<int> area)
{
    const auto narrow = area.getWidth() < 480; // phones
    auto r = area.withHeight (10000).reduced (narrow ? 12 : margin, 14);
    const auto side = narrow ? 118 : 180;
    const auto row = [&] (juce::Component* caption)
    {
        auto line = r.removeFromTop (rowHeight);
        r.removeFromTop (gap);
        const auto left = line.removeFromLeft (side);
        if (caption != nullptr)
            caption->setBounds (left.withTrimmedRight (10));
        return line;
    };
    const auto halves = [] (juce::Rectangle<int> line, juce::Component& a, juce::Component& b)
    {
        a.setBounds (line.removeFromLeft ((line.getWidth() - 10) / 2));
        b.setBounds (line.withTrimmedLeft (10));
    };
    deviceBox.setBounds (row (&engineButton));
    if (typeBox.isVisible())
        typeBox.setBounds (row (&typeCaption));
    if (inputDeviceBox.isVisible())
        inputDeviceBox.setBounds (row (&inputDeviceCaption));
    inputBox.setBounds (row (&inputCaption));
    auto meter = r.removeFromTop (16).withTrimmedLeft (side);
    signal.setBounds (meter.removeFromRight (narrow ? 84 : 110).expanded (0, 3));
    level.setBounds (meter.withTrimmedRight (6));
    r.removeFromTop (gap);
    auto output = row (&outputCaption);
    testButton.setBounds (output.removeFromRight (narrow ? 64 : 90));
    outputBox.setBounds (output.withTrimmedRight (10));
    halves (row (&rateCaption), rateBox, bufferBox);
    halves (row (&namCaption), namFull, namLight);
    r.translate (0, -gap + 2);
    halves (r.removeFromTop (20).withTrimmedLeft (side), fullHint, lightHint);
    r.removeFromTop (gap);
    halves (row (&outputCareCaption), limiter, standbyBox);
    auto buttons = r.removeFromTop (rowHeight);
    if (controlPanel.isVisible())
        halves (buttons, controlPanel, resetButton);
    else
        resetButton.setBounds (buttons);
    r.removeFromTop (gap);
    hint.setBounds (r.removeFromTop (narrow ? 150 : 96));
    content.setSize (area.getWidth(), hint.getBottom() + 4);
}
