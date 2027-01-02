#include "ToolsPanel.h"
#include "PracticeParts.h"

using namespace style;
using namespace parts;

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
    if (small)
    {
        // The note to the left, and how far off it is beside it
        auto r = getLocalBounds().toFloat();
        const auto inTune = active && std::abs (shownCents) < 3.0f;
        g.setColour (background);
        g.fillRoundedRectangle (r, 6);
        r.reduce (8, 4);
        g.setColour (active ? (inTune ? good : text) : dim);
        g.setFont (font (30, true));
        g.drawFittedText (active ? note.name : juce::String (u8"–"), r.removeFromLeft (58).toNearestInt(), juce::Justification::centred, 1, 0.7f);
        r.removeFromLeft (8);
        g.setFont (font (12.5f));
        g.setColour (dim);
        g.drawText (active ? (shownCents >= 0 ? "+" : "") + juce::String (shownCents, 1) + " cents" : tr (u8"한 줄씩 울리세요", u8"Play one string"), r.removeFromBottom (18), juce::Justification::centred);
        const auto x = [r] (float cents) { return r.getCentreX() + r.getWidth() * cents / 108.0f; };
        for (int c = -50; c <= 50; c += 10)
        {
            g.setColour (c == 0 ? text : outline);
            g.fillRect (juce::Rectangle<float> (c == 0 ? 2.0f : 1.0f, c == 0 ? 20.0f : 11.0f).withCentre ({ x ((float) c), r.getCentreY() }));
        }
        if (active)
        {
            g.setColour (inTune ? good : accent);
            g.fillRoundedRectangle (juce::Rectangle<float> (5, 24).withCentre ({ x (juce::jlimit (-50.0f, 50.0f, shownCents)), r.getCentreY() }), 2.5f);
        }
        return;
    }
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
    g.drawText (active ? (shownCents >= 0 ? "+" : "") + juce::String (shownCents, 1) + " cents" : tr (u8"한 줄씩 울려 주세요. 튜너를 켠 동안 출력은 꺼집니다.", u8"Play one string at a time. The output is off while the tuner is on."),
                r.removeFromTop (40), juce::Justification::centred);
}

//==============================================================================
struct SideTools::Parts
{
    explicit Parts (PracticeHost& h) : host (h), rhythm (h.practice.rhythm), bpm (h.session.engine.bpm) {}

    PracticeHost& host;
    Rhythm& rhythm;
    std::atomic<float>& bpm;
    Note tunerName { 15.0f, text, true }, rhythmName { 15.0f, text, true };
    IconButton largeTuner { Glyph::expand }, largeRhythm { Glyph::expand }, start { Glyph::play };
    PatternBox patterns { rhythm };
    TapButton tap { bpm };
    SliderRow tempo { 30, 300, 1, {} }, level { -60, 12, 0.1, " dB", -12 };
    int split = 0; // the line between the two
};

SideTools::SideTools (PracticeHost& h) : parts (std::make_unique<Parts> (h))
{
    auto& p = *parts;
    p.tunerName.setText (tr (u8"튜너", u8"Tuner"));
    p.rhythmName.setText (tr (u8"리듬", u8"Rhythm"));
    for (auto* n : { &p.tunerName, &p.rhythmName })
        n->justification = juce::Justification::centredLeft;
    p.largeTuner.set (Glyph::expand, tr (u8"튜너 크게 보기 (출력이 꺼집니다)", u8"Large tuner (turns the output off)"));
    p.largeRhythm.set (Glyph::expand, tr (u8"리듬을 큰 창으로", u8"Rhythm in a large window"));
    p.largeTuner.onClick = [this] { if (onLargeTuner != nullptr) onLargeTuner(); };
    p.largeRhythm.onClick = [this] { if (onLargeRhythm != nullptr) onLargeRhythm(); };
    p.start.onClick = [&p] { p.rhythm.isRunning() ? p.rhythm.stop() : p.host.startRhythm(); };
    p.tempo.setCaption ("BPM");
    p.tempo.slider.onValueChange = [&p] { p.bpm = (float) p.tempo.slider.getValue(); };
    p.level.setCaption (tr (u8"볼륨", u8"Level"));
    setLevel (p.level, p.rhythm.gainDb);
    for (auto* c : std::initializer_list<juce::Component*> { &p.tunerName, &p.largeTuner, &tuner, &p.rhythmName, &p.largeRhythm, &p.start, &p.patterns, &p.tap, &p.tempo, &p.level })
        addAndMakeVisible (c);
    refresh();
}

SideTools::~SideTools() = default;

void SideTools::refresh()
{
    auto& p = *parts;
    const auto running = p.rhythm.isRunning();
    p.start.set (running ? Glyph::stop : Glyph::play, running ? tr (u8"리듬 정지", u8"Stop the rhythm") : tr (u8"리듬 시작", u8"Start the rhythm"));
    p.start.setToggleState (running, juce::dontSendNotification);
    p.patterns.refresh();
    follow (p.tempo.slider, p.bpm.load());
    follow (p.level.slider, p.rhythm.gainDb.load());
}

void SideTools::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    g.setColour (panel.withAlpha (0.92f));
    g.fillRoundedRectangle (r, 8);
    g.setColour (outline.withAlpha (0.7f));
    g.drawRoundedRectangle (r.reduced (0.5f), 8, 1);
    g.fillRect (juce::Rectangle<int> (10, parts->split, getWidth() - 20, 1));
}

void SideTools::resized()
{
    auto& p = *parts;
    auto r = getLocalBounds().reduced (10, 8);
    auto row = r.removeFromTop (28);
    p.largeTuner.setBounds (row.removeFromRight (30));
    p.tunerName.setBounds (row);
    r.removeFromTop (6);
    tuner.setBounds (r.removeFromTop (62));
    p.split = r.getY() + 10;
    r.removeFromTop (20);
    row = r.removeFromTop (28);
    p.largeRhythm.setBounds (row.removeFromRight (30));
    row.removeFromRight (6);
    p.start.setBounds (row.removeFromRight (40));
    p.rhythmName.setBounds (row);
    r.removeFromTop (8);
    p.patterns.setBounds (r.removeFromTop (32));
    r.removeFromTop (6);
    row = r.removeFromTop (32);
    p.tap.setBounds (row.removeFromRight (46));
    row.removeFromRight (4);
    p.tempo.slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 38, 24);
    p.tempo.setBounds (row);
    r.removeFromTop (4);
    p.level.slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 62, 24);
    p.level.setBounds (r.removeFromTop (32));
}

//==============================================================================
struct SongStrip::Parts
{
    explicit Parts (PracticeHost& h) : player (h.practice.player), transport (h), wave (player) {}

    Player& player;
    Note name { 14.0f, text, true }, time { 13.0f };
    Transport transport;
    Wave wave;
    juce::TextButton open;
    IconButton large { Glyph::expand };
    SliderRow speed { 25, 150, 1, " %" }, key { -12, 12, 1, {} };
};

SongStrip::SongStrip (PracticeHost& h) : host (h), parts (std::make_unique<Parts> (h))
{
    auto& p = *parts;
    p.open.setButtonText (tr (u8"열기…", u8"Open…"));
    p.open.setTooltip (tr (u8"백킹트랙 열기", u8"Open a backing track"));
    p.open.onClick = [this] { host.openSongs(); };
    p.wave.onEmptyClick = [this] { host.openSongs(); };
    p.large.set (Glyph::expand, tr (u8"백킹트랙 크게 보기", u8"Large backing track"));
    p.large.onClick = [this] { if (onLarge != nullptr) onLarge(); };
    p.speed.setCaption (tr (u8"빠르기", u8"Speed"));
    p.speed.slider.setDoubleClickReturnValue (true, 100);
    p.speed.slider.onValueChange = [&p] { p.player.speed = (float) p.speed.slider.getValue() / 100; };
    p.key.setCaption (tr (u8"키", u8"Key"));
    p.key.slider.textFromValueFunction = [] (double v) { return (v > 0 ? "+" : "") + juce::String (juce::roundToInt (v)); };
    p.key.slider.setDoubleClickReturnValue (true, 0);
    p.key.slider.onValueChange = [&p] { p.player.semitones = (float) p.key.slider.getValue(); };
    p.key.slider.updateText();
    for (auto* c : std::initializer_list<juce::Component*> { &p.name, &p.time, &p.transport.rewind, &p.transport.play, &p.transport.record, &p.wave, &p.open, &p.large, &p.speed, &p.key })
        addAndMakeVisible (c);
    for (auto* row : { &p.speed, &p.key })
        row->slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 50, 24);
    refresh();
}

SongStrip::~SongStrip() = default;

void SongStrip::refresh()
{
    auto& p = *parts;
    const auto recording = host.practice.recorder.isRecording();
    p.transport.refresh();
    p.wave.refresh();
    p.name.setText (p.player.laneReamped() >= 0 ? tr (u8"리앰프: 기타 ", u8"Re-amp: guitar ") + juce::String (p.player.laneReamped() + 1) : p.player.isLoading() ? tr (u8"여는 중…", u8"Opening…") : p.player.numTracks() == 1 ? p.player.tracks[0].name
                    : p.player.isLoaded() ? tr (u8"트랙 %1개", u8"%1 tracks").replace ("%1", juce::String (p.player.numTracks())) : tr (u8"백킹트랙", u8"Backing track"));
    const auto counted = host.countedBeat (Practice::recorderTake | Practice::songLoop);
    p.time.setInk (recording ? danger : dim);
    p.time.setText (counted.isNotEmpty() ? tr (u8"카운트인 ", u8"Count-in ") + counted : (recording ? tr (u8"녹음 중 ", u8"Recording ") : juce::String()) + clock (p.player.position()) + " / " + clock (p.player.totalLength())
                    + (recording || ! p.player.isLoaded() || p.player.isAnalysing() ? juce::String() : "   " + p.player.analysis().heard (p.player.speed, p.player.semitones)));
    p.open.setEnabled (! recording);
    p.speed.slider.setEnabled (! recording);
    follow (p.speed.slider, p.player.speed.load() * 100);
    follow (p.key.slider, p.player.semitones.load());
}

void SongStrip::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    g.setColour (panel.withAlpha (0.92f));
    g.fillRoundedRectangle (r, 8);
    g.setColour (outline.withAlpha (0.7f));
    g.drawRoundedRectangle (r.reduced (0.5f), 8, 1);
}

void SongStrip::resized()
{
    auto& p = *parts;
    auto r = getLocalBounds().reduced (10, 8);
    auto left = r.removeFromLeft (SideTools::width - 20);
    auto row = left.removeFromTop (34);
    p.time.setBounds (row.removeFromBottom (17));
    p.name.setBounds (row);
    row = left.removeFromBottom (34);
    for (auto* b : { &p.transport.rewind, &p.transport.play, &p.transport.record })
    {
        b->setBounds (row.removeFromLeft (40));
        row.removeFromLeft (4);
    }
    p.open.setBounds (row);
    r.removeFromLeft (12);
    p.large.setBounds (r.removeFromRight (30).removeFromTop (28));
    r.removeFromRight (8);
    auto right = r.removeFromRight (juce::jmin (220, r.getWidth() / 2));
    p.speed.setBounds (right.removeFromTop (right.getHeight() / 2));
    p.key.setBounds (right);
    r.removeFromRight (10);
    p.wave.setBounds (r);
}

bool SongStrip::isInterestedInFileDrag (const juce::StringArray& files)
{
    return std::any_of (files.begin(), files.end(), [] (auto& f) { return PracticePanel::isSong (juce::File (f)); });
}

void SongStrip::filesDropped (const juce::StringArray& paths, int, int)
{
    juce::Array<juce::File> songs;
    for (auto& f : paths)
        if (PracticePanel::isSong (juce::File (f)))
            songs.add (juce::File (f));
    host.load (songs);
}
