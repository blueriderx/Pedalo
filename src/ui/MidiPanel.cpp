#include "MidiPanel.h"

using namespace style;

/** "what it does | switch | learn | clear" */
struct MidiPanel::Row : juce::Component
{
    Row (MidiPanel& p, juce::String n, MidiTrigger t, MidiController::Target target) : name (std::move (n)), trigger (t)
    {
        auto& m = p.midi;
        listening = m.learning() == target;
        learn.setButtonText (listening ? tr (u8"취소", u8"Cancel") : tr (u8"지정", u8"Assign"));
        learn.setToggleState (listening, juce::dontSendNotification);
        learn.setTitle (tr (u8"%1 풋스위치 지정", u8"Assign a footswitch to %1").replace ("%1", name));
        learn.onClick = [&m, target, active = listening] { active ? m.cancelLearn() : m.learn (target); };
        clear.setEnabled ((bool) trigger);
        clear.setTitle (tr (u8"%1 지정 해제", u8"Clear the footswitch of %1").replace ("%1", name));
        if (isKnob = target.knob.isNotEmpty(); isKnob)
            clear.onClick = [&m, target] { if (m.learning() == target) m.cancelLearn(); m.setKnobTrigger (target.id, target.knob, {}); };
        else
            clear.onClick = [&m, target] { target.isBlock ? m.setBlockTrigger (target.id, {}) : m.setTrigger ((MidiController::Action) target.id, {}); };
        addAndMakeVisible (learn);
        addAndMakeVisible (clear);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (0, 3);
        clear.setBounds (r.removeFromRight (56));
        r.removeFromRight (6);
        learn.setBounds (r.removeFromRight (64));
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().withTrimmedRight (136);
        g.setFont (font (15));
        g.setColour (listening ? accent : trigger ? text : dim);
        g.drawFittedText (listening ? isKnob ? tr (u8"페달을 움직이세요…", u8"Move the pedal…") : tr (u8"풋스위치를 밟으세요…", u8"Press the footswitch…") : trigger ? trigger.describe() : tr (u8"없음", u8"None"), r.removeFromRight (juce::jmin (170, r.getWidth() / 2)), juce::Justification::centredLeft, 1);
        g.setColour (text);
        g.drawFittedText (name, r, juce::Justification::centredLeft, 1);
    }

    const juce::String name;
    const MidiTrigger trigger;
    bool listening = false, isKnob = false;
    juce::TextButton learn, clear { tr (u8"해제", u8"Clear") };
};

MidiPanel::MidiPanel (MidiController& m, Session& s) : midi (m), session (s)
{
    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);
    midi.addChangeListener (this);
    session.addChangeListener (this);
    setSize (560, 620);
    rebuild();
    startTimerHz (10);
}

MidiPanel::~MidiPanel()
{
    midi.removeChangeListener (this);
    session.removeChangeListener (this);
    midi.cancelLearn();
}

void MidiPanel::rebuild()
{
    items.clear();
    int y = 0;
    const auto width = juce::jmax (300, getWidth() - 48);
    const auto place = [&] (juce::Component* c, int height)
    {
        content.addAndMakeVisible (items.add (c));
        c->setBounds (0, y, width, height);
        y += height;
    };
    const auto heading = [&] (const juce::String& t)
    {
        y += 10;
        auto* l = new juce::Label ({}, t);
        l->setFont (font (16, true));
        l->setBorderSize ({ 0, 0, 0, 0 });
        place (l, 30);
    };
    const auto note = [&] (const juce::String& t, int height)
    {
        auto* l = new juce::Label ({}, t);
        l->setFont (font (13.5f));
        l->setColour (juce::Label::textColourId, dim);
        l->setBorderSize ({ 0, 0, 0, 0 });
        l->setJustificationType (juce::Justification::topLeft);
        place (l, height);
    };
    const auto toggle = [&] (const juce::String& t, bool on, std::function<void (bool)> change)
    {
        auto* b = new juce::ToggleButton (t);
        b->setToggleState (on, juce::dontSendNotification);
        b->setColour (juce::ToggleButton::tickColourId, accent);
        b->onClick = [b, change] { change (b->getToggleState()); };
        place (b, 30);
    };

    heading (tr (u8"MIDI 입력", u8"MIDI inputs"));
    const auto devices = midi.getDevices();
    if (devices.empty())
        note (tr (u8"연결된 MIDI 장치가 없습니다. 연결하면 여기에 바로 나타납니다.", u8"No MIDI devices. They appear here as soon as you connect them."), 24);
    for (auto& d : devices)
        toggle (d.info.name + (! d.present ? tr (u8"  (연결 끊김)", u8"  (disconnected)") : d.wanted && ! d.connected ? tr (u8"  (열 수 없음: 다른 앱이 사용 중일 수 있습니다)", u8"  (can't be opened: another app may be using it)") : juce::String()),
                d.wanted, [this, info = d.info] (bool on) { midi.setDeviceWanted (info, on); });
    if (! devices.empty() && std::none_of (devices.begin(), devices.end(), [] (auto& d) { return d.connected; }))
    {
        note (tr (u8"풋스위치가 연결된 입력을 켜세요. 켜기 전에는 신호를 받지 않습니다.", u8"Turn on the input your footswitch is connected to. Until then nothing is received."), 24);
        items.getLast()->setColour (juce::Label::textColourId, accent);
    }

    heading (tr (u8"모든 프리셋 공통", u8"Shared by all presets"));
    const juce::String names[] { tr (u8"다음 프리셋", u8"Next preset"), tr (u8"이전 프리셋", u8"Previous preset"), tr (u8"튜너", u8"Tuner"), tr (u8"음소거", u8"Mute"),
                                 tr (u8"루퍼 누르기", u8"Looper: press"), tr (u8"루퍼 멈춤", u8"Looper: stop"), tr (u8"백킹트랙 재생/정지", u8"Backing track: play/pause"),
                                 tr (u8"리듬 시작/정지", u8"Rhythm: start/stop"), tr (u8"녹음 시작/정지", u8"Recording: start/stop"),
                                 tr (u8"장면 1", u8"Scene 1"), tr (u8"장면 2", u8"Scene 2"), tr (u8"장면 3", u8"Scene 3"), tr (u8"장면 4", u8"Scene 4") };
    static_assert (std::size (names) == MidiController::numActions);
    for (int a = 0; a < MidiController::numActions; ++a)
    {
        if (a == MidiController::looperPress)
            heading (tr (u8"연습", u8"Practice"));
        if (a == MidiController::scene1)
            heading (tr (u8"장면", u8"Scenes"));
        place (new Row (*this, names[a], midi.getTrigger ((MidiController::Action) a), { false, a }), 36);
    }

    heading (tr (u8"블록 켜기/끄기", u8"Blocks on/off"));
    note (tr (u8"지정은 프리셋과 함께 저장됩니다. 지정한 뒤 프리셋을 저장하세요.", u8"These are saved with the preset. Save it after assigning."), 24);
    int index = 0;
    for (auto& b : session.blocks())
        place (new Row (*this, juce::String (++index) + ". " + b->displayName() + (b->file != juce::File() ? " - " + b->file.getFileNameWithoutExtension() : juce::String()),
                        b->midi, { true, b->uid }), 36);

    heading (tr (u8"노브 움직이기", u8"Turning knobs"));
    note (tr (u8"익스프레션 페달이나 컨트롤러의 노브로 블록의 노브를 돌립니다. 프리셋과 함께 저장됩니다.", u8"An expression pedal or a controller's knob turns a knob of a block. Saved with the preset."), 24);
    index = 0;
    for (auto& b : session.blocks())
    {
        const auto name = juce::String (++index) + ". " + b->displayName() + " - ";
        for (auto& [id, trigger] : b->knobMidi)
            place (new Row (*this, name + b->knobName (id), trigger, { true, b->uid, id }), 36);
        if (const auto t = midi.learning(); t && t->isBlock && t->id == b->uid && t->knob.isNotEmpty() && ! b->knobMidi.contains (t->knob)) // new
            place (new Row (*this, name + b->knobName (t->knob), {}, *t), 36);
    }
    auto* more = new juce::TextButton (tr (u8"노브 추가…", u8"Add a knob…"));
    more->onClick = [this, more] { chooseKnob (*more); };
    place (more, 30);

    heading (tr (u8"옵션", u8"Options"));
    toggle (tr (u8"프로그램 체인지(PC)로 프리셋 선택: PC 0이 1번 프리셋", u8"Program changes (PC) choose presets: PC 0 is preset 1"), midi.programSelectsPreset, [this] (bool on) { midi.programSelectsPreset = on; midi.optionsChanged(); });
    toggle (tr (u8"래치 스위치: 밟을 때마다 켜짐(127)과 꺼짐(0)을 번갈아 보냄", u8"Latching switch: alternates between on (127) and off (0)"), midi.latching, [this] (bool on) { midi.latching = on; midi.optionsChanged(); });
    note (tr (u8"두 번 밟아야 한 번 반응하면 래치 스위치 옵션을 켜세요.", u8"Turn this on if you have to press twice for each reaction."), 24);

    content.setSize (width, y + 8);
}

void MidiPanel::chooseKnob (juce::Component& button)
{
    juce::PopupMenu m;
    int index = 0;
    for (auto& b : session.blocks())
    {
        juce::PopupMenu sub;
        const auto add = [&] (const juce::String& id) { sub.addItem (b->knobName (id), ! b->knobMidi.contains (id), false, [this, target = MidiController::Target { true, b->uid, id }] { midi.learn (target); }); };
        for (auto& p : b->params)
            if (p->id != "model")
                add (p->id);
        if (auto* p = dynamic_cast<PluginBlock*> (b.get()))
            for (auto& s : p->shown)
                add (s.id);
        const auto name = juce::String (++index) + ". " + b->displayName();
        if (sub.getNumItems() > 0)
            m.addSubMenu (name, sub);
        else if (b->type == BlockType::plugin)
            m.addItem (name + tr (u8" (먼저 블록 메뉴에서 카드에 노브를 놓으세요)", u8" (first put knobs on its card, in the block's menu)"), false, false, nullptr);
    }
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (button).withDeletionCheck (*this));
}

void MidiPanel::timerCallback()
{
    if (midi.lastMessage() != shownMessage)
    {
        shownMessage = midi.lastMessage();
        repaint();
    }
}

void MidiPanel::paint (juce::Graphics& g)
{
    g.fillAll (panel);
    const auto r = getLocalBounds().removeFromBottom (36);
    g.setColour (background);
    g.fillRect (r);
    g.setColour (shownMessage.isEmpty() ? dim : text);
    g.setFont (font (14));
    g.drawText (tr (u8"마지막 수신: ", u8"Last received: ") + (shownMessage.isEmpty() ? tr (u8"없음", u8"None") : shownMessage), r.reduced (18, 0), juce::Justification::centredLeft);
}

void MidiPanel::resized()
{
    const auto position = viewport.getViewPosition();
    viewport.setBounds (getLocalBounds().withTrimmedBottom (36).withTrimmedLeft (18));
    rebuild();
    viewport.setViewPosition (position);
}
