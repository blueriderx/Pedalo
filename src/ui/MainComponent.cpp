#include "MainComponent.h"
#include "engine/PluginReaper.h"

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
void TunerPanel::update (std::optional<float> hz)
{
    if (hz)
    {
        const auto n = PitchDetector::toNote (*hz);
        shownCents = active && n.name == note.name ? shownCents + 0.35f * (n.cents - shownCents) : n.cents;
        note = n;
        active = true;
        missed = 0;
    }
    else if (++missed > 8)
        active = false;
    repaint();
}

void TunerPanel::paint (juce::Graphics& g)
{
    g.fillAll (background);
    auto r = getLocalBounds().toFloat().withSizeKeepingCentre (juce::jmin (620.0f, (float) getWidth() - 40), 260);
    const auto inTune = active && std::abs (shownCents) < 3.0f;

    g.setColour (active ? (inTune ? good : text) : dim);
    g.setFont (font (110, true));
    g.drawText (active ? note.name : juce::String (u8"–"), r.removeFromTop (130), juce::Justification::centred);

    auto scale = r.removeFromTop (56);
    for (int c = -50; c <= 50; c += 10)
    {
        const auto x = scale.getCentreX() + scale.getWidth() * (float) c / 104.0f;
        g.setColour (c == 0 ? text : outline);
        g.fillRect (juce::Rectangle<float> (c == 0 ? 3.0f : 1.5f, c == 0 ? 40.0f : 22.0f).withCentre ({ x, scale.getCentreY() }));
    }
    if (active)
    {
        g.setColour (inTune ? good : accent);
        const auto x = scale.getCentreX() + scale.getWidth() * juce::jlimit (-50.0f, 50.0f, shownCents) / 104.0f;
        g.fillRoundedRectangle (juce::Rectangle<float> (8, 48).withCentre ({ x, scale.getCentreY() }), 4);
    }

    g.setFont (font (18));
    g.setColour (dim);
    g.drawText (active ? (shownCents >= 0 ? "+" : "") + juce::String (shownCents, 1) + " cents" : juce::String (u8"한 줄씩 울려 주세요. 튜너를 켠 동안 출력은 꺼집니다."),
                r.removeFromTop (40), juce::Justification::centred);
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

//==============================================================================
static juce::String pluginKind()
{
   #if JUCE_MAC
    return u8"플러그인"; // VST3 and Audio Units
   #else
    return "VST3";
   #endif
}

void MainComponent::ChainStrip::paint (juce::Graphics& g)
{
    // The cable between the pedals
    g.setColour (outline);
    g.fillRect (0, 24, getWidth(), 3);
    if (dropX >= 0)
    {
        g.setColour (accent);
        g.fillRoundedRectangle ((float) dropX - 2, 0, 4, (float) getHeight(), 2);
    }
}

MainComponent::MainComponent (Session& s, juce::AudioDeviceManager& d, juce::KnownPluginList& l, PluginScanner& sc, MidiController& mc, AppFolders f)
    : session (s), devices (d), plugins (l), scanner (sc), midi (mc), folders (std::move (f)),
      inputKnob ("Input", -24, 24, 0, s.engine.inputGainDb, "dB", accent),
      outputKnob ("Output", -60, 12, 0, s.engine.outputGainDb, "dB", accent, -12),
      bpmKnob ("Tempo", 30, 300, 120, s.engine.bpm, "BPM", dim)
{
    auto& e = session.engine;
    inputKnob.onChange = [&e] (float v) { e.inputGainDb = v; };
    outputKnob.onChange = [&e] (float v) { e.outputGainDb = v; };
    bpmKnob.onChange = [&e] (float v) { e.bpm = v; };

    addButton.setColour (juce::TextButton::buttonColourId, accent);
    addButton.setColour (juce::TextButton::textColourOffId, background);
    muteButton.setColour (juce::TextButton::buttonOnColourId, danger);
    addButton.onClick = [this] { showAddMenu(); };
    tunerButton.onClick = [this] { setTunerVisible (! tuner.isVisible()); };
    audioButton.onClick = [this] { showAudioSettings(); };
    midiButton.onClick = [this] { showMidiSettings(); };
    aboutButton.onClick = [this] { showAbout(); };
    aboutButton.setTooltip (u8"버전, 개인정보 처리방침, 라이선스");
    saveButton.onClick = [this] { savePresetAs(); };
    muteButton.onClick = [this] { setMuted (! session.engine.muted); };
    presetBox.setTextWhenNothingSelected (u8"프리셋 선택");
    presetBox.setTitle (u8"프리셋");
    presetBox.onChange = [this] { if (const auto i = presetBox.getSelectedId() - 1; juce::isPositiveAndBelow (i, presetFiles.size())) selectPreset (presetFiles[i]); };
    inputBox.setTitle (u8"입력 채널");
    inputBox.onChange = [this] { session.engine.inputChannel = juce::jmax (0, inputBox.getSelectedId() - 1); };

    for (auto* c : std::initializer_list<juce::Component*> { &addButton, &tunerButton, &audioButton, &midiButton, &aboutButton, &saveButton, &muteButton, &presetBox, &inputBox,
                                                            &inputKnob, &outputKnob, &bpmKnob, &inputMeter, &outputMeter, &viewport })
        addAndMakeVisible (c);
    addChildComponent (tuner);
    viewport.setViewedComponent (&strip, false);
    viewport.setScrollBarsShown (false, true);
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
            case MidiController::numActions:     break;
        }
    };
    scanner.onProgress = [this] { updateStatus(); };
    scanner.onFinished = [this] (juce::Array<PluginScanner::Failure> failures)
    {
        if (const auto xml = plugins.createXml())
            xml->writeTo (folders.plugins());
        auto text = juce::String (u8"스캔 완료: 플러그인 ") + juce::String (plugins.getNumTypes()) + juce::String (u8"개");
        if (! failures.isEmpty())
        {
            juce::StringArray names;
            for (auto& x : failures)
                names.add ((juce::File::isAbsolutePath (x.path) ? juce::File (x.path).getFileNameWithoutExtension() : x.path) + " (" + x.reason + ")");
            text << juce::String (u8" · 제외됨: ") << names.joinIntoString (", ");
        }
        notify (text);
    };

    refreshPresets();
    refreshInputChannels();
    rebuildCards();
    updateStatus();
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

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (background);
    g.setColour (panel);
    g.fillRect (getLocalBounds().removeFromTop (56));
    g.fillRect (getLocalBounds().removeFromBottom (28));
    g.setColour (text);
    g.setFont (font (20, true));
    g.drawText ("Pedalo", 18, 0, 110, 56, juce::Justification::centredLeft);
    g.setFont (font (13));
    const auto showingMessage = juce::Time::getMillisecondCounter() < messageUntil;
    g.setColour (showingMessage ? accent : dim);
    g.drawFittedText (showingMessage ? message : status, getLocalBounds().removeFromBottom (28).reduced (16, 0).withTrimmedRight (64), juce::Justification::centredLeft, 1, 0.75f);
}

void MainComponent::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (56).reduced (14, 12);
    aboutButton.setBounds (r.removeFromBottom (28).removeFromRight (72).reduced (8, 3));
    top.removeFromLeft (112);
    presetBox.setBounds (top.removeFromLeft (juce::jmin (230, top.getWidth() - 440)));
    top.removeFromLeft (6);
    saveButton.setBounds (top.removeFromLeft (60));
    audioButton.setBounds (top.removeFromRight (104));
    top.removeFromRight (6);
    midiButton.setBounds (top.removeFromRight (56));
    top.removeFromRight (6);
    tunerButton.setBounds (top.removeFromRight (56));
    top.removeFromRight (18);
    addButton.setBounds (top.removeFromRight (116));

    r.reduce (14, 14);
    auto left = r.removeFromLeft (92), right = r.removeFromRight (92);
    inputBox.setBounds (left.removeFromTop (28));
    muteButton.setBounds (right.removeFromTop (28));
    inputKnob.setBounds (left.removeFromBottom (108));
    outputKnob.setBounds (right.removeFromBottom (108));
    bpmKnob.setBounds (left.removeFromBottom (108));
    inputMeter.setBounds (left.reduced (0, 12).withSizeKeepingCentre (16, left.getHeight() - 24));
    outputMeter.setBounds (right.reduced (0, 12).withSizeKeepingCentre (16, right.getHeight() - 24));
    r.reduce (12, 0);
    viewport.setBounds (r);
    tuner.setBounds (r);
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
    int width = 0;
    for (auto* c : cards)
        width += BlockCard::widthFor (*c->block) + 12;
    width = juce::jmax (width - 12, viewport.getWidth());
    const auto scrolls = width > viewport.getWidth();
    strip.setSize (width, viewport.getHeight() - (scrolls ? viewport.getScrollBarThickness() + 4 : 0));

    int x = 0;
    for (auto* c : cards)
    {
        const auto w = BlockCard::widthFor (*c->block);
        c->setBounds (x, 0, w, strip.getHeight());
        x += w + 12;
    }
    viewport.setViewPosition (position);
}

int MainComponent::insertionIndex (int x, const BlockCard* ignore) const
{
    int index = 0;
    for (auto* c : cards)
        if (c != ignore && x > c->getBounds().getCentreX())
            ++index;
    return index;
}

void MainComponent::cardDragged (BlockCard& card, const juce::MouseEvent& e, bool finished)
{
    const auto x = e.getEventRelativeTo (&strip).x;
    const auto index = insertionIndex (x, &card);
    if (finished)
    {
        strip.dropX = -1;
        strip.repaint();
        session.move (card.block->uid, index); // the cards are rebuilt later, asynchronously
        return;
    }

    int i = 0, dropX = strip.getWidth() - 3;
    for (auto* c : cards)
        if (c != &card && i++ == index)
        {
            dropX = juce::jmax (3, c->getX() - 6);
            break;
        }
    strip.dropX = dropX;
    strip.repaint();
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
    return std::any_of (files.begin(), files.end(), [] (auto& f) { return Session::isModelFile (f) || Session::isImpulseFile (f) || juce::File (f).hasFileExtension ("pedalo"); });
}

void MainComponent::filesDropped (const juce::StringArray& files, int x, int y)
{
    const auto p = strip.getLocalPoint (this, juce::Point<int> (x, y));
    auto index = insertionIndex (p.x, nullptr);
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
        else if (session.addFile (f, index) != 0)
            ++index;
    }
}

bool MainComponent::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress ('t')) { setTunerVisible (! tuner.isVisible()); return true; }
    if (k == juce::KeyPress ('m')) { setMuted (! session.engine.muted); return true; }
    if (k == juce::KeyPress ('s', juce::ModifierKeys::commandModifier, 0)) { savePresetAs(); return true; }
    if (k == juce::KeyPress::pageDownKey || k == juce::KeyPress::pageUpKey)
    {
        stepPreset (k == juce::KeyPress::pageDownKey ? 1 : -1);
        return true;
    }
    return false;
}

//==============================================================================
void MainComponent::showAddMenu()
{
    juce::PopupMenu m;
    m.addItem (u8"NAM 앰프/페달", [this] { session.add (BlockType::nam); });
    m.addItem (u8"캐비닛 IR", [this] { session.add (BlockType::ir); });
    m.addItem (u8"노이즈 게이트", [this] { session.add (BlockType::gate, 0); });
    m.addItem (u8"EQ", [this] { session.add (BlockType::eq); });
    m.addSeparator();

    std::map<juce::String, juce::PopupMenu> vendors;
    auto types = plugins.getTypes();
    std::sort (types.begin(), types.end(), [] (auto& a, auto& b) { return a.name.compareIgnoreCase (b.name) < 0; });
    int effects = 0;
    for (auto& t : types)
        if (! t.isInstrument)
        {
            vendors[t.manufacturerName.isEmpty() ? juce::String (u8"기타") : t.manufacturerName].addItem (t.name + (t.pluginFormatName == "AudioUnit" ? " (AU)" : ""), [this, t] { session.addPlugin (t); });
            ++effects;
        }
    juce::PopupMenu vst;
    for (auto& [name, menu] : vendors)
        vst.addSubMenu (name, menu);
    m.addSubMenu (pluginKind(), vst, effects > 0);
    m.addItem (pluginKind() + juce::String (scanner.isScanning() ? u8" 스캔 중…" : u8" 스캔"), ! scanner.isScanning(), false, [this] { scanPlugins (false); });
    m.addItem (pluginKind() + juce::String (u8" 전체 다시 스캔"), ! scanner.isScanning(), false, [this] { scanPlugins (true); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (addButton).withDeletionCheck (*this));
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
    auto selector = std::make_unique<juce::AudioDeviceSelectorComponent> (devices, 1, 16, 1, 2, false, false, false, false);
    selector->setSize (560, 480);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (selector.release());
    o.dialogTitle = u8"오디오 설정";
    o.dialogBackgroundColour = panel;
    o.componentToCentreAround = this;
    o.resizable = true;
    audioWindow = o.launchAsync();
}

void MainComponent::showMidiSettings()
{
    if (midiWindow != nullptr)
    {
        midiWindow->toFront (true);
        return;
    }
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new MidiPanel (midi, session));
    o.dialogTitle = u8"MIDI 풋스위치";
    o.dialogBackgroundColour = panel;
    o.componentToCentreAround = this;
    o.resizable = true;
    midiWindow = o.launchAsync();
}

void MainComponent::showAbout()
{
    if (aboutWindow != nullptr)
    {
        aboutWindow->toFront (true);
        return;
    }
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new AboutPanel());
    o.dialogTitle = u8"Pedalo 정보";
    o.dialogBackgroundColour = panel;
    o.componentToCentreAround = this;
    o.resizable = true;
    aboutWindow = o.launchAsync();
}

void MainComponent::stepPreset (int direction)
{
    if (presetFiles.isEmpty())
    {
        notify (u8"저장된 프리셋이 없습니다.");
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
        notify (juce::String (index + 1) + juce::String (u8"번 프리셋이 없습니다."));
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
    presetFiles = folders.presets().findChildFiles (juce::File::findFiles, false, "*.pedalo");
    std::sort (presetFiles.begin(), presetFiles.end(), [] (auto& a, auto& b) { return a.getFileName().compareNatural (b.getFileName()) < 0; });
    presetBox.clear (juce::dontSendNotification);
    for (int i = 0; i < presetFiles.size(); ++i)
        presetBox.addItem (juce::String (i + 1) + "  " + presetFiles[i].getFileNameWithoutExtension(), i + 1);
    presetBox.setSelectedId (presetFiles.indexOf (currentPreset) + 1, juce::dontSendNotification);
}

void MainComponent::selectPreset (const juce::File& f)
{
    if (! session.loadPreset (f))
    {
        notify (juce::String (u8"프리셋을 읽을 수 없습니다: ") + f.getFileName());
        return;
    }
    currentPreset = f;
    presetBox.setSelectedId (presetFiles.indexOf (f) + 1, juce::dontSendNotification);
    inputKnob.slider.setValue (session.engine.inputGainDb, juce::dontSendNotification);
    outputKnob.slider.setValue (session.engine.outputGainDb, juce::dontSendNotification);
    bpmKnob.slider.setValue (session.engine.bpm, juce::dontSendNotification);
}

void MainComponent::savePresetAs()
{
    dialog = std::make_unique<juce::AlertWindow> (juce::String (u8"프리셋 저장"), juce::String (u8"같은 이름이 있으면 덮어씁니다."), juce::MessageBoxIconType::NoIcon, this);
    dialog->addTextEditor ("name", currentPreset.getFileNameWithoutExtension(), u8"이름");
    dialog->addButton (u8"저장", 1, juce::KeyPress (juce::KeyPress::returnKey));
    dialog->addButton (u8"취소", 0, juce::KeyPress (juce::KeyPress::escapeKey));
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
            safe->notify (juce::String (u8"저장했습니다: ") + name);
        }
        else
            safe->notify (juce::String (u8"저장하지 못했습니다: ") + f.getFullPathName());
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
    inputBox.setTextWhenNothingSelected (u8"입력 없음");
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
        parts.add (pluginKind() + juce::String (u8" 스캔 중 ") + juce::String (scanner.numDone()) + "/" + juce::String (scanner.numTotal()));

    if (auto* d = devices.getCurrentAudioDevice())
    {
        const auto rate = d->getCurrentSampleRate();
        const auto chainLatency = session.chainLatencySamples();
        const auto total = session.engine.deviceLatencySamples + chainLatency;
        parts.add (d->getTypeName() + ": " + d->getName());
        parts.add (juce::String (rate / 1000.0, 1) + " kHz / " + juce::String (d->getCurrentBufferSizeSamples()));
        if (rate > 0)
            parts.add (juce::String (u8"왕복 지연 ") + juce::String (1000.0 * total / rate, 1) + " ms");
        parts.add ("CPU " + juce::String (juce::roundToInt (devices.getCpuUsage() * 100.0)) + "%");
        if (const auto dropouts = devices.getXRunCount(); dropouts > 0)
            parts.add (juce::String (u8"끊김 ") + juce::String (dropouts));
    }
    else
        parts.add (u8"오디오 장치가 없습니다. ‘오디오 설정’에서 선택하세요.");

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

    auto& e = session.engine;
    inputMeter.update (e.inputPeak.exchange (0));
    outputMeter.update (e.outputPeak.exchange (0));
    for (auto* c : cards)
        c->refresh();

    ++ticks;
    if (tuner.isVisible() && ticks % 2 == 0)
    {
        e.readTunerWindow (tunerWindow);
        const auto rate = e.getSpec().sampleRate;
        const auto size = juce::jlimit (2048, PitchDetector::windowSize, (int) (rate * 0.09)); // short windows react faster
        tuner.update (PitchDetector::detect (tunerWindow.data() + tunerWindow.size() - (size_t) size, size, rate));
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
