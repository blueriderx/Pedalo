#include "MainComponent.h"
#include "engine/PluginReaper.h"
#include "session/Backup.h"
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

static constexpr int firstSong = 20000, setlistItem = 100000; // ids in the preset box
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
      bpmKnob ("Tempo", 30, 300, 120, s.engine.bpm, "BPM", dim), inputPitch (s.engine.inputSemitones)
{
    auto& e = session.engine;
    inputKnob.onChange = [&e] (float v) { e.inputGainDb = v; };
    outputKnob.onChange = [&e] (float v) { e.outputGainDb = v; };
    bpmKnob.onChange = [&e] (float v) { e.bpm = v; };

    muteButton.setColour (juce::TextButton::buttonOnColourId, danger);
    for (auto* b : { &tunerButton, &midiButton, &audioButton, &saveButton, &previousPreset, &nextPreset, &muteButton, &rhythmButton, &backingButton, &jamButton, &looperButton, &recordingButton, &toolsButton, &flowButton, &homeButton })
        b->getProperties().set ("bar", true);
    homeButton.onClick = [this] { goHome(); };
    previousPreset.onClick = [this] { stepPreset (-1); };
    nextPreset.onClick = [this] { stepPreset (1); };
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
    flowButton.onClick = [this] { setFlowVisible (! flowWanted); };
    practiceHost.notify = [this] (const juce::String& m) { notify (m); };
    aboutButton.onClick = [this] { showAbout(); };
    saveButton.onClick = [this] { savePresetAs(); };
    muteButton.onClick = [this] { setMuted (! session.engine.muted); };
    presetBox.onChange = [this]
    {
        const auto id = presetBox.getSelectedId();
        if (id == setlistItem)
        {
            showPresetInBox();
            showSetlists();
        }
        else if (id >= firstSong)
            playSong (id - firstSong);
        else if (juce::isPositiveAndBelow (id - 1, presetFiles.size()))
            selectPreset (presetFiles[id - 1]);
    };
    for (int i = 0; i < Block::numScenes; ++i)
    {
        auto& b = sceneButtons[(size_t) i];
        b.setButtonText (juce::String (i + 1));
        b.setColour (juce::TextButton::buttonOnColourId, accent);
        b.setColour (juce::TextButton::textColourOnId, background);
        b.onPress = [this, i] { pressScene (i); };
        b.onMenu = [this, i] { showSceneMenu (i); };
        addAndMakeVisible (b);
    }
    levelButton.getProperties().set ("bar", true);
    levelButton.getProperties().set ("icon", (int) Icon::gauge);
    levelButton.onClick = [this]
    {
        if (! autoLevel.canUndo())
            return toggleAutoLevel();
        juce::PopupMenu m;
        m.addItem (tr (u8"레벨 다시 맞추기", u8"Even out the levels again"), [this] { toggleAutoLevel(); });
        m.addItem (tr (u8"맞추기 전으로 되돌리기", u8"Back to the levels before"), [this] { autoLevel.undo(); notify (tr (u8"레벨을 되돌렸습니다.", u8"The levels are as before.")); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (levelButton).withDeletionCheck (*this));
    };
    addAndMakeVisible (levelButton);
    setlists.load (folders.setlists());
    inputBox.onChange = [this] { session.engine.inputChannel = juce::jmax (0, inputBox.getSelectedId() - 1); };

    for (auto* c : std::initializer_list<juce::Component*> { &tunerButton, &audioButton, &midiButton, &aboutButton, &saveButton, &previousPreset, &nextPreset, &muteButton, &rhythmButton, &backingButton, &jamButton, &looperButton, &recordingButton, &toolsButton, &flowButton, &homeButton, &presetBox, &inputBox,
                                                            &inputKnob, &outputKnob, &bpmKnob, &inputPitch, &inputMeter, &outputMeter, &viewport })
        addAndMakeVisible (c);
    shelf.onChoice = [this] (int kind, juce::Component& button) { showBlocks (Lane::main, button.getScreenBounds(), kind); };
    addAndMakeVisible (shelf);
    for (auto [b, icon] : { std::pair { &undoButton, Icon::undo }, { &redoButton, Icon::redo } })
    {
        b->getProperties().set ("icon", (int) icon);
        b->setEnabled (false);
        addAndMakeVisible (b);
    }
    undoButton.onClick = [this] { undo(); };
    redoButton.onClick = [this] { redo(); };
    addChildComponent (tuner);
    for (auto* b : { &addToA, &addToB })
    {
        b->onClick = [this, b] { showBlocks (b == &addToA ? Lane::a : Lane::b, b->getScreenBounds()); };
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
            case MidiController::looperPress:    practiceHost.pressLooper(); break;
            case MidiController::looperStop:     practiceHost.practice.stopLooper(); break;
            case MidiController::backingPlay:
            {
                if (const auto playing = practiceHost.isPlaying(); state.value_or (! playing) != playing)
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
            case MidiController::scene1:
            case MidiController::scene2:
            case MidiController::scene3:
            case MidiController::scene4:
                if (const auto i = a - MidiController::scene1; session.hasScene (i)) // a foot never stores one by mistake
                    session.recallScene (i);
                else
                    notify (tr (u8"장면 %1이 비어 있습니다.", u8"Scene %1 is empty.").replace ("%1", juce::String (i + 1)));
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
    setlistWindow.deleteAndZero();
    tonesWindow.deleteAndZero();
    packagesWindow.deleteAndZero();
    knobWindow.deleteAndZero();
    if (packages != nullptr)
        packages->onInstalled = nullptr;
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

    if (viewport.isVisible() && ! tuner.isVisible()) // the diagram has a panel of its own
    {
        g.setColour (background.withAlpha (0.55f));
        g.fillRoundedRectangle (board.toFloat(), 8);
        g.setColour (outline.withAlpha (0.7f));
        g.drawRoundedRectangle (board.toFloat().reduced (0.5f), 8, 1);
    }

    // The mark, a knob, and the name
    const auto mark = juce::Rectangle<float> (20, 20).withCentre ({ (float) r.getX() + 24, (float) r.getY() + (narrow ? 24.0f : 25.0f) });
    g.setColour (accent);
    g.drawEllipse (mark.reduced (1), 2);
    g.drawLine ({ mark.getCentre().getPointOnCircumference (2, 0.7f), mark.getCentre().getPointOnCircumference (8, 0.7f) }, 2.4f);
    g.setColour (text);
    g.setFont (font (narrow ? 14.0f : 17.0f, true).withExtraKerningFactor (narrow ? 0.08f : 0.16f));
    if (narrow || hasRoomForName())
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
    for (auto [b, icon] : { std::pair { &audioButton, Icon::audio }, { &midiButton, Icon::midi }, { &tunerButton, Icon::tuner }, { &saveButton, Icon::save }, { &muteButton, Icon::mute }, { &rhythmButton, Icon::rhythm }, { &backingButton, Icon::backing }, { &jamButton, Icon::jam }, { &looperButton, Icon::looper }, { &recordingButton, Icon::recording }, { &toolsButton, Icon::tools }, { &flowButton, Icon::flow }, { &homeButton, Icon::home } })
        b->getProperties().set ("icon", (int) (narrow && b == &saveButton ? Icon::none : icon));
    toolsButton.setVisible (! narrow);
    for (auto* b : { &tunerButton, &rhythmButton, &backingButton, &jamButton, &looperButton, &recordingButton })
        if (narrow)
            b->getProperties().set ("stacked", true);
        else
            b->getProperties().remove ("stacked");
    insets = safeInsets();
    auto r = insets.subtractedFrom (getLocalBounds());
    for (auto* w : { audioWindow.getComponent(), midiWindow.getComponent(), aboutWindow.getComponent(), rhythmWindow.getComponent(), setlistWindow.getComponent(), packagesWindow.getComponent(), tonesWindow.getComponent(), knobWindow.getComponent() })
        if (w != nullptr && w->getParentComponent() == this)
            w->setBounds (r);

    if (isNarrow())
    {
        auto top = r.removeFromTop (topHeight (true)).reduced (12, 0);
        auto row = top.removeFromTop (48).reduced (0, 4);
        row.removeFromLeft (112); // the title
        homeButton.setBounds (row.removeFromLeft (40));
        row.removeFromLeft (8);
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
        const auto third = (row.getWidth() - 12) / 3;
        audioButton.setBounds (row.removeFromRight (third));
        row.removeFromRight (6);
        midiButton.setBounds (row.removeFromRight (third));
        row.removeFromRight (6);
        flowButton.setBounds (row);
        row = top.removeFromTop (48).reduced (0, 4);
        const auto sixth = (row.getWidth() - 5 * 6) / 6;
        for (auto* b : { &tunerButton, &rhythmButton, &backingButton, &jamButton, &looperButton, &recordingButton })
        {
            b->setBounds (row.removeFromLeft (sixth));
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
        auto scenes = r.removeFromBottom (42).reduced (12, 0).withTrimmedTop (4);
        levelButton.setBounds (scenes.removeFromRight (44));
        scenes.removeFromRight (10);
        inputPitch.setBounds (scenes.removeFromLeft (52));
        scenes.removeFromLeft (10);
        const auto quarter = (scenes.getWidth() - 3 * 6) / 4;
        for (auto& b : sceneButtons)
        {
            b.setBounds (scenes.removeFromLeft (quarter));
            scenes.removeFromLeft (6);
        }
        inputMeter.setBounds (controls.removeFromLeft (16));
        controls.removeFromLeft (8);
        inputKnob.setBounds (controls.removeFromLeft (92));
        bpmKnob.setBounds (controls.removeFromLeft (92));
        outputMeter.setBounds (controls.removeFromRight (16));
        controls.removeFromRight (8);
        outputKnob.setBounds (controls.removeFromRight (92));

        r.reduce (12, 10);
        tuner.setBounds (r);
        layoutBoard (r);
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
    top.removeFromLeft (hasRoomForName() ? 124 : 36);
    homeButton.setBounds (top.removeFromLeft (34));
    top.removeFromLeft (6);
    for (auto* b : { &audioButton, &midiButton, &recordingButton, &looperButton, &jamButton, &backingButton, &rhythmButton, &tunerButton, &toolsButton })
    {
        b->setBounds (top.removeFromRight (34));
        top.removeFromRight (6);
    }
    top.removeFromRight (6);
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
    dock = r.removeFromBottom (58).withSizeKeepingCentre (juce::jmin (1000, r.getWidth()), 58);
    auto controls = dock.reduced (10, 6);
    const auto tight = dock.getWidth() < 880;
    auto in = controls.removeFromLeft (tight ? 116 : 150);
    inputBox.setBounds (in.removeFromTop (30).reduced (0, 1));
    inputMeter.setBounds (in.removeFromBottom (12));
    muteButton.setBounds (controls.removeFromRight (34).withSizeKeepingCentre (34, 34));
    controls.removeFromRight (8);
    const auto meterWidth = tight ? 64 : 92;
    outputMeter.setBounds (controls.removeFromRight (meterWidth).withSizeKeepingCentre (meterWidth, 12));
    controls.removeFromRight (8);
    levelButton.setBounds (controls.removeFromRight (34).withSizeKeepingCentre (34, 34));
    controls.removeFromRight (6);
    for (int i = Block::numScenes; --i >= 0;)
    {
        sceneButtons[(size_t) i].setBounds (controls.removeFromRight (28).withSizeKeepingCentre (28, 34));
        controls.removeFromRight (3);
    }
    controls.reduce (tight ? 4 : 10, 0);
    inputPitch.setBounds (controls.removeFromLeft (tight ? 44 : 100));
    const auto each = controls.getWidth() / 3;
    for (auto* k : { &inputKnob, &bpmKnob, &outputKnob })
        k->setBounds (controls.removeFromLeft (each).withSizeKeepingCentre (juce::jmin (124, each), controls.getHeight()));
    const auto low = getHeight() < 640; // every pixel counts for the knobs in the lanes
    r.removeFromTop (low ? 6 : 12);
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
    layoutBoard (r);
    showWhatFits();
    layoutCards();
}

/** The chain in its panel, below the buttons that add to it. */
void MainComponent::layoutBoard (juce::Rectangle<int> r)
{
    const auto narrow = isNarrow(), low = getHeight() < 640;
    const auto pad = low ? 4 : 8, rowHeight = low ? BlockShelf::height - 6 : BlockShelf::height;
    board = narrow ? r.expanded (6, 4) : r;
    const auto inside = board.reduced (narrow ? 6 : pad, pad).withTrimmedBottom (low ? 2 - pad : 0);
    auto steps = inside.withHeight (rowHeight);
    redoButton.setBounds (steps.removeFromRight (34));
    steps.removeFromRight (4);
    undoButton.setBounds (steps.removeFromRight (34));
    auto kinds = inside.withTrimmedRight (34 + 4 + 34 + 10);
    flowButton.getProperties().set ("bar", narrow);
    if (! narrow) // on a phone it is with the buttons at the top, as there the kinds are only above the pictures
    {
        flowButton.setBounds (kinds.removeFromLeft (34).withHeight (rowHeight));
        kinds.removeFromLeft (8);
    }
    const auto height = shelf.heightFor (kinds.getWidth(), rowHeight, narrow);
    shelf.setBounds (kinds.withHeight (height));
    viewport.setBounds (inside.withTrimmedTop (height + (low ? 3 : pad)));
    if (flow != nullptr)
    {
        flow->setBounds (narrow ? r : board);
        flow->setHeader (pad + height - (narrow ? 4 : 0)); // on a phone it does without the kinds: its lines have a + at every place
    }
    repaint();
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

    if (knobWindow != nullptr && std::none_of (session.blocks().begin(), session.blocks().end(), [this] (auto& b) { return b == knobBlock.lock(); }))
        knobWindow.deleteAndZero(); // its parameters are gone

    // Only the state of blocks changed: keep the cards, and with them any knob being turned.
    const auto& blocks = session.blocks();
    if ((size_t) cards.size() == blocks.size() && std::equal (cards.begin(), cards.end(), blocks.begin(), [] (auto* c, auto& b) { return c->block == b; }))
    {
        for (auto* c : cards)
            c->sync();
        layoutCards(); // a block may have changed lanes without changing places
        if (flow != nullptr)
            flow->sync();
        return;
    }

    cards.clear();
    for (auto& b : session.blocks())
        strip.addAndMakeVisible (cards.add (new BlockCard (session, b, *this)));
    layoutCards();
    if (flow != nullptr)
        flow->sync();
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
    std::array<int, 2> rows { emptyRow, emptyRow };
    setZoom (1); // where every card has the height it needs, or the window's
    for (auto* c : cards)
    {
        right = juce::jmax (right, c->getRight());
        const auto height = BlockCard::heightFor (*c->block);
        bottom = juce::jmax (bottom, height);
        if (c->block->lane != Lane::main)
        {
            auto& row = rows[c->block->lane == Lane::a ? 0 : 1];
            row = juce::jmax (row, height);
        }
    }
    if (session.mixer() != nullptr) // not where lane B is now: in a low window lane A has less than it needs
        bottom = juce::jmax (bottom, rows[0] + gap + rows[1]);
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
    if (flow != nullptr)
    {
        const auto spot = flow->spotAt (flow->getLocalPoint (this, juce::Point<int> (x, y)));
        index = spot.index;
        lane = spot.lane;
    }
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
        if (flow != nullptr)
        {
            const auto hit = files.size() == 1 ? flow->blockAt (flow->getLocalPoint (this, juce::Point<int> (x, y))) : nullptr;
            target = nullptr;
            for (auto* c : cards)
                if (c->block == hit)
                    target = c;
        }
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
        if ((code == 'z' || code == 'Z') && ! k.getModifiers().isAltDown())          { k.getModifiers().isShiftDown() ? redo() : undo(); return true; }
        if ((code == 'y' || code == 'Y') && ! k.getModifiers().isAltDown())          { redo(); return true; }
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
    // Of a plug-in that came with us and that the player has installed as well, theirs is shown
    const auto ours = packages != nullptr ? packages->searchPath() : juce::FileSearchPath();
    const auto isCopy = [&] (const juce::PluginDescription& d)
    {
        return ours.getNumPaths() > 0 && ours.isFileInPath (juce::File::createFileWithoutCheckingPath (d.fileOrIdentifier), true)
            && std::any_of (types.begin(), types.end(), [&] (auto& other) { return other.uniqueId == d.uniqueId && other.name == d.name && other.pluginFormatName == d.pluginFormatName
                                                                                   && ! ours.isFileInPath (juce::File::createFileWithoutCheckingPath (other.fileOrIdentifier), true); });
    };
    std::sort (types.begin(), types.end(), [] (auto& a, auto& b) { return a.name.compareIgnoreCase (b.name) < 0; });
    int effects = 0;
    for (auto& t : types)
        if (! t.isInstrument && ! isCopy (t))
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
    if (packages != nullptr && Packages::isSupported())
        m.addItem (tr (u8"무료 플러그인 받기…", u8"Get free plug-ins…"), [this] { showPackages(); });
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

std::vector<BlockPicker::Group> MainComponent::blockGroups (Lane lane, std::optional<int> at)
{
    std::vector<BlockPicker::Group> groups;
    const auto models = [&] (const juce::String& name, BlockType type, const juce::StringArray& entries)
    {
        auto& g = groups.emplace_back (BlockPicker::Group { name, {}, {} });
        for (int i = 0; i < entries.size(); ++i)
            g.entries.push_back ({ entries[i], type, i, true, [this, type, lane, i, at]
            {
                const auto uid = session.add (type, at ? *at : session.usualPlace (type, lane), lane);
                session.find (uid)->param ("model")->set ((float) i);
            } });
    };
    models (tr (u8"앰프", u8"Amp"), BlockType::amp, AmpBlock().param ("model")->choices);
    models (tr (u8"캐비닛", u8"Cabinet"), BlockType::cabinet, CabinetBlock().param ("model")->choices);

    // The built-in pedals go where players usually put them
    const auto pedals = [&] (const juce::String& name, std::initializer_list<std::pair<BlockType, juce::String>> entries)
    {
        auto& g = groups.emplace_back (BlockPicker::Group { name, {}, {} });
        for (auto& [type, label] : entries)
            g.entries.push_back ({ label, type, -1, true, [this, type = type, lane, at] { session.add (type, at ? *at : session.usualPlace (type, lane), lane); } });
    };
    pedals (tr (u8"드라이브", u8"Drive"), { { BlockType::overdrive, tr (u8"오버드라이브 (808)", u8"Overdrive (808)") },
                                           { BlockType::distortion, tr (u8"디스토션 (LM308)", u8"Distortion (LM308)") },
                                           { BlockType::fuzz, tr (u8"퍼즈 (실리콘 2석)", u8"Fuzz (two silicon transistors)") },
                                           { BlockType::sustainer, tr (u8"서스테이너 (4석)", u8"Sustainer (four transistors)") },
                                           { BlockType::highGain, tr (u8"하이게인 드라이브 (3단)", u8"High-gain drive (three stages)") },
                                           { BlockType::transparentDrive, tr (u8"오버드라이브 (투명)", u8"Overdrive (transparent)") },
                                           { BlockType::goldDrive, tr (u8"오버드라이브 (클린 블렌드)", u8"Overdrive (clean blend)") },
                                           { BlockType::bluesDrive, tr (u8"오버드라이브 (블루스)", u8"Overdrive (blues)") },
                                           { BlockType::orangeDistortion, tr (u8"디스토션 (오렌지)", u8"Distortion (orange)") },
                                           { BlockType::opAmpFuzz, tr (u8"퍼즈 (OP앰프)", u8"Fuzz (op-amp)") },
                                           { BlockType::trebleBoost, tr (u8"트레블 부스터 (게르마늄)", u8"Treble booster (germanium)") },
                                           { BlockType::cleanBoost, tr (u8"클린 부스트", u8"Clean boost") } });
    pedals (tr (u8"다이내믹·필터", u8"Dynamics"), { { BlockType::compressor, tr (u8"컴프레서 (OTA)", u8"Compressor (OTA)") },
                                                           { BlockType::wah, tr (u8"와우 (인덕터)", u8"Wah (inductor)") },
                                                           { BlockType::studioCompressor, tr (u8"컴프레서 (스튜디오)", u8"Compressor (studio)") },
                                                           { BlockType::graphicEq, tr (u8"그래픽 EQ (7밴드)", u8"Graphic EQ (seven bands)") },
                                                           { BlockType::acoustic, tr (u8"어쿠스틱 시뮬레이터", u8"Acoustic simulator") },
                                                           { BlockType::volume, tr (u8"볼륨 페달", u8"Volume pedal") } });
    pedals (tr (u8"모듈레이션", u8"Modulation"), { { BlockType::chorus, tr (u8"코러스 (BBD)", u8"Chorus (BBD)") },
                                                 { BlockType::phaser, tr (u8"페이저 (4단)", u8"Phaser (four stages)") },
                                                 { BlockType::tremolo, tr (u8"트레몰로 (음량 변조)", u8"Tremolo (volume)") },
                                                 { BlockType::flanger, tr (u8"플랜저 (BBD)", u8"Flanger (BBD)") },
                                                 { BlockType::vibrato, tr (u8"비브라토", u8"Vibrato") } });
    pedals (tr (u8"옥타브·피치", u8"Pitch"), { { BlockType::octaver, tr (u8"옥타버 (코드 가능)", u8"Octaver (chords too)") },
                                                        { BlockType::pitch, tr (u8"피치 페달", u8"Pitch pedal") } });
    pedals (tr (u8"딜레이·리버브", u8"Delay, reverb"), { { BlockType::delay, tr (u8"딜레이 (아날로그)", u8"Delay (analog)") },
                                                         { BlockType::reverb, tr (u8"리버브 (플레이트)", u8"Reverb (plate)") },
                                                         { BlockType::digitalDelay, tr (u8"딜레이 (디지털)", u8"Delay (digital)") } });

    BlockPicker::Group others { tr (u8"NAM·IR·게이트·EQ", u8"NAM, IR, gate, EQ"), {}, {} };
    for (auto& [type, label, place] : { std::tuple { BlockType::nam, tr (u8"NAM 앰프/페달", u8"NAM amp/pedal"), -1 }, { BlockType::ir, tr (u8"캐비닛 IR", u8"Cabinet IR"), -1 },
                                        { BlockType::gate, tr (u8"노이즈 게이트", u8"Noise gate"), 0 }, { BlockType::noiseReducer, tr (u8"노이즈 리듀서 (4밴드)", u8"Noise reducer (four bands)"), 0 }, { BlockType::eq, juce::String ("EQ"), -1 } })
        others.entries.push_back ({ label, type, -1, true, [this, lane, type = type, place = at.value_or (place)] { session.add (type, place, lane); } });
    if (canBrowseTones())
        others.entries.insert (others.entries.begin(), { tr (u8"TONE3000에서 찾기…", u8"Find on TONE3000…"), BlockType::nam, -1, true, [this, lane, at] { showTones (0, lane, at); } });
    if (lane == Lane::main)
        others.entries.push_back ({ tr (u8"A/B 두 갈래로 나누기", u8"Split into lanes A and B"), BlockType::mix, -1, session.mixer() == nullptr, [this] { session.split(); } });
    groups.push_back (std::move (others));
   #if ! (JUCE_IOS || JUCE_ANDROID) // no plug-ins there
    groups.push_back ({ pluginKind() + juce::String (u8" ▾"), {}, [this, lane, at]
    {
        juce::PopupMenu m;
        const auto [vst, effects] = pluginMenu (nullptr, [this, lane, at] (auto& d) { session.addPlugin (d, at.value_or (-1), lane); });
        m.addSubMenu (pluginKind(), vst, effects > 0);
        addScanItems (m);
        return m;
    } });
   #endif
    return groups;
}

void MainComponent::showBlocks (Lane lane, juce::Rectangle<int> target, int kind, std::optional<int> at)
{
    auto groups = blockGroups (lane, at);
    if (juce::isPositiveAndBelow (kind, (int) groups.size()))
    {
        if (groups[(size_t) kind].menu != nullptr)
            return groups[(size_t) kind].menu().showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (target).withDeletionCheck (*this));
        groups = { groups[(size_t) kind] };
    }
    auto picker = std::make_unique<BlockPicker> (session, static_cast<BlockCard::Listener&> (*this), std::move (groups));
    const auto size = picker->sizeFor (insets.subtractedFrom (getLocalBounds()));
    picker->setSize (size.x, size.y);
    auto& shown = *picker;
   #if JUCE_IOS || JUCE_ANDROID
    auto& box = juce::CallOutBox::launchAsynchronously (std::move (picker), getLocalArea (nullptr, target), this);
   #else
    auto& box = juce::CallOutBox::launchAsynchronously (std::move (picker), target, nullptr);
   #endif
    shown.onDone = [safe = juce::Component::SafePointer<juce::CallOutBox> (&box)] { if (safe != nullptr) safe->dismiss(); };
}

void MainComponent::scanPlugins (bool all)
{
    scanner.start (all);
    updateStatus();
}

void MainComponent::goHome()
{
    showPractice ({});
    setTunerVisible (false);
    viewport.setViewPosition (0, 0);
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
    viewport.setVisible (practiceView == nullptr && ! flowWanted);
    if (flow != nullptr)
        flow->setVisible (practiceView == nullptr && flowWanted && ! tuner.isVisible());
    shelf.setVisible (practiceView == nullptr && ! tuner.isVisible() && ! (flowWanted && isNarrow()));
    for (auto* b : { &undoButton, &redoButton })
        b->setVisible (practiceView == nullptr && ! tuner.isVisible());
    flowButton.setVisible (isNarrow() || (practiceView == nullptr && ! tuner.isVisible()));
    for (auto* b : { &zoomOut, &zoomIn, &zoomButton }) // the boxes have one size
        b->setEnabled (! flowWanted);
    if (! flowWanted)
    {
        zoomOut.setEnabled (zoom > minZoom);
        zoomIn.setEnabled (zoom < maxZoom);
    }
    const auto tools = toolsWanted && ! isNarrow() && practiceView == nullptr && ! tuner.isVisible();
    if (sideTools != nullptr)
    {
        sideTools->setVisible (tools);
        songStrip->setVisible (tools);
    }
    session.engine.tunerListening = tools;
    repaint();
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

void MainComponent::setFlowVisible (bool show)
{
    flowWanted = show;
    flowButton.setToggleState (show, juce::dontSendNotification);
    if (show && flow == nullptr)
    {
        flow = std::make_unique<FlowView> (session, static_cast<BlockCard::Listener&> (*this));
        flow->onAdd = [this] (FlowView::Spot spot, juce::Rectangle<int> target) { showBlocks (spot.lane, target, -1, spot.index); };
        addChildComponent (*flow);
        shelf.toFront (false);
        flowButton.toFront (false);
        undoButton.toFront (false);
        redoButton.toFront (false);
        tuner.toFront (false);
    }
    else if (! show)
        flow.reset();
    resized();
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

//==============================================================================
void MainComponent::storeScene (int i)
{
    session.storeScene (i);
    notify (tr (u8"지금 소리를 장면 %1에 담았습니다. 프리셋을 저장하면 함께 저장됩니다.", u8"Scene %1 is the present sound. Save the preset to keep it.").replace ("%1", juce::String (i + 1)));
}

void MainComponent::pressScene (int i)
{
    if (session.hasScene (i))
        session.recallScene (i);
    else
        storeScene (i);
    refreshScenes();
}

void MainComponent::undo() { stepHistory (true); }
void MainComponent::redo() { stepHistory (false); }

void MainComponent::stepHistory (bool back)
{
    if (! undoButton.isVisible()) // nothing changes out of sight
        return;
    autoLevel.cancel();
    levelButton.setToggleState (false, juce::dontSendNotification);
    const auto level = session.engine.chainLevelDb.load();
    const auto what = back ? session.undo() : session.redo();
    if (what.isEmpty())
        return;
    if (session.engine.chainLevelDb != level)
        autoLevel.forget(); // its own way back leads elsewhere now
    notify ((back ? tr (u8"실행 취소: ", u8"Undone: ") : tr (u8"다시 실행: ", u8"Done again: ")) + what);
}

void MainComponent::showSceneMenu (int i)
{
    juce::PopupMenu m;
    m.addItem (tr (u8"지금 소리를 장면 %1에 담기", u8"Store the present sound in scene %1").replace ("%1", juce::String (i + 1)), [this, i] { storeScene (i); refreshScenes(); });
    m.addItem (tr (u8"비우기", u8"Clear"), session.hasScene (i), false, [this, i] { session.clearScene (i); refreshScenes(); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (sceneButtons[(size_t) i]).withDeletionCheck (*this));
}

void MainComponent::refreshScenes()
{
    const auto differs = session.isSceneChanged();
    for (int i = 0; i < Block::numScenes; ++i)
    {
        auto& b = sceneButtons[(size_t) i];
        const auto there = session.hasScene (i), current = there && session.currentScene() == i;
        b.setColour (juce::TextButton::textColourOffId, there ? text : dim.withAlpha (0.55f));
        b.setToggleState (current, juce::dontSendNotification);
        b.setButtonText (juce::String (i + 1) + (current && differs ? "*" : ""));
        const auto name = tr (u8"장면 %1", u8"Scene %1").replace ("%1", juce::String (i + 1));
        b.setTitle (name);
        b.setTooltip (name + ": " + (! there ? tr (u8"비어 있음. 누르면 지금 소리를 담습니다", u8"empty. A press stores the present sound")
                                             : tr (u8"블록의 켜짐과 노브를 한 번에 바꿉니다. 오른쪽 클릭으로 다시 담거나 비웁니다", u8"sets the switches and knobs of all blocks at once. Right-click to store again or clear")));
    }
}

void MainComponent::toggleAutoLevel()
{
    if (autoLevel.state() != AutoLevel::State::idle)
    {
        autoLevel.cancel();
        notify (tr (u8"레벨 맞추기를 그만두었습니다.", u8"Stopped. The levels are as before."));
    }
    else if (! session.engine.isRunning())
        notify (tr (u8"먼저 오디오 장치를 켜세요.", u8"Turn on an audio device first."));
    else
        autoLevel.start();
    levelButton.setToggleState (autoLevel.state() != AutoLevel::State::idle, juce::dontSendNotification);
}

void MainComponent::showSetlists()
{
    if (setlistWindow != nullptr)
    {
        setlistWindow->toFront (true);
        return;
    }
    auto* p = new SetlistPanel (setlists, folders.root, presetFiles, [this] { return std::pair { currentPreset, session.currentScene() }; });
    p->onChange = [this] { setlistChanged(); };
    p->onPlay = [this] (int i) { playSong (i); };
    setlistWindow = present (p, tr (u8"곡 순서", u8"Setlists"));
}

void MainComponent::setlistChanged()
{
    if (! setlists.save (folders.setlists()))
        notify (tr (u8"저장하지 못했습니다: ", u8"Couldn't save: ") + folders.setlists().getFullPathName());
    refreshPresets();
}

void MainComponent::playSong (int i)
{
    const auto* list = setlists.current();
    if (list == nullptr || ! juce::isPositiveAndBelow (i, (int) list->songs.size()))
        return notify (tr (u8"%1번 곡이 없습니다.", u8"There is no song %1.").replace ("%1", juce::String (i + 1)));
    const auto song = list->songs[(size_t) i];
    setlists.position = i;
    if (const auto f = Setlists::fileFor (song, folders.root); f == juce::File())
        notify (tr (u8"이 곡에는 프리셋이 없습니다: ", u8"This song has no preset: ") + song.title);
    else if (selectPreset (f))
    {
        pendingScene = song.scene; // its plug-ins may still be loading
        notify (juce::String (i + 1) + "/" + juce::String (list->songs.size()) + "  " + song.title);
    }
    showPresetInBox();
}

bool MainComponent::canBrowseTones() const
{
   #if JUCE_IOS || JUCE_ANDROID
    return false; // the browser can't come back to the app there, as that is asleep by then
   #else
    return PEDALO_TONE3000 != 0;
   #endif
}

void MainComponent::browseTones (BlockCard& card) { showTones (card.block->uid, card.block->lane, {}); }

void MainComponent::showTones (int uid, Lane lane, std::optional<int> at)
{
    if (tone3000 == nullptr)
        tone3000 = std::make_unique<Tone3000> (folders.root);
    if (tonesWindow == nullptr)
    {
        tonesPanel = new Tone3000Panel (*tone3000, uid != 0);
        tonesWindow = present (tonesPanel, "TONE3000");
    }
    else
        tonesWindow->toFront (true);
    if (tonesPanel == nullptr)
        return;
    tonesPanel->setForBlock (uid != 0);
    tonesPanel->onFile = [this, uid, lane, at] (const juce::File& file)
    {
        const auto isCapture = Session::isModelFile (file);
        if (const auto b = session.find (uid); b != nullptr && b->type == (isCapture ? BlockType::nam : BlockType::ir))
            session.loadFile (uid, file);
        else if (b != nullptr) // the other kind: beside it, a cabinet after the amp
            session.addFile (file, session.indexOf (uid) + (isCapture ? 0 : 1), b->lane);
        else
            session.addFile (file, at.value_or (-1), lane != Lane::main && session.mixer() == nullptr ? Lane::main : lane);
    };
}

void MainComponent::showPackages()
{
    if (packages == nullptr)
        return;
    if (packagesWindow != nullptr)
    {
        packagesWindow->toFront (true);
        return;
    }
    packages->onInstalled = [this] (const juce::String& id, const juce::String& error) { packageInstalled (id, error); };
    packagesPanel = new PackagesPanel (*packages);
    packagesPanel->onInstall = [this] (const juce::String& id) { packages->install (id); };
    packagesPanel->onRemove = [this] (const juce::String& id)
    {
        if (packages->remove (id))
            packageInstalled ({}, {});
        else
            notify (tr (u8"쓰는 중이라 지울 수 없습니다. 체인에서 빼고 Pedalo를 다시 연 뒤 지우세요.", u8"It is in use. Take it out of the chain, open Pedalo again, and then remove it."));
    };
    packagesWindow = present (packagesPanel, tr (u8"무료 플러그인", u8"Free plug-ins"));
}

/** ...or removed, without an id. */
void MainComponent::packageInstalled (const juce::String& id, const juce::String& error)
{
    scanner.ownFolders = packages->searchPath();
    scanner.startOwn();
    if (const auto xml = plugins.createXml()) // without what is gone
        xml->writeTo (folders.plugins());
    const auto p = std::find_if (packages->all().begin(), packages->all().end(), [&] (auto& x) { return x.id == id; });
    if (error.isNotEmpty())
        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle (p != packages->all().end() ? p->name : juce::String()).withMessage (error).withButton (tr (u8"확인", u8"OK"), 0).withAssociatedComponent (packagesPanel != nullptr ? (juce::Component*) packagesPanel : this), nullptr);
    else if (p != packages->all().end() && packages->placeOf (*p) != Packages::Place::none)
        notify (tr (u8"설치했습니다: %1. 체인 위의 ‘VST3’에서 고르세요.", u8"Installed: %1. Choose it under ‘VST3’ above the chain.").replace ("%1", p->name));
    if (packagesPanel != nullptr)
        packagesPanel->refresh();
}

void MainComponent::chooseKnobs (int uid)
{
    const auto b = session.find (uid);
    if (b == nullptr || b->type != BlockType::plugin)
        return;
    knobWindow.deleteAndZero();
    knobBlock = b;
    knobWindow = present (new KnobPicker (session, uid), tr (u8"%1: 카드의 노브", u8"%1: knobs on the card").replace ("%1", b->displayName()));
}

void MainComponent::showKnobMenu (BlockCard& card, const juce::String& id, juce::Component& knob)
{
    const auto uid = card.block->uid;
    const auto it = card.block->knobMidi.find (id);
    juce::PopupMenu m;
    m.addItem (tr (u8"MIDI 페달이나 노브로 움직이기…", u8"Turn it with a MIDI pedal or knob…"), [this, uid, id]
    {
        const auto inputs = midi.getDevices();
        if (std::none_of (inputs.begin(), inputs.end(), [] (auto& d) { return d.connected; }))
            showMidiSettings(); // nothing could be heard
        midi.learn ({ true, uid, id });
        notify (tr (u8"페달이나 컨트롤러의 노브를 끝까지 움직이세요.", u8"Move the pedal, or the controller's knob, all the way."));
    });
    if (it != card.block->knobMidi.end())
        m.addItem (tr (u8"MIDI 지정 해제", u8"Clear the MIDI assignment") + " (" + it->second.describe() + ")", [this, uid, id] { midi.setKnobTrigger (uid, id, {}); });
    if (card.block->type == BlockType::plugin)
    {
        m.addSeparator();
        m.addItem (tr (u8"카드에서 빼기", u8"Take it off the card"), [this, uid, id]
        {
            if (const auto p = std::dynamic_pointer_cast<PluginBlock> (session.find (uid)))
            {
                auto shown = p->shown;
                std::erase_if (shown, [&] (auto& s) { return s.id == id; });
                session.setShown (uid, std::move (shown));
            }
        });
        m.addItem (tr (u8"카드에 표시할 노브…", u8"Knobs on the card…"), [this, uid] { chooseKnobs (uid); });
    }
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (knob).withDeletionCheck (card));
}

void MainComponent::backUp()
{
    chooser = std::make_unique<juce::FileChooser> (tr (u8"백업 저장", u8"Save the backup"), juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Pedalo " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d") + ".zip"), "*.zip");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [this] (const juce::FileChooser& fc)
    {
        if (fc.getResult() == juce::File())
            return;
        if (onSaveAll != nullptr)
            onSaveAll();
        const auto error = backup::create (folders.root, fc.getResult().withFileExtension ("zip"));
        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle (tr (u8"백업", u8"Backup"))
                                          .withMessage (error.isNotEmpty() ? error : tr (u8"저장했습니다. 설정, 프리셋, 곡 순서가 들어 있습니다.\nNAM·IR 파일, 곡과 녹음, 플러그인은 들어 있지 않으니 따로 보관하세요.", u8"Saved, with your settings, presets and setlists.\nNAM and IR files, songs, recordings and plug-ins are not in it: keep those separately."))
                                          .withButton (tr (u8"확인", u8"OK"), 0).withAssociatedComponent (this), nullptr);
    });
}

void MainComponent::restoreBackup()
{
    chooser = std::make_unique<juce::FileChooser> (tr (u8"복원할 백업 선택", u8"Choose the backup to restore"), juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.zip");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
    {
        if (fc.getResult() == juce::File())
            return;
        const auto error = backup::prepareRestore (fc.getResult(), folders.root);
        if (error.isNotEmpty())
            return juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle (tr (u8"복원", u8"Restore")).withMessage (error).withButton (tr (u8"확인", u8"OK"), 0).withAssociatedComponent (this), nullptr);
        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle (tr (u8"백업에서 복원", u8"Restore the backup"))
                                          .withMessage (tr (u8"Pedalo를 닫았다가 다시 열면 백업의 설정과 프리셋으로 바뀝니다. 이름이 같은 프리셋은 백업의 것으로 바뀌고, 다른 프리셋은 남습니다.\n지금 상태는 먼저 Backups 폴더에 저장됩니다.",
                                                            u8"Close Pedalo and open it again to change to the settings and presets of the backup. Presets with the same name are replaced, others stay.\nWhat you have now is saved to the folder Backups first."))
                                          .withButton (tr (u8"지금 닫기", u8"Close now"), 1).withButton (tr (u8"취소", u8"Cancel"), 0).withAssociatedComponent (this),
                                      [safe = SafePointer<MainComponent> (this)] (int button)
        {
            if (safe == nullptr)
                return;
            if (button != 1)
                backup::cancelRestore (safe->folders.root);
            else if (safe->onQuitWanted != nullptr)
                safe->onQuitWanted();
        });
    });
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
    {
        juce::StringArray kinds;
        for (auto& g : blockGroups (Lane::main))
            kinds.add (g.name);
        shelf.setKinds (kinds);
    }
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
    levelButton.setButtonText (tr (u8"자동 레벨", u8"Auto level"));
    levelButton.setTitle (levelButton.getButtonText());
    levelButton.setTooltip (tr (u8"자동 레벨: 8초쯤 연주하면 블록과 프리셋의 음량을 고르게 맞춥니다", u8"Auto level: play for about 8 seconds, and the levels of blocks and presets are evened out"));
    refreshScenes();
    inputPitch.retranslate();
    jamButton.setButtonText (tr (u8"잼트랙", u8"JamTrack"));
    backingButton.setButtonText (tr (u8"백킹트랙", u8"Backing track"));
    looperButton.setButtonText (tr (u8"루퍼", u8"Looper"));
    recordingButton.setButtonText (tr (u8"녹음", u8"Recording"));
    for (auto [b, kind] : practiceButtons())
    {
        b->setTitle (b->getButtonText());
        b->setTooltip (b->getButtonText());
    }
    toolsButton.setButtonText (tr (u8"도구", u8"Tools"));
    flowButton.setButtonText (tr (u8"흐름도", u8"Flow"));
    flowButton.setTitle (flowButton.getButtonText());
    homeButton.setButtonText (tr (u8"홈", u8"Home"));
    homeButton.setTitle (homeButton.getButtonText());
    homeButton.setTooltip (tr (u8"홈: 앰프와 이펙터가 있는 첫 화면", u8"Home: the amps and effects"));
    undoButton.setTitle (tr (u8"실행 취소", u8"Undo"));
    redoButton.setTitle (tr (u8"다시 실행", u8"Redo"));
   #if JUCE_MAC
    const juce::String undoKey (u8" (⌘Z)"), redoKey (u8" (⇧⌘Z)");
   #else
    const juce::String undoKey (" (Ctrl+Z)"), redoKey (" (Ctrl+Y)");
   #endif
    undoButton.setTooltip (undoButton.getTitle() + undoKey);
    redoButton.setTooltip (redoButton.getTitle() + redoKey);
    flowButton.setTooltip (tr (u8"장비 그림 대신 신호 흐름도와 큰 노브로 보기", u8"Show the chain as a diagram with large knobs, instead of pictures of gear"));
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
    setlistWindow.deleteAndZero();
    knobWindow.deleteAndZero();
    tonesWindow.deleteAndZero(); // the language has changed
    if (packagesWindow != nullptr)
    {
        packagesWindow.deleteAndZero();
        showPackages();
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
   #if ! (JUCE_IOS || JUCE_ANDROID) // shortcut: not on phones, whose file pickers give no plain files to write to
    panelToShow->showBackup ([this] { backUp(); }, [this] { restoreBackup(); });
   #endif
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
    if (const auto* list = setlists.current(); list != nullptr && ! list->songs.empty())
    {
        const auto count = (int) list->songs.size();
        return playSong (setlists.position < 0 ? 0 : (setlists.position + direction + count) % count);
    }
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
    if (setlists.current() != nullptr)
        return playSong (index);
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
    if (const auto* list = setlists.current())
    {
        presetBox.addSectionHeading (tr (u8"곡 순서: ", u8"Setlist: ") + list->name);
        for (int i = 0; i < (int) list->songs.size(); ++i)
            presetBox.addItem (juce::String (i + 1) + "  " + list->songs[(size_t) i].title, firstSong + i);
    }
    for (int i = 0; i < presetFiles.size(); ++i)
    {
        if (builtIn > 0 && i == 0)
            presetBox.addSectionHeading (tr (u8"기본 프리셋", u8"Built-in presets"));
        if (builtIn > 0 && i == builtIn)
            presetBox.addSectionHeading (tr (u8"내 프리셋", u8"My presets"));
        presetBox.addItem (juce::String (i + 1) + "  " + presetFiles[i].getFileNameWithoutExtension(), i + 1);
    }
    presetBox.addSeparator();
    presetBox.addItem (tr (u8"곡 순서…", u8"Setlists…"), setlistItem);
    showPresetInBox();
}

void MainComponent::showPresetInBox()
{
    const auto* list = setlists.current();
    const auto isSong = list != nullptr && juce::isPositiveAndBelow (setlists.position, (int) list->songs.size())
                     && Setlists::fileFor (list->songs[(size_t) setlists.position], folders.root) == currentPreset;
    presetBox.setSelectedId (isSong ? firstSong + setlists.position : presetFiles.indexOf (currentPreset) + 1, juce::dontSendNotification);
}

bool MainComponent::selectPreset (const juce::File& f)
{
    autoLevel.cancel();
    pendingScene = -1;
    if (! session.loadPreset (f))
    {
        notify (tr (u8"프리셋을 읽을 수 없습니다: ", u8"Couldn't read the preset: ") + f.getFileName());
        return false;
    }
    autoLevel.forget();
    currentPreset = f;
    showPresetInBox();
    refreshScenes();
    inputKnob.slider.setValue (session.engine.inputGainDb, juce::dontSendNotification);
    outputKnob.slider.setValue (session.engine.outputGainDb, juce::dontSendNotification);
    bpmKnob.slider.setValue (session.engine.bpm, juce::dontSendNotification);
    return true;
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
    {
        rebuildCards();
        refreshScenes();
    }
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
    if (session.engine.isStandingBy())
        parts.add (tr (u8"대기 중: 연주하면 깨어납니다", u8"Standby: play to wake"));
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
    jamButton.setToggleState (isShowing (PracticePanel::jam), juce::dontSendNotification);
    looperButton.setToggleState (isShowing (PracticePanel::looper) || e.practice.isLooping() || e.practice.isCounting (Practice::looperTake), juce::dontSendNotification);
    recordingButton.setToggleState (isShowing (PracticePanel::recording) || recording, juce::dontSendNotification);
    rhythmButton.setToggleState (rhythmWindow != nullptr || e.practice.rhythm.isRunning(), juce::dontSendNotification);
    practiceHost.poll();
    if (! editors.empty())
        e.wake(); // whoever turns things there wants to see them work
    if (pendingScene >= 0 && ! session.isLoading())
        session.recallScene (std::exchange (pendingScene, -1));
    if (autoLevel.state() != AutoLevel::State::idle)
    {
        if (autoLevel.update())
        {
            levelButton.setToggleState (false, juce::dontSendNotification);
            const auto level = e.chainLevelDb.load();
            notify (tr (u8"레벨을 맞췄습니다 (전체 %1 dB). 프리셋을 저장하면 함께 저장되고, 단추를 다시 누르면 되돌릴 수 있습니다.", u8"Levels evened out (overall %1 dB). Save the preset to keep them; press the button again to go back.")
                        .replace ("%1", (level > 0 ? "+" : "") + juce::String (level, 1)));
        }
        else if (ticks % 6 == 0)
            notify (tr (u8"평소처럼 연주하세요: ", u8"Play as you usually do: ") + juce::String (juce::roundToInt (100 * autoLevel.progress())) + "%");
    }
    undoButton.setEnabled (session.canUndo());
    redoButton.setEnabled (session.canRedo());
    refreshUpdate();
    if (! bpmKnob.slider.isMouseButtonDown() && std::abs (bpmKnob.slider.getValue() - e.bpm.load()) > 0.05) // the trainer, or the rhythm window
        bpmKnob.slider.setValue (e.bpm.load(), juce::dontSendNotification);
    for (auto* c : cards)
        c->refresh();
    if (flow != nullptr)
        flow->refresh();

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
        if (session.currentScene() >= 0)
            refreshScenes(); // is it still what was stored?
        updateStatus();
        if (messageUntil != 0 && juce::Time::getMillisecondCounter() >= messageUntil)
        {
            messageUntil = 0;
            repaint();
        }
    }
}
