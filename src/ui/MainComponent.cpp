#include "MainComponent.h"
#include "engine/PluginReaper.h"
#include "session/FactoryPresets.h"

using namespace style;

//==============================================================================
void LevelMeter::update (float peak)
{
    const auto dB = juce::Decibels::gainToDecibels (peak, -100.0f);
    const auto next = juce::jmax (dB, level - 1.6f);
    const auto clip = clipped || peak >= 1.0f;
    if (std::abs (next - level) > 0.05f || clip != clipped)
    {
        level = next;
        clipped = clip;
        repaint();
    }
}

void LevelMeter::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    if (r.getWidth() > r.getHeight()) // lying: the same, turned to the right
    {
        g.addTransform (juce::AffineTransform::rotation (juce::MathConstants<float>::halfPi).translated (r.getWidth(), 0));
        r = { r.getHeight(), r.getWidth() };
    }
    const auto lamp = r.removeFromTop (8).reduced (0, 1);
    g.setColour (clipped ? danger : raised);
    g.fillRoundedRectangle (lamp, 2);
    r.removeFromTop (2);
    g.setColour (raised);
    g.fillRoundedRectangle (r, 3);

    const auto y = [&r] (float dB) { return juce::jmap (juce::jlimit (-60.0f, 0.0f, dB), -60.0f, 0.0f, r.getBottom(), r.getY()); };
    const auto band = [&] (float from, float to, juce::Colour c)
    {
        if (level > from)
        {
            g.setColour (c);
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (r.getX() + 2, y (juce::jmin (level, to)), r.getRight() - 2, y (from)));
        }
    };
    band (-60, -12, good);
    band (-12, -3, accent);
    band (-3, 0, danger);
}

//==============================================================================
struct MainComponent::EditorWindow : juce::DocumentWindow
{
    EditorWindow (MainComponent& m, std::shared_ptr<PluginBlock> b)
        : DocumentWindow (b->displayName(), background, closeButton | minimiseButton), owner (m), block (std::move (b))
    {
        auto* instance = block->getInstance();
        auto* editor = instance->hasEditor() ? instance->createEditorIfNeeded() : nullptr;
        if (editor == nullptr)
            editor = new juce::GenericAudioProcessorEditor (*instance);
        setUsingNativeTitleBar (true);
        setContentOwned (editor, true);
        setResizable (editor->isResizable(), false);
        centreAroundComponent (&owner, getWidth(), getHeight());
        // Keep the title bar reachable, even for editors larger than the screen.
        setTopLeftPosition (juce::jmax (0, getX()), juce::jmax (30, getY()));
        setVisible (true);
    }
    ~EditorWindow() override { clearContentComponent(); }

    void closeButtonPressed() override
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (&owner), uid = block->uid]
                                         { if (safe != nullptr) safe->closeEditor (uid); });
    }

    MainComponent& owner;
    const std::shared_ptr<PluginBlock> block; // the editor must not outlive its plug-in
};

#if ! (JUCE_IOS || JUCE_ANDROID)
/** Metronome and drums, to keep open beside the main window: unlike the settings it isn't modal, and it can be minimised. */
struct MainComponent::RhythmWindow : juce::DocumentWindow
{
    explicit RhythmWindow (MainComponent& m)
        : DocumentWindow (tr (u8"리듬", u8"Rhythm"), panel, closeButton | minimiseButton), owner (m)
    {
        setUsingNativeTitleBar (true);
        auto* content = new PracticePanel (owner.practiceHost, PracticePanel::rhythm);
        setContentOwned (content, true);
        tips = std::make_unique<juce::TooltipWindow> (content); // the main window's only covers that window
        setResizable (true, false);
        setResizeLimits (420, 360, 1400, 1400);
        if (! owner.rhythmBounds.isEmpty())
            setBounds (owner.rhythmBounds);
        else if (const auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (owner.getScreenBounds()))
        {
            // To the right of the main window, or as far that way as the screen goes
            const auto area = d->userArea.reduced (8).withTrimmedTop (30);
            const auto height = juce::jmin (getHeight(), area.getHeight());
            setBounds (juce::jlimit (area.getX(), juce::jmax (area.getX(), area.getRight() - getWidth()), owner.getScreenBounds().getRight() + 12),
                       juce::jlimit (area.getY(), area.getBottom() - height, owner.getScreenY()), getWidth(), height);
        }
        setVisible (true);
    }
    ~RhythmWindow() override
    {
        if (! isMinimised())
            owner.rhythmBounds = getBounds();
        tips.reset();
    }
    void closeButtonPressed() override { juce::MessageManager::callAsync ([w = SafePointer<RhythmWindow> (this)] { delete w.getComponent(); }); }

    MainComponent& owner;
    std::unique_ptr<juce::TooltipWindow> tips;
};
#endif

#if JUCE_IOS || JUCE_ANDROID
/** A settings panel over the main screen: phone windows have no title bar to close them with. */
struct MainComponent::Sheet : juce::Component
{
    Sheet (juce::Component* c, const juce::String& title) : content (c)
    {
        setName (title);
        close.onClick = [this] { juce::MessageManager::callAsync ([s = SafePointer<Sheet> (this)] { delete s.getComponent(); }); };
        addAndMakeVisible (close);
        addAndMakeVisible (*content);
    }
    void setName (const juce::String& n) override // retranslate() renames the sheet when the language changes
    {
        Component::setName (n);
        close.setButtonText (tr (u8"닫기", u8"Close"));
        repaint();
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (panel);
        g.setColour (text);
        g.setFont (font (17, true));
        g.drawText (getName(), getLocalBounds().removeFromTop (52).reduced (16, 0), juce::Justification::centredLeft);
    }
    void resized() override
    {
        auto r = getLocalBounds();
        close.setBounds (r.removeFromTop (52).removeFromRight (96).reduced (8, 4));
        content->setBounds (r);
    }

    std::unique_ptr<juce::Component> content;
    juce::TextButton close;
};
#endif

//==============================================================================
static juce::String audioTitle() { return tr (u8"오디오 설정", u8"Audio settings"); }
static juce::String aboutTitle() { return tr (u8"Pedalo 정보", u8"About Pedalo"); }
static juce::String pluginKind()
{
   #if JUCE_MAC
    return tr (u8"플러그인", u8"plug-ins"); // VST3 and Audio Units
   #else
    return "VST3";
   #endif
}

static constexpr int gap = 12, gutter = 40, cableY = 24, emptyRow = 170;

void MainComponent::ChainStrip::paint (juce::Graphics& g)
{
    // The cable between the pedals: a black one, with a little light on it
    const auto cable = [&g] (const juce::Path& p)
    {
        for (auto [colour, width, up] : { std::tuple { juce::Colour (0xff04080a), 6.0f, 0.0f }, { juce::Colour (0xff33424b), 3.6f, -0.4f }, { juce::Colour (0xff5d6f79), 1.0f, -1.2f } })
        {
            g.setColour (colour);
            g.strokePath (p, juce::PathStrokeType (width), juce::AffineTransform::translation (0, up));
        }
    };
    juce::Path straight;
    straight.startNewSubPath (0, (float) cableY + 1.5f);
    straight.lineTo ((float) getWidth(), (float) cableY + 1.5f);
    if (laneLeft == 0)
        cable (straight);
    else
    {
        const auto end = laneRight + gutter;
        cable (straight);
        const auto top = (float) cableY + 1.5f, bottom = (float) (laneTop (Lane::b) + cableY) + 1.5f;
        const auto from = (float) splitX, to = (float) laneLeft, back = (float) laneRight, joined = (float) end;
        juce::Path p;
        p.startNewSubPath (from, top);
        p.cubicTo (from + 24, top, to - 30, bottom, to, bottom);
        p.lineTo (back, bottom);
        p.lineTo (joined, bottom); // into the side of the mixer, which is as high as both rows
        cable (p);

        for (auto lane : { Lane::a, Lane::b })
        {
            const auto y = laneTop (lane);
            const auto badge = juce::Rectangle<int> (laneLeft - 26, y + cableY - 9, 20, 20).toFloat();
            g.setColour (colourFor (BlockType::mix));
            g.fillEllipse (badge);
            g.setColour (background);
            g.setFont (font (14, true));
            g.drawText (lane == Lane::a ? "A" : "B", badge, juce::Justification::centred);

            if (laneEmpty[lane == Lane::a ? 0 : 1])
            {
                const auto r = juce::Rectangle<int> (laneLeft, y, laneRight - laneLeft, laneHeight (lane)).toFloat().reduced (1);
                g.setColour (background);
                g.fillRoundedRectangle (r, 9);
                juce::Path outlinePath, dashed;
                outlinePath.addRoundedRectangle (r, 9);
                const float dashes[] { 6, 5 };
                juce::PathStrokeType (1.5f).createDashedStroke (dashed, outlinePath, dashes, 2);
                g.setColour (outline);
                g.fillPath (dashed);
                g.setColour (dim);
                g.setFont (font (13.5f));
                g.drawFittedText (tr (u8"블록이나 파일을 여기로 끌어오세요.\n비워 두면 나누기 전 소리가 그대로 섞입니다.", u8"Drag a block or a file here.\nLeft empty, it mixes in the sound from before the split."),
                                  r.reduced (14, 0).toNearestInt(), juce::Justification::centred, 5);
            }
        }
    }
    if (! dropMark.isEmpty())
    {
        g.setColour (accent);
        g.fillRoundedRectangle (dropMark.toFloat(), 2);
    }
}

MainComponent::MainComponent (Session& s, juce::AudioDeviceManager& d, juce::KnownPluginList& l, PluginScanner& sc, MidiController& mc, AppFolders f)
    : session (s), devices (d), plugins (l), scanner (sc), midi (mc), folders (std::move (f)), practiceHost (s, folders.root),
      inputKnob ("Input", -24, 24, 0, s.engine.inputGainDb, "dB", accent),
      outputKnob ("Output", -60, 12, 0, s.engine.outputGainDb, "dB", accent, -12),
      bpmKnob ("Tempo", 30, 300, 120, s.engine.bpm, "BPM", dim)
{
    auto& e = session.engine;
    inputKnob.onChange = [&e] (float v) { e.inputGainDb = v; };
    outputKnob.onChange = [&e] (float v) { e.outputGainDb = v; };
    bpmKnob.onChange = [&e] (float v) { e.bpm = v; };

    muteButton.setColour (juce::TextButton::buttonOnColourId, danger);
    for (auto* b : { &tunerButton, &midiButton, &audioButton, &saveButton, &previousPreset, &nextPreset, &addButton, &muteButton, &rhythmButton, &backingButton, &looperButton, &recordingButton, &toolsButton })
        b->getProperties().set ("bar", true);
    previousPreset.onClick = [this] { stepPreset (-1); };
    nextPreset.onClick = [this] { stepPreset (1); };
    addButton.onClick = [this] { showAddMenu(); };
    tunerButton.onClick = [this] { setTunerVisible (! tuner.isVisible()); };
    audioButton.onClick = [this] { showAudioSettings(); };
    midiButton.onClick = [this] { showMidiSettings(); };
    rhythmButton.onClick = [this] { showRhythm(); };
    for (auto [b, kind] : practiceButtons())
        b->onClick = [this, kind = kind]
        {
            if (isShowing (kind))
                showPractice ({});
            else
                showPractice (kind);
        };
    toolsButton.onClick = [this] { setToolsVisible (! toolsWanted); };
    practiceHost.notify = [this] (const juce::String& m) { notify (m); };
    aboutButton.onClick = [this] { showAbout(); };
    saveButton.onClick = [this] { savePresetAs(); };
    muteButton.onClick = [this] { setMuted (! session.engine.muted); };
    presetBox.onChange = [this] { if (const auto i = presetBox.getSelectedId() - 1; juce::isPositiveAndBelow (i, presetFiles.size())) selectPreset (presetFiles[i]); };
    inputBox.onChange = [this] { session.engine.inputChannel = juce::jmax (0, inputBox.getSelectedId() - 1); };

    for (auto* c : std::initializer_list<juce::Component*> { &addButton, &tunerButton, &audioButton, &midiButton, &aboutButton, &saveButton, &previousPreset, &nextPreset, &muteButton, &rhythmButton, &backingButton, &looperButton, &recordingButton, &toolsButton, &presetBox, &inputBox,
                                                            &inputKnob, &outputKnob, &bpmKnob, &inputMeter, &outputMeter, &viewport })
        addAndMakeVisible (c);
    addChildComponent (tuner);
    for (auto* b : { &addToA, &addToB })
    {
        b->onClick = [this, b] { showAddMenu (b == &addToA ? Lane::a : Lane::b); };
        strip.addChildComponent (b);
    }
    canvas.addAndMakeVisible (strip);
    canvas.setInterceptsMouseClicks (false, true);
    viewport.setViewedComponent (&canvas, false);
    viewport.setScrollBarsShown (false, true);
    updateButton.onClick = [this] { askToUpdate(); };
    updateButton.setColour (juce::TextButton::textColourOffId, accent);
    addChildComponent (updateButton);
    zoomOut.onClick = [this] { stepZoom (-1); };
    zoomIn.onClick = [this] { stepZoom (1); };
    zoomButton.onClick = [this] { showZoomMenu(); };
    zoomButton.setButtonText ("100%");
    for (auto* b : { &zoomOut, &zoomIn, &zoomButton })
        addAndMakeVisible (b);
    setWantsKeyboardFocus (true);

    session.addChangeListener (this);
    devices.addChangeListener (this);
    midi.addChangeListener (this);
    midi.onProgram = [this] (int program) { selectPresetNumber (program); };
    midi.onAction = [this] (MidiController::Action a, std::optional<bool> state)
    {
        switch (a)
        {
            case MidiController::nextPreset:     stepPreset (1); break;
            case MidiController::previousPreset: stepPreset (-1); break;
            case MidiController::tuner:          setTunerVisible (state.value_or (! tuner.isVisible())); break;
            case MidiController::mute:           setMuted (state.value_or (! session.engine.muted)); break;
            case MidiController::looperPress:    practiceHost.practice.looper.press(); break;
            case MidiController::looperStop:     practiceHost.practice.looper.stop(); break;
            case MidiController::backingPlay:
            {
                if (const auto playing = practiceHost.practice.player.isPlaying(); state.value_or (! playing) != playing)
                    practiceHost.togglePlay();
                break;
            }
            case MidiController::rhythmPlay:
                if (state.value_or (! practiceHost.practice.rhythm.isRunning()))
                    practiceHost.startRhythm();
                else
                    practiceHost.practice.rhythm.stop();
                break;
            case MidiController::record:
                if (state.value_or (! practiceHost.practice.recorder.isRecording()))
                {
                    if (! practiceHost.practice.recorder.isRecording())
                        practiceHost.startRecording();
                }
                else
                    practiceHost.stopRecording();
                break;
            case MidiController::numActions:     break;
        }
    };
    scanner.onProgress = [this] { updateStatus(); };
    scanner.onFinished = [this] (juce::Array<PluginScanner::Failure> failures)
    {
        if (const auto xml = plugins.createXml())
            xml->writeTo (folders.plugins());
        auto text = tr (u8"스캔 완료: 플러그인 %1개", u8"Scan finished: %1 plug-ins").replace ("%1", juce::String (plugins.getNumTypes()));
        if (! failures.isEmpty())
        {
            juce::StringArray names;
            for (auto& x : failures)
                names.add ((juce::File::isAbsolutePath (x.path) ? juce::File (x.path).getFileNameWithoutExtension() : x.path) + " (" + x.reason + ")");
            text << tr (u8" · 제외됨: ", u8" · left out: ") << names.joinIntoString (", ");
        }
        notify (text);
    };

    refreshPresets();
    retranslate();
    setSize (1240, 640);
    startTimerHz (30);
}

MainComponent::~MainComponent()
{
    scanner.onProgress = nullptr;
    scanner.onFinished = nullptr;
    session.removeChangeListener (this);
    devices.removeChangeListener (this);
    midi.removeChangeListener (this);
    midi.onAction = nullptr;
    midi.onProgram = nullptr;
    audioWindow.deleteAndZero();
    midiWindow.deleteAndZero();
    aboutWindow.deleteAndZero();
    rhythmWindow.deleteAndZero();
    practiceView.reset();
    sideTools.reset();
    songStrip.reset();
    practiceHost.notify = nullptr;
}

void MainComponent::closeEditor (int uid)
{
    if (auto it = editors.find (uid); it != editors.end())
    {
        it->second->setVisible (false);
        closingEditors.push_back (std::move (it->second));
        editors.erase (it);
    }
}

void MainComponent::closeEditors()
{
    while (! editors.empty())
        closeEditor (editors.begin()->first);
    for (auto& e : std::exchange (closingEditors, {}))
        if (PluginReaper::isPluginOnStack())
            e.release(); // the process is about to end anyway
}

juce::BorderSize<int> MainComponent::safeInsets()
{
   #if JUCE_IOS || JUCE_ANDROID
    if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        return d->safeAreaInsets;
   #endif
    return {};
}

// On a phone held upright the bars get taller, so that everything fits and fingers can hit it.
static int topHeight (bool narrow) { return narrow ? 196 : 50; }
static int bottomHeight (bool narrow) { return narrow ? 44 : 28; }

void MainComponent::paint (juce::Graphics& g)
{
    const auto narrow = isNarrow();
    auto r = insets.subtractedFrom (getLocalBounds());
    g.drawImage (stage, getLocalBounds().toFloat());
    const auto topBar = getLocalBounds().withBottom (r.getY() + topHeight (narrow)), bottomBar = getLocalBounds().withTop (r.getBottom() - bottomHeight (narrow));
    g.setColour (panel);
    g.fillRect (topBar);
    g.fillRect (bottomBar);
    g.setColour (outline.withAlpha (0.7f));
    g.fillRect (topBar.withTop (topBar.getBottom() - 1));
    g.fillRect (bottomBar.withHeight (1));
    if (! dock.isEmpty()) // what belongs to the whole rig, on a plate of its own
    {
        g.setColour (panel.withAlpha (0.88f));
        g.fillRoundedRectangle (dock.toFloat(), 8);
        g.setColour (outline.withAlpha (0.7f));
        g.drawRoundedRectangle (dock.toFloat().reduced (0.5f), 8, 1);
    }

    // The mark, a knob, and the name
    const auto mark = juce::Rectangle<float> (20, 20).withCentre ({ (float) r.getX() + 24, (float) r.getY() + (narrow ? 24.0f : 25.0f) });
    g.setColour (accent);
    g.drawEllipse (mark.reduced (1), 2);
    g.drawLine ({ mark.getCentre().getPointOnCircumference (2, 0.7f), mark.getCentre().getPointOnCircumference (8, 0.7f) }, 2.4f);
    g.setColour (text);
    g.setFont (font (narrow ? 14.0f : 17.0f, true).withExtraKerningFactor (narrow ? 0.08f : 0.16f));
    g.drawText ("PEDALO", r.getX() + 41, r.getY(), 96, narrow ? 48 : 50, juce::Justification::centredLeft);

    const auto playing = devices.getCurrentAudioDevice() != nullptr && devices.getCurrentAudioDevice()->isPlaying();
    g.setColour (playing ? good : danger);
    g.fillEllipse (juce::Rectangle<float> (7, 7).withCentre ({ (float) r.getX() + 16, (float) r.getBottom() - (float) bottomHeight (narrow) / 2 }));
    g.setFont (font (13));
    const auto showingMessage = juce::Time::getMillisecondCounter() < messageUntil;
    g.setColour (showingMessage ? accent : dim);
    g.drawFittedText (showingMessage ? message : status, r.removeFromBottom (bottomHeight (narrow)).reduced (16, 0).withTrimmedLeft (11).withTrimmedRight ((narrow ? 148 : 190) + (updateButton.isVisible() && ! narrow ? updateButton.getWidth() + 8 : 0)), juce::Justification::centredLeft, 1, 0.75f);
}

/** The dark room behind the gear: cold light from above, a warm lamp to either side, and the floor. */
static juce::Image paintStage (int width, int height)
{
    // Small and stretched: there is nothing sharp in it. The noise keeps the slow gradients from showing steps.
    const auto w = juce::jmax (1, width / 2), h = juce::jmax (1, height / 2);
    juce::Image image (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
    juce::Image::BitmapData data (image, juce::Image::BitmapData::writeOnly);
    juce::Random random (1);
    const auto lamp = [] (float x, float y, float cx, float cy, float rx, float ry) { const auto d = (x - cx) * (x - cx) / (rx * rx) + (y - cy) * (y - cy) / (ry * ry); return std::exp (-2 * d); };
    for (int py = 0; py < h; ++py)
        for (int px = 0; px < w; ++px)
        {
            const auto x = (float) px / (float) w, y = (float) py / (float) h;
            const auto cold = 0.9f * lamp (x, y, 0.5f, -0.05f, 0.42f, 0.95f) + 0.5f * (lamp (x, y, 0.22f, 0.0f, 0.10f, 0.8f) + lamp (x, y, 0.78f, 0.0f, 0.10f, 0.8f));
            const auto warm = 0.55f * (lamp (x, y, 0.0f, 0.92f, 0.34f, 0.30f) + lamp (x, y, 1.0f, 0.92f, 0.34f, 0.30f));
            const auto floor = y > 0.84f ? 0.35f * (y - 0.84f) / 0.16f : 0.0f;
            const auto grain = random.nextFloat() - 0.5f;
            const auto channel = [grain] (float v) { return (juce::uint8) juce::jlimit (0, 255, juce::roundToInt (v + grain)); };
            data.setPixelColour (px, py, juce::Colour (channel (9 + 14 * cold + 38 * warm + 6 * floor), channel (14 + 34 * cold + 19 * warm + 9 * floor), channel (17 + 44 * cold + 9 * warm + 11 * floor)));
        }
    return image;
}

void MainComponent::resized()
{
    if (stage.getWidth() != juce::jmax (1, getWidth() / 2) || stage.getHeight() != juce::jmax (1, getHeight() / 2))
        stage = paintStage (getWidth(), getHeight());
    dock = {};
    const auto narrow = isNarrow();
    for (auto* k : { &inputKnob, &bpmKnob, &outputKnob })
        k->setBeside (! narrow);
    for (auto [b, icon] : { std::pair { &audioButton, Icon::audio }, { &midiButton, Icon::midi }, { &tunerButton, Icon::tuner }, { &saveButton, Icon::save }, { &addButton, Icon::add }, { &muteButton, Icon::mute }, { &rhythmButton, Icon::rhythm }, { &backingButton, Icon::backing }, { &looperButton, Icon::looper }, { &recordingButton, Icon::recording }, { &toolsButton, Icon::tools } })
        b->getProperties().set ("icon", (int) (narrow && b == &saveButton ? Icon::none : icon));
    toolsButton.setVisible (! narrow);
    for (auto* b : { &tunerButton, &rhythmButton, &backingButton, &looperButton, &recordingButton })
        if (narrow)
            b->getProperties().set ("stacked", true);
        else
            b->getProperties().remove ("stacked");
    insets = safeInsets();
    auto r = insets.subtractedFrom (getLocalBounds());
    for (auto* w : { audioWindow.getComponent(), midiWindow.getComponent(), aboutWindow.getComponent(), rhythmWindow.getComponent() })
        if (w != nullptr && w->getParentComponent() == this)
            w->setBounds (r);

    if (isNarrow())
    {
        auto top = r.removeFromTop (topHeight (true)).reduced (12, 0);
        auto row = top.removeFromTop (48).reduced (0, 4);
        row.removeFromLeft (112); // the title
        muteButton.setBounds (row.removeFromRight (40));
        row.removeFromRight (8);
        inputBox.setBounds (row);
        row = top.removeFromTop (48).reduced (0, 4);
        saveButton.setBounds (row.removeFromRight (72));
        row.removeFromRight (6);
        previousPreset.setBounds (row.removeFromLeft (36));
        row.removeFromLeft (4);
        nextPreset.setBounds (row.removeFromRight (36));
        row.removeFromRight (4);
        presetBox.setBounds (row);
        row = top.removeFromTop (48).reduced (0, 4);
        audioButton.setBounds (row.removeFromRight (112));
        row.removeFromRight (6);
        midiButton.setBounds (row.removeFromRight (60));
        row.removeFromRight (6);
        addButton.setBounds (row);
        row = top.removeFromTop (48).reduced (0, 4);
        const auto fifth = (row.getWidth() - 4 * 6) / 5;
        for (auto* b : { &tunerButton, &rhythmButton, &backingButton, &looperButton, &recordingButton })
        {
            b->setBounds (row.removeFromLeft (fifth));
            row.removeFromLeft (6);
        }

        auto bottom = r.removeFromBottom (bottomHeight (true));
        aboutButton.setBounds (bottom.removeFromRight (88).reduced (8, 4));
        zoomButton.setBounds (bottom.removeFromRight (64).reduced (0, 4)); // its menu has everything
        zoomOut.setVisible (false);
        zoomIn.setVisible (false);
        if (practiceView != nullptr)
            practiceView->setBounds (r); // over the knobs too: it needs the height
        auto controls = r.removeFromBottom (124).reduced (12, 8);
        inputMeter.setBounds (controls.removeFromLeft (16));
        controls.removeFromLeft (8);
        inputKnob.setBounds (controls.removeFromLeft (92));
        bpmKnob.setBounds (controls.removeFromLeft (92));
        outputMeter.setBounds (controls.removeFromRight (16));
        controls.removeFromRight (8);
        outputKnob.setBounds (controls.removeFromRight (92));

        r.reduce (12, 10);
        viewport.setBounds (r);
        tuner.setBounds (r);
        showWhatFits();
        layoutCards();
        return;
    }

    auto top = r.removeFromTop (topHeight (false)).reduced (14, 8);
    auto bottom = r.removeFromBottom (28);
    aboutButton.setBounds (bottom.removeFromRight (72).reduced (8, 3));
    bottom.reduce (0, 3);
    bottom.removeFromRight (6);
    zoomIn.setBounds (bottom.removeFromRight (28));
    zoomButton.setBounds (bottom.removeFromRight (54).reduced (2, 0));
    zoomOut.setBounds (bottom.removeFromRight (28));
    bottom.removeFromRight (8);
    updateButton.setBounds (bottom.removeFromRight (150));
    zoomOut.setVisible (true);
    zoomIn.setVisible (true);
    top.removeFromLeft (124);
    for (auto* b : { &audioButton, &midiButton, &recordingButton, &looperButton, &backingButton, &rhythmButton, &tunerButton, &toolsButton })
    {
        b->setBounds (top.removeFromRight (34));
        top.removeFromRight (6);
    }
    addButton.setBounds (top.removeFromRight (74)); // a little wider than its icon and word
    top.removeFromRight (12);
    // The preset in the middle of the window, or as near to it as there is room
    const auto presetWidth = juce::jmin (430, top.getWidth());
    auto preset = top.withWidth (presetWidth).withX (juce::jlimit (top.getX(), top.getRight() - presetWidth, getWidth() / 2 - presetWidth / 2));
    previousPreset.setBounds (preset.removeFromLeft (34));
    preset.removeFromLeft (4);
    saveButton.setBounds (preset.removeFromRight (34));
    preset.removeFromRight (6);
    nextPreset.setBounds (preset.removeFromRight (34));
    preset.removeFromRight (4);
    presetBox.setBounds (preset);

    // One low bar, so that the gear has the whole width: signal in, the knobs, signal out
    r.reduce (14, 0);
    r.removeFromBottom (6);
    dock = r.removeFromBottom (58).withSizeKeepingCentre (juce::jmin (726, r.getWidth()), 58);
    auto controls = dock.reduced (10, 6);
    auto in = controls.removeFromLeft (150);
    inputBox.setBounds (in.removeFromTop (30).reduced (0, 1));
    inputMeter.setBounds (in.removeFromBottom (12));
    muteButton.setBounds (controls.removeFromRight (34).withSizeKeepingCentre (34, 34));
    controls.removeFromRight (8);
    outputMeter.setBounds (controls.removeFromRight (92).withSizeKeepingCentre (92, 12));
    controls.reduce (10, 0);
    const auto each = controls.getWidth() / 3;
    for (auto* k : { &inputKnob, &bpmKnob, &outputKnob })
        k->setBounds (controls.removeFromLeft (each).withSizeKeepingCentre (124, controls.getHeight()));
    r.removeFromTop (12);
    r.removeFromBottom (6);
    tuner.setBounds (r);
    if (practiceView != nullptr)
        practiceView->setBounds (r);
    if (toolsWanted && sideTools != nullptr)
    {
        songStrip->setBounds (r.removeFromBottom (SongStrip::height));
        r.removeFromBottom (8);
        sideTools->setBounds (r.removeFromLeft (SideTools::width));
        r.removeFromLeft (12);
    }
    viewport.setBounds (r);
    showWhatFits();
    layoutCards();
}

//==============================================================================
void MainComponent::rebuildCards()
{
    // Close editors whose plug-in was removed or replaced.
    std::vector<int> stale;
    for (auto& [uid, window] : editors)
        if (session.find (uid) != window->block)
            stale.push_back (uid);
    for (auto uid : stale)
        closeEditor (uid);

    // Only the state of blocks changed: keep the cards, and with them any knob being turned.
    const auto& blocks = session.blocks();
    if ((size_t) cards.size() == blocks.size() && std::equal (cards.begin(), cards.end(), blocks.begin(), [] (auto* c, auto& b) { return c->block == b; }))
    {
        for (auto* c : cards)
            c->sync();
        layoutCards(); // a block may have changed lanes without changing places
        return;
    }

    cards.clear();
    for (auto& b : session.blocks())
        strip.addAndMakeVisible (cards.add (new BlockCard (session, b, *this)));
    layoutCards();
}

void MainComponent::layoutCards()
{
    const auto position = viewport.getViewPosition();
    const auto split = session.mixer() != nullptr;
    std::vector<int> xs;
    const auto place = [&]
    {
        xs.clear();
        int x = 0;
        std::array<int, 2> lanes {};
        strip.laneEmpty = { true, true };
        const auto openLanes = [&]
        {
            strip.splitX = x;
            strip.laneLeft = x + gutter;
            lanes.fill (strip.laneLeft);
        };
        auto opened = false;
        for (auto* c : cards)
        {
            const auto& b = *c->block;
            if (split && ! opened && (b.lane != Lane::main || b.type == BlockType::mix))
            {
                openLanes();
                opened = true;
            }
            if (b.lane != Lane::main)
            {
                const auto lane = b.lane == Lane::a ? 0u : 1u;
                xs.push_back (lanes[lane]);
                lanes[lane] += BlockCard::widthFor (b) + gap;
                strip.laneEmpty[lane] = false;
                continue;
            }
            if (b.type == BlockType::mix)
            {
                strip.laneRight = juce::jmax (lanes[0], lanes[1], strip.laneLeft + 250) - gap;
                x = strip.laneRight + gutter;
            }
            xs.push_back (x);
            x += BlockCard::widthFor (b) + gap;
        }
        return x - gap;
    };
    strip.splitX = strip.laneLeft = strip.laneRight = 0;
    // Smaller cards get the room that this frees; larger ones keep the layout of 100 % and scroll upwards as well
    const auto bar = viewport.getScrollBarThickness();
    const auto widthInView = juce::roundToInt ((float) (viewport.getWidth() - (zoom > 1 ? bar : 0)) / zoom);
    const auto width = juce::jmax (place(), widthInView);
    const auto heightInView = viewport.getHeight() - (width > widthInView ? bar + 4 : 0);
    strip.setSize (width, juce::roundToInt ((float) heightInView / juce::jmin (1.0f, zoom)));

    // Each row is as high as its tallest card, and the two are at least as high as the mixer beside them.
    std::array<int, 2> rows {};
    int shared = 0, mixerHeight = 0;
    for (auto* c : cards)
    {
        const auto& b = *c->block;
        auto& tallest = b.type == BlockType::mix ? mixerHeight : b.lane == Lane::main ? shared : rows[b.lane == Lane::a ? 0 : 1];
        tallest = juce::jmax (tallest, BlockCard::heightFor (b));
    }
    for (size_t lane = 0; lane < 2; ++lane)
        if (strip.laneEmpty[lane])
            rows[lane] = emptyRow;
    const auto extra = juce::jmax (0, mixerHeight - (rows[0] + gap + rows[1]));
    rows[0] += extra / 2;
    rows[1] += extra - extra / 2;
    if (const auto room = juce::jmax (0, strip.getHeight() - gap); rows[0] + rows[1] > room)
    {
        // A row that needs less than half keeps what it needs
        const auto a = rows[0] <= room / 2 ? rows[0] : rows[1] <= room / 2 ? room - rows[1] : room / 2;
        rows = { a, room - a };
    }
    strip.laneHeights = rows;
    strip.rowB = rows[0] + gap;
    const auto bothRows = strip.rowB + rows[1];
    const auto markHeight = split ? juce::jmax (shared, bothRows) : shared;
    strip.markHeight = juce::jmin (strip.getHeight(), markHeight > 0 ? markHeight : emptyRow);

    for (int i = 0; i < cards.size(); ++i)
    {
        const auto& b = *cards[i]->block;
        const auto inLane = b.lane != Lane::main;
        const auto height = b.type == BlockType::mix ? juce::jmin (bothRows, strip.getHeight())
                                                     : juce::jmin (BlockCard::heightFor (b), inLane ? strip.laneHeight (b.lane) : strip.getHeight());
        cards[i]->setBounds (xs[(size_t) i], inLane ? strip.laneTop (b.lane) : 0, BlockCard::widthFor (b), height);
    }
    if (zoom > 1)
    {
        int bottom = strip.markHeight;
        for (auto* c : cards)
            bottom = juce::jmax (bottom, c->getBottom());
        strip.setSize (width, juce::jmax (bottom, (int) ((float) heightInView / zoom)));
    }
    strip.setTransform (juce::AffineTransform::scale (zoom));
    viewport.setScrollBarsShown (zoom > 1, true);
    canvas.setSize (juce::jmax (viewport.getWidth() - (zoom > 1 ? bar : 0), (int) ((float) width * zoom)), juce::jmax (1, (int) ((float) strip.getHeight() * zoom)));
    addToA.setVisible (split);
    addToB.setVisible (split);
    addToA.setBounds (strip.laneRight + 7, strip.laneTop (Lane::a) + cableY - 11, 26, 26);
    addToB.setBounds (strip.laneRight + 7, strip.laneTop (Lane::b) + cableY - 11, 26, 26);
    viewport.setViewPosition (position);
    strip.repaint();
}

void MainComponent::setZoom (float z, std::optional<juce::Point<int>> anchor)
{
    z = juce::jlimit (minZoom, maxZoom, z);
    if (std::abs (z - 1) < 0.01f)
        z = 1; // text is sharpest there
    if (juce::approximatelyEqual (z, zoom))
        return;
    const auto at = anchor ? viewport.getLocalPoint (this, *anchor) : juce::Point<int>();
    const auto held = (viewport.getViewPosition() + at).toFloat() / zoom;
    zoom = z;
    zoomButton.setButtonText (juce::String (juce::roundToInt (zoom * 100)) + "%");
    zoomOut.setEnabled (zoom > minZoom);
    zoomIn.setEnabled (zoom < maxZoom);
    layoutCards();
    viewport.setViewPosition ((held * zoom).roundToInt() - at);
}

void MainComponent::stepZoom (int direction, std::optional<juce::Point<int>> anchor)
{
    // To the next full 10 %
    const auto tenths = zoom * 10;
    setZoom ((direction > 0 ? std::floor (tenths + 1.01f) : std::ceil (tenths - 1.01f)) / 10, anchor);
}

void MainComponent::zoomToFit()
{
    int right = 1, bottom = 1;
    setZoom (1); // where every card has the height it needs, or the window's
    for (auto* c : cards)
    {
        right = juce::jmax (right, c->getRight());
        bottom = juce::jmax (bottom, c->block->lane == Lane::b ? c->getY() + BlockCard::heightFor (*c->block) : BlockCard::heightFor (*c->block));
    }
    // Rounded down, so that nothing sticks out
    setZoom (std::floor (100 * juce::jmin (1.0f, (float) viewport.getWidth() / (float) right, (float) viewport.getHeight() / (float) bottom)) / 100);
    viewport.setViewPosition (0, 0);
}

void MainComponent::showZoomMenu()
{
    juce::PopupMenu m;
    m.addItem (tr (u8"전체 보기", u8"Fit the whole chain"), [this] { zoomToFit(); });
    m.addSeparator();
    for (auto percent : { 50, 75, 100, 125, 150, 200 })
        m.addItem (juce::String (percent) + "%", true, juce::roundToInt (zoom * 100) == percent, [this, percent] { setZoom ((float) percent / 100); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (zoomButton).withDeletionCheck (*this));
}

void MainComponent::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const auto at = e.getEventRelativeTo (this).getPosition();
    if (! (e.mods.isCommandDown() || e.mods.isCtrlDown()) || ! viewport.isVisible() || ! viewport.getBounds().contains (at))
        return;
    const auto delta = w.isReversed ? -w.deltaY : w.deltaY;
    if (w.isSmooth || std::abs (delta) < 0.1f) // a touchpad
        setZoom (zoom * std::exp (delta), at);
    else
        stepZoom (delta > 0 ? 1 : -1, at);
}

void MainComponent::mouseMagnify (const juce::MouseEvent& e, float factor)
{
    if (const auto at = e.getEventRelativeTo (this).getPosition(); viewport.isVisible() && viewport.getBounds().contains (at))
        setZoom (zoom * factor, at);
}

/** Where something dropped at p goes, as a position among the cards other than `ignore`. */
MainComponent::Spot MainComponent::spotAt (juce::Point<int> p, const BlockCard* ignore) const
{
    const auto mixer = session.mixer();
    const auto afterSplit = mixer != nullptr && p.x >= strip.laneRight + gutter;
    const auto lane = mixer == nullptr || afterSplit || p.x < strip.splitX + 12 ? Lane::main : p.y < strip.laneTop (Lane::b) ? Lane::a : Lane::b;
    int index = 0, i = 0;
    for (auto* c : cards)
    {
        if (c == ignore)
            continue;
        ++i;
        if (c->block->lane == lane && (c->block == mixer ? afterSplit : p.x > c->getBounds().getCentreX()))
            index = i;
    }
    return { index, lane };
}

juce::Rectangle<int> MainComponent::markFor (Spot spot, const BlockCard* ignore) const
{
    // Just after the card before it in the same lane, or else just before the first one
    int x = spot.lane == Lane::main ? 3 : strip.laneLeft - 6, i = 0;
    for (auto* c : cards)
        if (c != ignore && i++ < spot.index && c->block->lane == spot.lane)
            x = c->getRight() + gap / 2;
    const auto inLane = spot.lane != Lane::main;
    return { juce::jmin (x, strip.getWidth() - 3) - 2, inLane ? strip.laneTop (spot.lane) : 0, 4, inLane ? strip.laneHeight (spot.lane) : strip.markHeight };
}

void MainComponent::cardDragged (BlockCard& card, const juce::MouseEvent& e, bool finished)
{
    const auto spot = spotAt (e.getEventRelativeTo (&strip).getPosition(), &card);
    strip.dropMark = finished ? juce::Rectangle<int>() : markFor (spot, &card);
    strip.repaint();
    if (finished)
    {
        session.move (card.block->uid, spot.index, spot.lane); // the cards are rebuilt later, asynchronously
        return;
    }
    const auto p = e.getEventRelativeTo (&viewport).getPosition();
    viewport.autoScroll (p.x, p.y, 40, 12);
}

void MainComponent::openEditor (int uid)
{
    if (auto it = editors.find (uid); it != editors.end())
    {
        it->second->toFront (true);
        return;
    }
    if (auto p = std::dynamic_pointer_cast<PluginBlock> (session.find (uid)); p != nullptr && p->getInstance() != nullptr)
        editors[uid] = std::make_unique<EditorWindow> (*this, p);
}

bool MainComponent::isInterestedInFileDrag (const juce::StringArray& files)
{
    if (practiceView != nullptr) // it would land in a chain that can't be seen
        return false;
    return std::any_of (files.begin(), files.end(), [] (auto& f) { return Session::isModelFile (f) || Session::isImpulseFile (f) || juce::File (f).hasFileExtension ("pedalo"); });
}

void MainComponent::filesDropped (const juce::StringArray& files, int x, int y)
{
    const auto p = strip.getLocalPoint (this, juce::Point<int> (x, y));
    auto [index, lane] = spotAt (p, nullptr);
    for (auto& path : files)
    {
        const juce::File f (path);
        if (f.hasFileExtension ("pedalo"))
        {
            selectPreset (f);
            return;
        }
        // Dropped on a block of the same kind: load it there. Anywhere else: insert a new block.
        const auto type = Session::isModelFile (f) ? BlockType::nam : BlockType::ir;
        auto* target = files.size() == 1 ? dynamic_cast<BlockCard*> (strip.getComponentAt (p)) : nullptr;
        if (target == nullptr && files.size() == 1)
            for (auto* c : cards)
                if (c->getBounds().contains (p))
                    target = c;
        if (target != nullptr && target->block->type == type)
            session.loadFile (target->block->uid, f);
        else if (target != nullptr && (type == BlockType::nam ? target->block->type == BlockType::amp : target->block->type == BlockType::cabinet))
        {
            // On the built-in one: the file takes its place
            const auto at = session.indexOf (target->block->uid);
            const auto where = target->block->lane;
            session.remove (target->block->uid);
            session.addFile (f, at, where);
        }
        else if (session.addFile (f, index, lane) != 0)
            ++index;
    }
}

bool MainComponent::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress ('t')) { setTunerVisible (! tuner.isVisible()); return true; }
    if (k == juce::KeyPress ('m')) { setMuted (! session.engine.muted); return true; }
    if (k == juce::KeyPress ('s', juce::ModifierKeys::commandModifier, 0)) { savePresetAs(); return true; }
    if (k.getModifiers().isCommandDown())
    {
        const auto code = k.getKeyCode();
        if (code == '+' || code == '=' || code == juce::KeyPress::numberPadAdd)      { stepZoom (1); return true; }
        if (code == '-' || code == '_' || code == juce::KeyPress::numberPadSubtract) { stepZoom (-1); return true; }
        if (code == '0' || code == juce::KeyPress::numberPad0)                       { setZoom (1); return true; }
    }
    if (k == juce::KeyPress::pageDownKey || k == juce::KeyPress::pageUpKey)
    {
        stepPreset (k == juce::KeyPress::pageDownKey ? 1 : -1);
        return true;
    }
    return false;
}

//==============================================================================
std::pair<juce::PopupMenu, int> MainComponent::pluginMenu (const juce::PluginDescription* current, std::function<void (const juce::PluginDescription&)> chosen) const
{
    struct Vendor
    {
        juce::PopupMenu menu;
        bool ticked = false;
    };
    std::map<juce::String, Vendor> vendors;
    auto types = plugins.getTypes();
    std::sort (types.begin(), types.end(), [] (auto& a, auto& b) { return a.name.compareIgnoreCase (b.name) < 0; });
    int effects = 0;
    for (auto& t : types)
        if (! t.isInstrument)
        {
            auto& vendor = vendors[t.manufacturerName.isEmpty() ? tr (u8"기타", u8"Other") : t.manufacturerName];
            const auto ticked = current != nullptr && t.isDuplicateOf (*current);
            vendor.menu.addItem (t.name + (t.pluginFormatName == "AudioUnit" ? " (AU)" : ""), true, ticked, [t, chosen] { chosen (t); });
            vendor.ticked = vendor.ticked || ticked;
            ++effects;
        }
    juce::PopupMenu m;
    for (auto& [name, vendor] : vendors)
        m.addSubMenu (name, vendor.menu, true, nullptr, vendor.ticked);
    return { m, effects };
}

void MainComponent::addScanItems (juce::PopupMenu& m)
{
    m.addItem ((scanner.isScanning() ? tr (u8"%1 스캔 중…", u8"Scanning %1…") : tr (u8"%1 스캔", u8"Scan for %1")).replace ("%1", pluginKind()), ! scanner.isScanning(), false, [this] { scanPlugins (false); });
    m.addItem (tr (u8"%1 전체 다시 스캔", u8"Rescan all %1").replace ("%1", pluginKind()), ! scanner.isScanning(), false, [this] { scanPlugins (true); });
}

void MainComponent::choosePlugin (BlockCard& card)
{
   #if ! (JUCE_IOS || JUCE_ANDROID) // no plug-ins there
    const auto block = std::dynamic_pointer_cast<PluginBlock> (card.block);
    if (block == nullptr)
        return;
    auto m = pluginMenu (&block->description, [this, uid = block->uid] (auto& d) { session.changePlugin (uid, d); }).first;
    m.addSeparator();
    addScanItems (m);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (card).withDeletionCheck (card));
   #else
    juce::ignoreUnused (card);
   #endif
}

void MainComponent::showAddMenu (Lane lane)
{
    juce::PopupMenu m;
    const auto models = [&] (const juce::String& name, BlockType type, const juce::StringArray& entries)
    {
        juce::PopupMenu sub;
        for (int i = 0; i < entries.size(); ++i)
        {
            juce::PopupMenu::Item item (entries[i]);
            item.shortcutKeyDescription = BlockCard::basis (type, i);
            item.action = [this, type, lane, i]
            {
                const auto uid = session.add (type, session.usualPlace (type, lane), lane);
                session.find (uid)->param ("model")->set ((float) i);
            };
            sub.addItem (std::move (item.setID (i + 1)));
        }
        m.addSubMenu (name, sub);
    };
    models (tr (u8"기본 앰프", u8"Built-in amp"), BlockType::amp, AmpBlock().param ("model")->choices);
    models (tr (u8"기본 캐비닛", u8"Built-in cabinet"), BlockType::cabinet, CabinetBlock().param ("model")->choices);
    m.addItem (tr (u8"NAM 앰프/페달", u8"NAM amp/pedal"), [this, lane] { session.add (BlockType::nam, -1, lane); });
    m.addItem (tr (u8"캐비닛 IR", u8"Cabinet IR"), [this, lane] { session.add (BlockType::ir, -1, lane); });
    m.addItem (tr (u8"노이즈 게이트", u8"Noise gate"), [this, lane] { session.add (BlockType::gate, 0, lane); });
    m.addItem (u8"EQ", [this, lane] { session.add (BlockType::eq, -1, lane); });
    if (lane == Lane::main)
        m.addItem (tr (u8"A/B 두 갈래로 나누기", u8"Split into lanes A and B"), session.mixer() == nullptr, false, [this] { session.split(); });

    // The built-in pedals go where players usually put them
    m.addSeparator();
    const auto pedals = [&] (const juce::String& name, std::initializer_list<std::pair<BlockType, juce::String>> entries)
    {
        juce::PopupMenu sub;
        for (auto& [type, label] : entries)
        {
            juce::PopupMenu::Item item (label);
            item.shortcutKeyDescription = BlockCard::basis (type); // dim, at the right
            item.action = [this, type = type, lane] { session.add (type, session.usualPlace (type, lane), lane); };
            sub.addItem (std::move (item.setID (sub.getNumItems() + 1)));
        }
        m.addSubMenu (name, sub);
    };
    pedals (tr (u8"드라이브", u8"Drive"), { { BlockType::overdrive, tr (u8"오버드라이브 (808)", u8"Overdrive (808)") },
                                           { BlockType::distortion, tr (u8"디스토션 (LM308)", u8"Distortion (LM308)") },
                                           { BlockType::fuzz, tr (u8"퍼즈 (실리콘 2석)", u8"Fuzz (two silicon transistors)") },
                                           { BlockType::sustainer, tr (u8"서스테이너 (4석)", u8"Sustainer (four transistors)") },
                                           { BlockType::highGain, tr (u8"하이게인 드라이브 (3단)", u8"High-gain drive (three stages)") } });
    pedals (tr (u8"다이내믹·필터", u8"Dynamics and filter"), { { BlockType::compressor, tr (u8"컴프레서 (OTA)", u8"Compressor (OTA)") },
                                                           { BlockType::wah, tr (u8"와우 (인덕터)", u8"Wah (inductor)") },
                                                           { BlockType::studioCompressor, tr (u8"컴프레서 (스튜디오)", u8"Compressor (studio)") } });
    pedals (tr (u8"모듈레이션", u8"Modulation"), { { BlockType::chorus, tr (u8"코러스 (BBD)", u8"Chorus (BBD)") },
                                                 { BlockType::phaser, tr (u8"페이저 (4단)", u8"Phaser (four stages)") },
                                                 { BlockType::tremolo, tr (u8"트레몰로 (음량 변조)", u8"Tremolo (volume)") },
                                                 { BlockType::flanger, tr (u8"플랜저 (BBD)", u8"Flanger (BBD)") } });
    pedals (tr (u8"딜레이·리버브", u8"Delay and reverb"), { { BlockType::delay, tr (u8"딜레이 (아날로그)", u8"Delay (analog)") },
                                                         { BlockType::reverb, tr (u8"리버브 (플레이트)", u8"Reverb (plate)") },
                                                         { BlockType::digitalDelay, tr (u8"딜레이 (디지털)", u8"Delay (digital)") } });
   #if ! (JUCE_IOS || JUCE_ANDROID) // no plug-ins there
    m.addSeparator();

    const auto [vst, effects] = pluginMenu (nullptr, [this, lane] (auto& d) { session.addPlugin (d, -1, lane); });
    m.addSubMenu (pluginKind(), vst, effects > 0);
    addScanItems (m);
   #endif
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (lane == Lane::a ? addToA : lane == Lane::b ? addToB : addButton).withDeletionCheck (*this));
}

void MainComponent::scanPlugins (bool all)
{
    scanner.start (all);
    updateStatus();
}

void MainComponent::setTunerVisible (bool show)
{
    session.engine.tunerActive = show;
    tuner.setVisible (show);
    tunerButton.setToggleState (show, juce::dontSendNotification);
    if (practiceView != nullptr)
        practiceView->setVisible (! show); // back again when the tuner goes
    showWhatFits();
}

void MainComponent::showPractice (std::optional<PracticePanel::Kind> kind)
{
    practiceView.reset();
    if (kind)
    {
        setTunerVisible (false); // which also turns the output on again
        practiceView = std::make_unique<PracticePanel> (practiceHost, *kind);
        addAndMakeVisible (*practiceView);
    }
    resized();
}

void MainComponent::showWhatFits()
{
    viewport.setVisible (practiceView == nullptr);
    const auto tools = toolsWanted && ! isNarrow() && practiceView == nullptr && ! tuner.isVisible();
    if (sideTools != nullptr)
    {
        sideTools->setVisible (tools);
        songStrip->setVisible (tools);
    }
    session.engine.tunerListening = tools;
}

void MainComponent::makeTools()
{
    sideTools = std::make_unique<SideTools> (practiceHost);
    songStrip = std::make_unique<SongStrip> (practiceHost);
    sideTools->onLargeTuner = [this] { setTunerVisible (true); };
    sideTools->onLargeRhythm = [this] { showRhythm(); };
    songStrip->onLarge = [this] { showPractice (PracticePanel::backing); };
    addChildComponent (*sideTools);
    addChildComponent (*songStrip);
}

void MainComponent::setToolsVisible (bool show)
{
    toolsWanted = show;
    toolsButton.setToggleState (show, juce::dontSendNotification);
    if (show && sideTools == nullptr)
        makeTools();
    resized();
}

void MainComponent::setMuted (bool mute)
{
    session.engine.muted = mute;
    muteButton.setToggleState (mute, juce::dontSendNotification);
}

void MainComponent::showAudioSettings()
{
    if (audioWindow != nullptr)
    {
        audioWindow->toFront (true);
        return;
    }
    audioPanel = new AudioPanel (devices, session);
    audioPanel->onDone = [this]
    {
        juce::MessageManager::callAsync ([window = audioWindow] // the button is in what goes away
        {
            if (auto* dialog = dynamic_cast<juce::DialogWindow*> (window.getComponent()))
                dialog->closeButtonPressed();
            else
                delete window.getComponent();
        });
    };
    audioWindow = present (audioPanel, audioTitle());
}

bool MainComponent::closeSheet()
{
   #if JUCE_IOS || JUCE_ANDROID
    for (int i = getNumChildComponents(); --i >= 0;)
        if (auto* sheet = dynamic_cast<Sheet*> (getChildComponent (i)))
        {
            delete sheet;
            return true;
        }
   #endif
    if (practiceView != nullptr)
    {
        showPractice ({});
        return true;
    }
    return false;
}

/** Takes ownership of content and shows it in a window, or over this screen on phones. */
juce::Component* MainComponent::present (juce::Component* content, const juce::String& title)
{
   #if JUCE_IOS || JUCE_ANDROID
    auto* sheet = new Sheet (content, title);
    addAndMakeVisible (sheet);
    sheet->setBounds (insets.subtractedFrom (getLocalBounds()));
    return sheet;
   #else
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (content);
    o.dialogTitle = title;
    o.dialogBackgroundColour = panel;
    o.componentToCentreAround = this;
    o.resizable = true;
    return o.launchAsync();
   #endif
}

void MainComponent::showMidiSettings()
{
    if (midiWindow != nullptr)
    {
        midiWindow->toFront (true);
        return;
    }
    midiWindow = present (new MidiPanel (midi, session), tr (u8"MIDI 풋스위치", u8"MIDI footswitch"));
}

/** Puts every text in the language that is chosen now. */
void MainComponent::retranslate()
{
    addButton.setButtonText (tr (u8"블록", u8"Block"));
    addButton.setTitle (tr (u8"블록 추가", u8"Add block"));
    addButton.setTooltip (addButton.getTitle());
    tunerButton.setButtonText (tr (u8"튜너", u8"Tuner"));
    audioButton.setButtonText (tr (u8"오디오 설정", u8"Audio settings"));
    midiButton.setButtonText ("MIDI");
    aboutButton.setButtonText (tr (u8"정보", u8"About"));
    aboutButton.setTooltip (tr (u8"언어, 버전, 개인정보 처리방침, 라이선스", u8"Language, version, privacy policy, licences"));
    for (auto [b, title] : { std::pair { &addToA, tr (u8"A 갈래에 블록 추가", u8"Add a block to lane A") }, { &addToB, tr (u8"B 갈래에 블록 추가", u8"Add a block to lane B") } })
    {
        b->setTitle (title);
        b->setTooltip (title);
    }
    for (auto [b, title] : { std::pair { &zoomOut, tr (u8"블록 작게", u8"Smaller blocks") }, { &zoomIn, tr (u8"블록 크게", u8"Larger blocks") }, { &zoomButton, tr (u8"블록 크기", u8"Size of the blocks") } })
    {
        b->setTitle (title);
        b->setTooltip (title);
    }
    muteButton.setButtonText (tr (u8"음소거", u8"Mute"));
    backingButton.setButtonText (tr (u8"백킹트랙", u8"Backing track"));
    looperButton.setButtonText (tr (u8"루퍼", u8"Looper"));
    recordingButton.setButtonText (tr (u8"녹음", u8"Recording"));
    for (auto [b, kind] : practiceButtons())
    {
        b->setTitle (b->getButtonText());
        b->setTooltip (b->getButtonText());
    }
    toolsButton.setButtonText (tr (u8"도구", u8"Tools"));
    toolsButton.setTooltip (tr (u8"체인 옆에 튜너, 리듬, 곡 보이기", u8"Show the tuner, rhythm and song around the chain"));
    rhythmButton.setButtonText (tr (u8"리듬", u8"Rhythm"));
    rhythmButton.setTitle (rhythmButton.getButtonText());
    rhythmButton.setTooltip (tr (u8"리듬: 메트로놈과 드럼", u8"Rhythm: metronome and drums"));
    saveButton.setButtonText (tr (u8"저장", u8"Save"));
    for (auto [b, key] : { std::pair { &tunerButton, " (T)" }, { &midiButton, "" }, { &audioButton, "" }, { &saveButton, juce::SystemStats::getOperatingSystemType() & juce::SystemStats::MacOSX ? " (Cmd+S)" : " (Ctrl+S)" }, { &muteButton, " (M)" } })
        b->setTooltip ((b == &saveButton ? tr (u8"프리셋 저장", u8"Save preset") : b == &midiButton ? tr (u8"MIDI 풋스위치", u8"MIDI footswitch") : b->getButtonText()) + key);
    for (auto [b, title] : { std::pair { &previousPreset, tr (u8"이전 프리셋", u8"Previous preset") }, { &nextPreset, tr (u8"다음 프리셋", u8"Next preset") } })
    {
        b->setTitle (title);
        b->setTooltip (title);
    }
    presetBox.setTextWhenNothingSelected (tr (u8"프리셋 선택", u8"Choose a preset"));
    presetBox.setTitle (tr (u8"프리셋", u8"Preset"));
    refreshPresets(); // its headings
    inputBox.setTitle (tr (u8"입력 채널", u8"Input channel"));
    refreshInputChannels();

    cards.clear(); // to have them made again
    rebuildCards();
    updateStatus();
    repaint();

    if (audioWindow != nullptr)
    {
        audioWindow.deleteAndZero();
        showAudioSettings();
    }
    if (aboutWindow != nullptr)
        aboutWindow->setName (aboutTitle());
    if (midiWindow != nullptr)
    {
        midiWindow.deleteAndZero();
        showMidiSettings();
    }
    if (sideTools != nullptr)
    {
        makeTools();
        resized();
    }
    if (practiceView != nullptr)
    {
        const auto covered = tuner.isVisible();
        showPractice (practiceView->kind);
        if (covered)
            setTunerVisible (true);
    }
    if (rhythmWindow != nullptr)
    {
        rhythmWindow.deleteAndZero();
        showRhythm();
    }
   #if JUCE_IOS || JUCE_ANDROID
    if (aboutWindow != nullptr)
        aboutWindow->toFront (false); // the language was changed there: the sheets made again must not cover it
   #endif
}

void MainComponent::showAbout()
{
    if (aboutWindow != nullptr)
    {
        aboutWindow->toFront (true);
        return;
    }
    auto panelToShow = std::make_unique<AboutPanel>();
    if (updater != nullptr)
        panelToShow->showUpdates (*updater, automaticUpdates, [this] (bool on)
        {
            automaticUpdates = on;
            if (onUpdateSettingChanged != nullptr)
                onUpdateSettingChanged();
        }, [this] { askToUpdate(); });
    panelToShow->onLanguageChanged = [this]
    {
        retranslate();
        if (onLanguageChanged != nullptr)
            onLanguageChanged();
    };
    aboutWindow = present (panelToShow.release(), aboutTitle());
}

void MainComponent::showRhythm()
{
    if (rhythmWindow != nullptr)
    {
       #if ! (JUCE_IOS || JUCE_ANDROID)
        if (auto* w = dynamic_cast<RhythmWindow*> (rhythmWindow.getComponent()); w != nullptr && w->isMinimised())
            w->setMinimised (false);
       #endif
        rhythmWindow->toFront (true);
        return;
    }
   #if JUCE_IOS || JUCE_ANDROID
    rhythmWindow = present (new PracticePanel (practiceHost, PracticePanel::rhythm), tr (u8"리듬", u8"Rhythm"));
   #else
    rhythmWindow = new RhythmWindow (*this);
   #endif
}

PracticePanel* MainComponent::rhythmPanel() const
{
    if (auto* w = dynamic_cast<juce::ResizableWindow*> (rhythmWindow.getComponent()))
        return dynamic_cast<PracticePanel*> (w->getContentComponent());
   #if JUCE_IOS || JUCE_ANDROID
    if (auto* sheet = dynamic_cast<Sheet*> (rhythmWindow.getComponent()))
        return dynamic_cast<PracticePanel*> (sheet->content.get());
   #endif
    return nullptr;
}

void MainComponent::stepPreset (int direction)
{
    if (presetFiles.isEmpty())
    {
        notify (tr (u8"저장된 프리셋이 없습니다.", u8"There are no saved presets."));
        return;
    }
    const auto i = presetFiles.indexOf (currentPreset);
    selectPreset (presetFiles[i < 0 ? 0 : (i + direction + presetFiles.size()) % presetFiles.size()]);
}

void MainComponent::selectPresetNumber (int index)
{
    if (juce::isPositiveAndBelow (index, presetFiles.size()))
        selectPreset (presetFiles[index]);
    else
        notify (tr (u8"%1번 프리셋이 없습니다.", u8"There is no preset %1.").replace ("%1", juce::String (index + 1)));
}

void MainComponent::notify (const juce::String& m)
{
    message = m;
    messageUntil = juce::Time::getMillisecondCounter() + 9000;
    repaint();
}

//==============================================================================
void MainComponent::refreshPresets()
{
    auto own = folders.presets().findChildFiles (juce::File::findFiles, false, "*.pedalo");
    std::sort (own.begin(), own.end(), [] (auto& a, auto& b) { return a.getFileName().compareNatural (b.getFileName()) < 0; });
    presetFiles.clear();
    for (auto& name : factory::presetNames())
        if (const auto f = folders.factoryPresets().getChildFile (name + ".pedalo"); f.existsAsFile())
            presetFiles.add (f);
    const auto builtIn = presetFiles.size();
    presetFiles.addArray (own);
    presetBox.clear (juce::dontSendNotification);
    for (int i = 0; i < presetFiles.size(); ++i)
    {
        if (builtIn > 0 && i == 0)
            presetBox.addSectionHeading (tr (u8"기본 프리셋", u8"Built-in presets"));
        if (builtIn > 0 && i == builtIn)
            presetBox.addSectionHeading (tr (u8"내 프리셋", u8"My presets"));
        presetBox.addItem (juce::String (i + 1) + "  " + presetFiles[i].getFileNameWithoutExtension(), i + 1);
    }
    presetBox.setSelectedId (presetFiles.indexOf (currentPreset) + 1, juce::dontSendNotification);
}

void MainComponent::selectPreset (const juce::File& f)
{
    if (! session.loadPreset (f))
    {
        notify (tr (u8"프리셋을 읽을 수 없습니다: ", u8"Couldn't read the preset: ") + f.getFileName());
        return;
    }
    currentPreset = f;
    presetBox.setSelectedId (presetFiles.indexOf (f) + 1, juce::dontSendNotification);
    inputKnob.slider.setValue (session.engine.inputGainDb, juce::dontSendNotification);
    outputKnob.slider.setValue (session.engine.outputGainDb, juce::dontSendNotification);
    bpmKnob.slider.setValue (session.engine.bpm, juce::dontSendNotification);
}

void MainComponent::setUpdater (Updater* u, bool automatic)
{
    updater = u;
    automaticUpdates = automatic;
    if (updater != nullptr && automatic)
        updater->check();
}

void MainComponent::refreshUpdate()
{
    if (updater == nullptr)
        return;
    const auto state = updater->state();
    // A take in progress, or minutes of splitting a song, come first
    auto busy = session.engine.practice.recorder.isRecording();
   #if PEDALO_SEPARATION
    busy = busy || practiceHost.separator.state() == Separator::State::separating;
   #endif
    if (state == Updater::State::ready && ! busy && ! updateStarted && updater->install())
    {
        updateStarted = true;
        if (onUpdateStarted != nullptr)
            onUpdateStarted();
    }

    juce::String label;
    if (updateStarted)
        label = tr (u8"설치하는 중…", u8"Installing…");
    else if (state == Updater::State::ready)
        label = tr (u8"녹음·분리 후 설치", u8"Waiting to install");
    else if (state == Updater::State::downloading)
        label = tr (u8"내려받는 중 ", u8"Downloading ") + juce::String (juce::roundToInt (100 * updater->progress())) + "%";
    else if (updater->available())
        label = tr (u8"%1 업데이트", u8"Update to %1").replace ("%1", updater->available()->version);
    const auto visible = label.isNotEmpty() && ! isNarrow();
    if (visible != updateButton.isVisible())
    {
        updateButton.setVisible (visible);
        repaint (getLocalBounds().removeFromBottom (28));
    }
    updateButton.setButtonText (label);
    updateButton.setTitle (label);
    updateButton.setTooltip (state == Updater::State::downloading ? tr (u8"누르면 내려받기를 취소합니다.", u8"Press to cancel the download.") : juce::String());

    // Trouble while updating is worth a word; being offline at the start isn't, and the About window tells who asks.
    if (const auto& e = updater->error(); e != updateError)
    {
        updateError = e;
        if (e.isNotEmpty() && updater->available())
            notify (e);
    }
}

void MainComponent::askToUpdate()
{
    if (updater == nullptr || ! updater->available() || updateStarted)
        return;
    if (updater->state() == Updater::State::downloading)
        return updater->cancel();
    if (updater->state() != Updater::State::idle)
        return;
    dialog = std::make_unique<juce::AlertWindow> (tr (u8"Pedalo %1 업데이트", u8"Update to Pedalo %1").replace ("%1", updater->available()->version),
                                                  tr (u8"내려받아 확인한 뒤 앱을 닫고 설치합니다. 끝나면 다시 열립니다.\n지금 세션, 설정, 녹음 파일은 남고, 루퍼와 녹음 타임라인은 비워집니다.",
                                                      u8"Downloads and checks the update, closes the app, installs and opens it again.\nYour session, settings and recorded files stay; the looper and the recording time line are emptied."),
                                                  juce::MessageBoxIconType::NoIcon, this);
    dialog->addButton (tr (u8"업데이트", u8"Update"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    dialog->addButton (tr (u8"바뀐 점 보기", u8"What's new"), 2);
    dialog->addButton (tr (u8"나중에", u8"Later"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    dialog->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<MainComponent> (this)] (int result)
    {
        if (safe == nullptr)
            return;
        safe->dialog->setVisible (false);
        if (result == 1)
            safe->updater->download();
        else if (result == 2 && safe->updater->available())
            juce::URL (safe->updater->available()->page()).launchInDefaultBrowser();
    }), false);
}

void MainComponent::savePresetAs()
{
    dialog = std::make_unique<juce::AlertWindow> (tr (u8"프리셋 저장", u8"Save preset"), tr (u8"같은 이름이 있으면 덮어씁니다.", u8"A preset with the same name is replaced."), juce::MessageBoxIconType::NoIcon, this);
    dialog->addTextEditor ("name", currentPreset.getFileNameWithoutExtension(), tr (u8"이름", u8"Name"));
    dialog->addButton (tr (u8"저장", u8"Save"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    dialog->addButton (tr (u8"취소", u8"Cancel"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    dialog->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<MainComponent> (this)] (int result)
    {
        if (safe == nullptr)
            return;
        const auto name = juce::File::createLegalFileName (safe->dialog->getTextEditorContents ("name").trim());
        safe->dialog->setVisible (false);
        if (result != 1 || name.isEmpty())
            return;
        const auto f = safe->folders.presets().getChildFile (name + ".pedalo");
        if (safe->session.savePreset (f))
        {
            safe->currentPreset = f;
            safe->notify (tr (u8"저장했습니다: ", u8"Saved: ") + name);
        }
        else
            safe->notify (tr (u8"저장하지 못했습니다: ", u8"Couldn't save: ") + f.getFullPathName());
        safe->refreshPresets();
    }), false);
}

//==============================================================================
void MainComponent::refreshInputChannels()
{
    juce::StringArray names;
    if (auto* d = devices.getCurrentAudioDevice())
    {
        const auto all = d->getInputChannelNames();
        const auto active = d->getActiveInputChannels();
        for (int i = 0; i < all.size(); ++i)
            if (active[i])
                names.add (all[i]);
    }
    const auto selected = juce::jlimit (0, juce::jmax (0, names.size() - 1), session.engine.inputChannel.load());
    inputBox.clear (juce::dontSendNotification);
    for (int i = 0; i < names.size(); ++i)
        inputBox.addItem (juce::String (i + 1) + ": " + names[i], i + 1);
    inputBox.setTextWhenNothingSelected (tr (u8"입력 없음", u8"No input"));
    inputBox.setSelectedId (names.isEmpty() ? 0 : selected + 1, juce::dontSendNotification);
    session.engine.inputChannel = selected;
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &session)
        rebuildCards();
    else if (source == &midi)
        midi.toXml()->writeTo (folders.midi());
    else
    {
        refreshInputChannels();
        if (const auto xml = devices.createStateXml())
            xml->writeTo (folders.audio());
    }
    updateStatus();
}

void MainComponent::updateStatus()
{
    juce::StringArray parts;
    if (scanner.isScanning())
        parts.add (tr (u8"%1 스캔 중 ", u8"Scanning %1 ").replace ("%1", pluginKind()) + juce::String (scanner.numDone()) + "/" + juce::String (scanner.numTotal()));

    if (auto* d = devices.getCurrentAudioDevice())
    {
        const auto rate = d->getCurrentSampleRate();
        const auto chainLatency = session.chainLatencySamples();
        const auto total = session.engine.deviceLatencySamples + chainLatency;
        parts.add (d->getTypeName() + ": " + d->getName());
        parts.add (juce::String (rate / 1000.0, 1) + " kHz / " + juce::String (d->getCurrentBufferSizeSamples()));
        if (rate > 0)
            parts.add (tr (u8"왕복 지연 ", u8"Round trip ") + juce::String (1000.0 * total / rate, 1) + " ms");
        parts.add ("CPU " + juce::String (juce::roundToInt (devices.getCpuUsage() * 100.0)) + "%");
        if (const auto dropouts = devices.getXRunCount(); dropouts > 0)
            parts.add (tr (u8"끊김 ", u8"Dropouts ") + juce::String (dropouts));
    }
    else
        parts.add (tr (u8"오디오 장치가 없습니다. ‘오디오 설정’에서 선택하세요.", u8"No audio device. Choose one in ‘Audio settings’."));

    if (const auto next = parts.joinIntoString ("    "); next != status)
    {
        status = next;
        repaint (getLocalBounds().removeFromBottom (28));
    }
}

void MainComponent::timerCallback()
{
    if (! closingEditors.empty() && ! PluginReaper::isPluginOnStack())
        std::exchange (closingEditors, {}).clear();
   #if JUCE_IOS || JUCE_ANDROID
    if (safeInsets() != insets) // there is no callback when only the safe area changes
    {
        resized();
        repaint();
    }
   #endif

    auto& e = session.engine;
    const auto inputPeak = e.inputPeak.exchange (0);
    inputMeter.update (inputPeak);
    if (audioPanel != nullptr)
        audioPanel->showInput (inputPeak);
    outputMeter.update (e.outputPeak.exchange (0));
    audioButton.setToggleState (audioWindow != nullptr, juce::dontSendNotification);
    midiButton.setToggleState (midiWindow != nullptr, juce::dontSendNotification);
    // Lit while open, and after that for as long as it goes on
    const auto recording = e.practice.recorder.isRecording();
    backingButton.setToggleState (isShowing (PracticePanel::backing) || (e.practice.player.isPlaying() && ! recording), juce::dontSendNotification);
    looperButton.setToggleState (isShowing (PracticePanel::looper) || e.practice.isLooping(), juce::dontSendNotification);
    recordingButton.setToggleState (isShowing (PracticePanel::recording) || recording, juce::dontSendNotification);
    rhythmButton.setToggleState (rhythmWindow != nullptr || e.practice.rhythm.isRunning(), juce::dontSendNotification);
    practiceHost.poll();
    refreshUpdate();
    if (! bpmKnob.slider.isMouseButtonDown() && std::abs (bpmKnob.slider.getValue() - e.bpm.load()) > 0.05) // the trainer, or the rhythm window
        bpmKnob.slider.setValue (e.bpm.load(), juce::dontSendNotification);
    for (auto* c : cards)
        c->refresh();

    ++ticks;
    if (sideTools != nullptr && sideTools->isVisible())
    {
        sideTools->refresh();
        songStrip->refresh();
    }
    const auto smallTuner = sideTools != nullptr && sideTools->isVisible();
    if ((tuner.isVisible() && ticks % 2 == 0) || (smallTuner && ticks % 3 == 0))
    {
        e.readTunerWindow (tunerWindow);
        const auto rate = e.getSpec().sampleRate;
        const auto size = juce::jlimit (2048, PitchDetector::windowSize, (int) (rate * 0.09)); // short windows react faster
        (smallTuner ? sideTools->tuner : tuner).update (PitchDetector::detect (tunerWindow.data() + tunerWindow.size() - (size_t) size, size, rate));
    }
    if (ticks % 15 == 0)
    {
        updateStatus();
        if (messageUntil != 0 && juce::Time::getMillisecondCounter() >= messageUntil)
        {
            messageUntil = 0;
            repaint();
        }
    }
}
