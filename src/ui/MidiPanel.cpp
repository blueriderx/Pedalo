#include "MidiPanel.h"

using namespace style;

/** "what it does | switch | learn | clear" */
struct MidiPanel::Row : juce::Component
{
    Row (MidiPanel& p, juce::String n, MidiTrigger t, MidiController::Target target) : name (std::move (n)), trigger (t)
    {
        auto& m = p.midi;
        listening = m.learning() == target;
        learn.setButtonText (listening ? u8"취소" : u8"지정");
        learn.setToggleState (listening, juce::dontSendNotification);
        learn.setTitle (name + juce::String (u8" 풋스위치 지정"));
        learn.onClick = [&m, target, active = listening] { active ? m.cancelLearn() : m.learn (target); };
        clear.setEnabled ((bool) trigger);
        clear.setTitle (name + juce::String (u8" 지정 해제"));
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
        g.drawFittedText (listening ? juce::String (u8"풋스위치를 밟으세요…") : trigger ? trigger.describe() : juce::String (u8"없음"), r.removeFromRight (170), juce::Justification::centredLeft, 1);
        g.setColour (text);
        g.drawFittedText (name, r, juce::Justification::centredLeft, 1);
    }

    const juce::String name;
    const MidiTrigger trigger;
    bool listening = false;
    juce::TextButton learn, clear { juce::String (u8"해제") };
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

    heading (u8"MIDI 입력");
    const auto devices = midi.getDevices();
    if (devices.empty())
        note (u8"연결된 MIDI 장치가 없습니다. 연결하면 여기에 바로 나타납니다.", 24);
    for (auto& d : devices)
        toggle (d.info.name + (! d.present ? juce::String (u8"  (연결 끊김)") : d.wanted && ! d.connected ? juce::String (u8"  (열 수 없음: 다른 앱이 사용 중일 수 있습니다)") : juce::String()),
                d.wanted, [this, info = d.info] (bool on) { midi.setDeviceWanted (info, on); });
    if (! devices.empty() && std::none_of (devices.begin(), devices.end(), [] (auto& d) { return d.connected; }))
    {
        note (u8"풋스위치가 연결된 입력을 켜세요. 켜기 전에는 신호를 받지 않습니다.", 24);
        items.getLast()->setColour (juce::Label::textColourId, accent);
    }

    heading (u8"모든 프리셋 공통");
    static const char8_t* const names[] { u8"다음 프리셋", u8"이전 프리셋", u8"튜너", u8"음소거" };
    for (int a = 0; a < MidiController::numActions; ++a)
        place (new Row (*this, names[a], midi.getTrigger ((MidiController::Action) a), { false, a }), 36);

    heading (u8"블록 켜기/끄기");
    note (u8"지정은 프리셋과 함께 저장됩니다. 지정한 뒤 프리셋을 저장하세요.", 24);
    int index = 0;
    for (auto& b : session.blocks())
        place (new Row (*this, juce::String (++index) + ". " + b->displayName() + (b->file != juce::File() ? " - " + b->file.getFileNameWithoutExtension() : juce::String()),
                        b->midi, { true, b->uid }), 36);

    heading (u8"옵션");
    toggle (u8"프로그램 체인지(PC)로 프리셋 선택: PC 0이 1번 프리셋", midi.programSelectsPreset, [this] (bool on) { midi.programSelectsPreset = on; midi.optionsChanged(); });
    toggle (u8"래치 스위치: 밟을 때마다 켜짐(127)과 꺼짐(0)을 번갈아 보냄", midi.latching, [this] (bool on) { midi.latching = on; midi.optionsChanged(); });
    note (u8"두 번 밟아야 한 번 반응하면 래치 스위치 옵션을 켜세요.", 24);

    content.setSize (width, y + 8);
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
    g.drawText (juce::String (u8"마지막 수신: ") + (shownMessage.isEmpty() ? juce::String (u8"없음") : shownMessage), r.reduced (18, 0), juce::Justification::centredLeft);
}

void MidiPanel::resized()
{
    const auto position = viewport.getViewPosition();
    viewport.setBounds (getLocalBounds().withTrimmedBottom (36).withTrimmedLeft (18));
    rebuild();
    viewport.setViewPosition (position);
}
