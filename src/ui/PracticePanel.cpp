#include "PracticePanel.h"
#include "BlockCard.h"
#include "PracticeParts.h"

using namespace style;
using namespace parts;

//==============================================================================
PracticeHost::PracticeHost (Session& s, const juce::File& data)
    : session (s), practice (s.engine.practice)
   #if PEDALO_SEPARATION
    , separator (data)
   #endif
{
   #if PEDALO_SEPARATION
    separator.onDownloaded = [this] (juce::String error)
    {
        if (error.isNotEmpty())
            say (error, true);
        else if (separator.hasModel())
            split (false);
    };
    separator.onFinished = [this] (juce::Array<juce::File> stems, juce::String error)
    {
        if (error.isNotEmpty())
            say (error, true);
        else if (! stems.isEmpty())
        {
            const auto guitar = std::find_if (Separator::stemNames.begin(), Separator::stemNames.end(), [] (auto* n) { return juce::String (n) == "Guitar"; });
            load (stems, (int) (guitar - Separator::stemNames.begin()));
            say (tr (u8"트랙을 나눴습니다. 기타는 꺼 두었습니다.", u8"Split into tracks. The guitar is muted."), false);
        }
    };
   #else
    juce::ignoreUnused (data);
   #endif
}

bool PracticeHost::startRecording()
{
    auto& e = session.engine;
    juce::String error;
    if (! e.isRunning())
        error = tr (u8"오디오 장치가 꺼져 있어 녹음할 수 없습니다. ‘오디오 설정’에서 장치를 고르세요.", u8"Can't record: no audio device is running. Choose one in ‘Audio settings’.");
    else if (practice.player.isLoading())
        error = tr (u8"곡을 여는 중입니다. 잠시 뒤에 녹음하세요.", u8"The song is still opening. Record in a moment.");
    else
    {
        const auto chain = session.chainLatencySamples();
        takeLane = armedGuitar;
        takeSpeed = practice.player.pace();
        livePeaks.clear();
        practice.takeStart = practice.player.position();
        practice.player.beginTake (takeLane);
        if (practice.recorder.start (newTake(), e.deviceLatencySamples + chain, chain, error))
        {
            lastTake = practice.recorder.folder();
            mixReady = false;
            if (e.muted) // also how the app starts, so easily overlooked
                say (tr (u8"음소거가 켜져 있어 Guitar.wav에는 소리가 없습니다. 기타를 녹음하려면 음소거를 끄세요.", u8"Mute is on, so Guitar.wav will be silent. Turn it off to record the guitar."), true);
            else
                say ({}, false);
            return true;
        }
        practice.player.endTake();
    }
    say (error, true);
    return false;
}

void PracticeHost::stopRecording (std::function<void()> then)
{
    if (! practice.recorder.isRecording())
    {
        if (then)
            then();
        return;
    }
    stopping = true;
    practice.player.endTake();
    practice.recorder.stop ([this, weak = std::weak_ptr<bool> (alive), then, lane = takeLane, speed = takeSpeed] (juce::String error)
    {
        if (! weak.expired())
        {
            stopping = false;
            mixReady = lastTake.getChildFile ("Mix.wav").existsAsFile();
            say (error.isNotEmpty() ? error : tr (u8"녹음을 저장했습니다: ", u8"Recording saved: ") + lastTake.getFileName(), error.isNotEmpty());
            if (then == nullptr) // else the app is closing
            {
                const auto start = practice.takeStart.load();
                practice.player.seek (start); // the next press of Play lets it be heard
                practice.player.loadTake (lane, lastTake.getChildFile ("Guitar.wav"), start, speed, [this, weak] (juce::String problem)
                {
                    if (! weak.expired() && problem.isNotEmpty())
                        say (problem, true);
                });
            }
        }
        if (then)
            then();
    });
}

void PracticeHost::togglePlay()
{
    auto& p = practice.player;
    if (practice.recorder.isRecording())
        stopRecording();
    else if (p.isPlaying())
        p.pause();
    else if (p.totalLength() > 0)
        p.play();
    else
        say (tr (u8"불러온 백킹트랙이 없습니다.", u8"No backing track is loaded."), false);
}

void PracticeHost::stopPlaying()
{
    if (practice.recorder.isRecording())
        return stopRecording();
    practice.player.pause();
    practice.player.seek (0);
}

void PracticeHost::unload()
{
    if (! practice.recorder.isRecording())
        practice.player.unload();
}

void PracticeHost::openSongs()
{
    if (practice.recorder.isRecording())
        return;
    chooser = std::make_unique<juce::FileChooser> (tr (u8"백킹트랙 열기 (트랙 1~6개)", u8"Open a backing track (one to six tracks)"),
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.m4a;*.caf");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this] (const juce::FileChooser& fc)
                          {
                              juce::Array<juce::File> files;
                             #if JUCE_ANDROID
                              for (auto& url : fc.getURLResults())
                                  if (const auto f = importCopy (url); f != juce::File())
                                      files.add (f);
                             #else
                              files = fc.getResults();
                             #endif
                              if (! files.isEmpty())
                                  load (files);
                          });
}

void PracticeHost::exportTo (const juce::String& name, std::function<void (const juce::File&, std::function<void (juce::String)>)> how)
{
    const auto write = [this, how] (const juce::File& f)
    {
        how (f, [this, weak = std::weak_ptr<bool> (alive), f] (juce::String error)
        {
            if (! weak.expired())
                say (error.isNotEmpty() ? error : tr (u8"내보냈습니다: ", u8"Exported: ") + f.getFullPathName(), error.isNotEmpty());
        });
    };
   #if JUCE_IOS || JUCE_ANDROID
    // Next to the recordings, where the Files app finds it
    const auto f = Recorder::newTakeFolder().getParentDirectory().getChildFile (name);
    f.getParentDirectory().createDirectory();
    write (f);
   #else
    chooser = std::make_unique<juce::FileChooser> (tr (u8"믹스 내보내기", u8"Export mix"), juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile (name), "*.wav");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [write] (const juce::FileChooser& fc) { if (fc.getResult() != juce::File()) write (fc.getResult().withFileExtension ("wav")); });
   #endif
}

void PracticeHost::load (const juce::Array<juce::File>& files, int muted)
{
    if (practice.recorder.isRecording()) // it would pull the song from under the take
    {
        waiting = files;
        waitingMuted = muted;
        return;
    }
    // The player calls again after each reload (a new sample rate); the mute is only for the first time.
    practice.player.load (files, [this, weak = std::weak_ptr<bool> (alive), muted, first = std::make_shared<bool> (true)] (juce::String error)
    {
        if (weak.expired())
            return;
        if (error.isNotEmpty())
            say (error, true);
        else if (std::exchange (*first, false) && juce::isPositiveAndBelow (muted, Player::maxTracks))
            practice.player.tracks[(size_t) muted].muted = true;
    });
}

void PracticeHost::poll()
{
    if (practice.recorder.isRecording())
    {
        livePeaks.push_back (practice.recorder.takePeak());
        if (! stopping && (practice.recorder.failed() || practice.recorder.interrupted()))
            stopRecording();
    }
    else if (! stopping && ! waiting.isEmpty())
        load (std::exchange (waiting, {}), waitingMuted);
}

void PracticeHost::say (const juce::String& text, bool isError)
{
    message = text;
    messageIsError = isError;
    if (notify != nullptr && text.isNotEmpty())
        notify (text);
}

#if PEDALO_SEPARATION
void PracticeHost::split (bool download)
{
    if (practice.player.numTracks() == 1)
        songToSplit = practice.player.files()[0];
    if (songToSplit == juce::File())
        return;
    if (separator.hasModel())
        separator.separate (songToSplit);
    else if (download)
        separator.downloadModel();
}
#endif

//==============================================================================
namespace
{
const Pattern* original (const Pattern& p)
{
    for (auto& b : Rhythm::builtIn())
        if (b.id == p.id)
            return &b;
    return nullptr;
}

bool edited (const Pattern& p)
{
    const auto* o = original (p);
    return o != nullptr && (o->hits != p.hits || o->steps != p.steps);
}

juce::String drumName (Drum d)
{
    switch (d)
    {
        case Drum::kick:      return tr (u8"킥", u8"Kick");
        case Drum::snare:     return tr (u8"스네어", u8"Snare");
        case Drum::closedHat: return tr (u8"하이햇", u8"Hi-hat");
        case Drum::openHat:   return tr (u8"오픈 햇", u8"Open hat");
        case Drum::ride:      return tr (u8"라이드", u8"Ride");
        case Drum::tom:       return tr (u8"탐", u8"Tom");
        case Drum::crash:     return tr (u8"크래시", u8"Crash");
        case Drum::click:
        case Drum::numDrums:  break;
    }
    return tr (u8"클릭", u8"Click");
}

/** The hits of the pattern: a press steps a cell through none, soft, normal and accent. */
struct Grid : juce::Component
{
    static constexpr int cell = 36;
    explicit Grid (Rhythm& r) : rhythm (r) { update(); }

    void update()
    {
        const auto p = rhythm.pattern();
        rows.clear();
        if (p.id.startsWith ("click")) // a metronome
            rows.push_back (Drum::click);
        else
            for (int d = 0; d < (int) Drum::click; ++d)
                rows.push_back ((Drum) d);
        steps = p.steps;
        perBeat = p.stepsPerBeat;
        setSize (steps * cell, (int) rows.size() * cell);
        repaint();
    }
    void paint (juce::Graphics& g) override
    {
        const auto p = rhythm.pattern();
        for (int s = 0; s < steps; ++s)
        {
            const auto column = juce::Rectangle<int> (s * cell, 0, cell, getHeight());
            g.setColour (s == playing ? accent.withAlpha (0.3f) : (s / juce::jmax (1, perBeat)) % 2 == 0 ? raised : raised.darker (0.35f));
            g.fillRect (column);
            for (size_t row = 0; row < rows.size(); ++row)
            {
                const auto v = p.hits[(size_t) rows[row]][(size_t) s];
                const auto r = column.withHeight (cell).withY ((int) row * cell).toFloat().reduced (4);
                g.setColour (v == 0 ? background : accent.withAlpha (v == 1 ? 0.35f : v == 2 ? 0.65f : 1.0f));
                g.fillRoundedRectangle (r, 4);
            }
        }
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mouseWasDraggedSinceMouseDown()) // scrolled, on a phone
            return;
        const auto s = e.x / cell;
        const auto row = (size_t) (e.y / cell);
        if (! juce::isPositiveAndBelow (s, steps) || row >= rows.size())
            return;
        const auto p = rhythm.pattern();
        rhythm.setHit (rows[row], s, (p.hits[(size_t) rows[row]][(size_t) s] + 1) % 4);
        repaint();
    }

    Rhythm& rhythm;
    std::vector<Drum> rows;
    int steps = 4, perBeat = 1, playing = -1;
};

struct GridNames : juce::Component
{
    explicit GridNames (Grid& g) : grid (g) { setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics& g) override
    {
        g.setColour (dim);
        g.setFont (font (13));
        for (size_t row = 0; row < grid.rows.size(); ++row)
            g.drawText (drumName (grid.rows[row]), 0, (int) row * Grid::cell, getWidth() - 6, Grid::cell, juce::Justification::centredLeft);
    }
    Grid& grid;
};

}

namespace
{
using Page = PracticePanel::Page;

struct RhythmPage : Page
{
    explicit RhythmPage (PracticeHost& h) : Page (h), rhythm (h.practice.rhythm), bpm (h.session.engine.bpm), grid (rhythm)
    {
        start.onClick = [this] { rhythm.isRunning() ? rhythm.stop() : host.startRhythm(); };
        for (int bars = 0; bars <= 2; ++bars)
            countIn.addItem (bars == 0 ? tr (u8"카운트인 없음", u8"No count-in") : bars == 1 ? tr (u8"카운트인 1마디", u8"Count-in: 1 bar") : tr (u8"카운트인 2마디", u8"Count-in: 2 bars"), bars + 1);
        countIn.setSelectedId (host.countInBars + 1, juce::dontSendNotification);
        countIn.setTitle (tr (u8"카운트인", u8"Count-in"));
        countIn.onChange = [this] { host.countInBars = countIn.getSelectedId() - 1; };

        patterns.onPattern = [this]
        {
            grid.update();
            if (relayout)
                relayout();
        };
        reset.setButtonText (tr (u8"되돌리기", u8"Reset"));
        reset.setTooltip (tr (u8"고친 칸을 처음 패턴대로", u8"Undo the edits to this pattern"));
        reset.onClick = [this]
        {
            if (const auto* o = original (rhythm.pattern()))
                rhythm.setPattern (*o);
            grid.update();
        };

        tempo.setCaption (tr (u8"빠르기", u8"Tempo"));
        tempo.slider.setValue (bpm.load(), juce::dontSendNotification);
        tempo.slider.onValueChange = [this] { bpm = (float) tempo.slider.getValue(); };

        level.setCaption (tr (u8"볼륨", u8"Level"));
        setLevel (level, rhythm.gainDb);

        heading.setText (tr (u8"빠르기 연습", u8"Speed trainer"));
        const auto t = rhythm.trainer();
        trainerOn.setButtonText (tr (u8"마디마다 빠르기 올리기", u8"Speed up every few bars"));
        trainerOn.setToggleState (t.on, juce::dontSendNotification);
        trainerOn.setColour (juce::ToggleButton::tickColourId, accent);
        add.setCaption (tr (u8"올릴 만큼", u8"Add"));
        every.setCaption (tr (u8"마디마다", u8"Every"));
        target.setCaption (tr (u8"목표", u8"Target"));
        add.slider.setValue (t.addBpm, juce::dontSendNotification);
        every.slider.setValue (t.everyBars, juce::dontSendNotification);
        target.slider.setValue (t.targetBpm, juce::dontSendNotification);
        for (auto* c : { &add.slider, &every.slider, &target.slider })
            c->onValueChange = [this] { applyTrainer(); };
        trainerOn.onClick = [this] { applyTrainer(); };

        gridView.setViewedComponent (&grid, false);
        gridView.setScrollBarsShown (false, true);
        gridView.setScrollBarThickness (8);
        show (start, countIn, patterns, reset, tempo, tap, names, gridView, level, heading, trainerOn, add, every, target);
    }

    void applyTrainer() { rhythm.setTrainer (trainerOn.getToggleState(), (float) add.slider.getValue(), (int) every.slider.getValue(), (float) target.slider.getValue()); }

    int layout (int width) override
    {
        Cursor c (width, 760);
        auto row = c.take (40);
        start.setBounds (row.removeFromLeft (120));
        row.removeFromLeft (8);
        countIn.setBounds (row);
        row = c.take (40);
        reset.setBounds (row.removeFromRight (104));
        row.removeFromRight (8);
        patterns.setBounds (row);
        row = c.take (40);
        tap.setBounds (row.removeFromRight (80));
        row.removeFromRight (8);
        tempo.setBounds (row);
        const auto labels = 76;
        row = c.take (grid.getHeight() + (grid.getWidth() > c.w - labels ? 10 : 0), 12);
        names.setBounds (row.removeFromLeft (labels));
        gridView.setBounds (row);
        level.setBounds (c.take (40, 18));
        heading.setBounds (c.take (22, 4));
        trainerOn.setBounds (c.take (34, 4));
        for (auto* r : { &add, &every, &target })
            r->setBounds (c.take (40));
        return c.y + 6;
    }

    void refresh() override
    {
        start.setButtonText (rhythm.isRunning() ? tr (u8"정지", u8"Stop") : tr (u8"시작", u8"Start"));
        start.setToggleState (rhythm.isRunning(), juce::dontSendNotification);
        follow (tempo.slider, bpm.load()); // the trainer, or the other tempo knobs
        follow (level.slider, rhythm.gainDb.load());
        if (patterns.refresh())
            patterns.onPattern();
        reset.setEnabled (edited (rhythm.pattern()));
        if (rhythm.currentStep() != grid.playing)
        {
            grid.playing = rhythm.currentStep();
            grid.repaint();
        }
    }

    Rhythm& rhythm;
    std::atomic<float>& bpm;
    juce::TextButton start, reset;
    TapButton tap { bpm };
    juce::ComboBox countIn;
    PatternBox patterns { rhythm };
    SliderRow tempo { 30, 300, 1, " BPM" }, level { -60, 12, 0.1, " dB", -12 };
    SliderRow add { 1, 20, 1, " BPM" }, every { 1, 16, 1, tr (u8"마디", u8" bars") }, target { 30, 300, 1, " BPM" };
    Note heading { 15.0f, text, true };
    juce::ToggleButton trainerOn;
    Grid grid;
    GridNames names { grid };
    juce::Viewport gridView;
};

struct TrackRow : juce::Component
{
    TrackRow (Track& t) : track (t)
    {
        name.justification = juce::Justification::centredLeft;
        name.setText (t.name);
        level.setRange (-60, 12, 0.1);
        level.setSkewFactorFromMidPoint (-12);
        level.setTextValueSuffix (" dB");
        level.setNumDecimalPlacesToDisplay (1);
        level.setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 26);
        level.setColour (juce::Slider::thumbColourId, accent);
        level.setColour (juce::Slider::trackColourId, accent.withAlpha (0.55f));
        level.setColour (juce::Slider::backgroundColourId, raised);
        level.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        level.setViewportIgnoreDragFlag (true);
        level.setValue (t.gainDb.load(), juce::dontSendNotification);
        level.setDoubleClickReturnValue (true, 0);
        level.onValueChange = [this] { track.gainDb = (float) level.getValue(); };
        level.setTitle (tr (u8"%1 볼륨", u8"Level of %1").replace ("%1", t.name));
        mute.setButtonText ("M");
        solo.setButtonText ("S");
        mute.setColour (juce::TextButton::buttonOnColourId, danger);
        mute.setTitle (tr (u8"%1 음소거", u8"Mute %1").replace ("%1", t.name));
        solo.setTitle (tr (u8"%1만 듣기", u8"Solo %1").replace ("%1", t.name));
        mute.setTooltip (mute.getTitle());
        solo.setTooltip (solo.getTitle());
        mute.onClick = [this] { track.muted = ! track.muted; refresh(); };
        solo.onClick = [this] { track.soloed = ! track.soloed; refresh(); };
        for (auto* c : std::initializer_list<juce::Component*> { &name, &level, &mute, &solo })
            addAndMakeVisible (c);
        refresh();
    }
    void refresh()
    {
        mute.setToggleState (track.muted, juce::dontSendNotification);
        solo.setToggleState (track.soloed, juce::dontSendNotification);
    }
    void resized() override
    {
        auto r = getLocalBounds();
        solo.setBounds (r.removeFromRight (40));
        r.removeFromRight (6);
        mute.setBounds (r.removeFromRight (40));
        r.removeFromRight (8);
        name.setBounds (r.removeFromLeft (juce::jmin (120, r.getWidth() / 3)));
        level.setBounds (r);
    }

    Track& track;
    Note name { 14.0f, text };
    juce::Slider level { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::TextButton mute, solo;
};

struct BackingPage : Page
{
    explicit BackingPage (PracticeHost& h) : Page (h), player (h.practice.player), wave (player)
    {
        open.setButtonText (tr (u8"파일 열기…", u8"Open files…"));
        open.onClick = [this] { host.openSongs(); };
        unload.setButtonText (tr (u8"비우기", u8"Unload"));
        unload.onClick = [this] { host.unload(); };
        play.onClick = [this] { host.togglePlay(); };
        wave.onEmptyClick = [this] { host.openSongs(); };
        setA.setButtonText (tr (u8"A 지점", u8"Set A"));
        setB.setButtonText (tr (u8"B 지점", u8"Set B"));
        clearLoop.setButtonText (tr (u8"반복 해제", u8"Clear loop"));
        setA.setTooltip (tr (u8"지금 위치에서 반복 시작", u8"The loop starts here"));
        setB.setTooltip (tr (u8"지금 위치에서 반복 끝", u8"The loop ends here"));
        setA.onClick = [this]
        {
            const auto a = player.position();
            if (player.hasLoop() && player.loopEndSeconds() > a)
                player.setLoop (a, player.loopEndSeconds());
            else
                wave.pendingA = a;
        };
        setB.onClick = [this]
        {
            const auto b = player.position();
            const auto a = player.hasLoop() ? player.loopStartSeconds() : juce::jmax (0.0, wave.pendingA);
            if (b > a)
            {
                player.setLoop (a, b);
                wave.pendingA = -1;
            }
        };
        clearLoop.onClick = [this] { player.clearLoop(); wave.pendingA = -1; };

        speed.setCaption (tr (u8"빠르기", u8"Speed"));
        speed.slider.setValue (player.speed.load() * 100, juce::dontSendNotification);
        speed.slider.setDoubleClickReturnValue (true, 100);
        speed.slider.onValueChange = [this] { player.speed = (float) speed.slider.getValue() / 100; };
        key.setCaption (tr (u8"키", u8"Key"));
        key.slider.textFromValueFunction = [] (double v) { return (v > 0 ? "+" : "") + juce::String (juce::roundToInt (v)) + tr (u8" 반음", u8" st"); };
        key.slider.valueFromTextFunction = [] (const juce::String& t) { return (double) t.retainCharacters ("+-0123456789").getIntValue(); };
        key.slider.setValue (player.semitones.load(), juce::dontSendNotification);
        key.slider.setDoubleClickReturnValue (true, 0);
        key.slider.onValueChange = [this] { player.semitones = (float) key.slider.getValue(); };
        key.slider.updateText();
        time.justification = juce::Justification::centredLeft;
        level.setCaption (tr (u8"볼륨", u8"Level"));
        setLevel (level, player.gainDb);

        exportMix.setButtonText (tr (u8"믹스 내보내기…", u8"Export mix…"));
        exportMix.setTooltip (tr (u8"지금의 볼륨과 음소거로, 원래 빠르기와 키로 WAV 한 파일", u8"One WAV at the original speed and key, with the levels and mutes as they are now"));
        exportMix.onClick = [this]
        {
            host.exportTo (player.files()[0].getFileNameWithoutExtension() + " mix.wav", [&p = player] (const juce::File& f, std::function<void (juce::String)> done) { p.exportMix (f, std::move (done)); });
        };
        useTempo.setButtonText (tr (u8"템포 쓰기 ▾", u8"Use tempo ▾"));
        useTempo.setTooltip (tr (u8"리듬과 딜레이를 곡의 템포에 맞추거나, 템포를 절반이나 두 배로 셉니다", u8"Sets rhythm and delays to the song's tempo, or counts it at half or double"));
        useTempo.onClick = [this]
        {
            const auto bpm = player.analysis().bpm;
            const auto now = juce::jlimit (30.0, 300.0, bpm * player.speed);
            const auto text = [] (double b) { return SongAnalysis::tempoText (b) + " BPM"; };
            juce::PopupMenu m;
            m.addItem (tr (u8"리듬과 딜레이를 %1으로", u8"Rhythm and delays to %1").replace ("%1", text (now)), [&e = host.session.engine, now] { e.bpm = (float) now; });
            m.addSeparator();
            m.addItem (tr (u8"절반으로 세기 (%1)", u8"Count at half (%1)").replace ("%1", text (bpm / 2)), bpm >= 60, false, [&p = player] { p.countBeats (0.5); });
            m.addItem (tr (u8"두 배로 세기 (%1)", u8"Count at double (%1)").replace ("%1", text (bpm * 2)), bpm <= 150, false, [&p = player] { p.countBeats (2); });
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (useTempo).withDeletionCheck (*this));
        };
        show (open, unload, info, found, useTempo, play, time, wave, setA, setB, clearLoop, speed, key, level, exportMix);

       #if PEDALO_SEPARATION
        split.setButtonText (tr (u8"트랙 나누기", u8"Split into tracks"));
        split.onClick = [this]
        {
            asking = ! host.separator.hasModel();
            if (! asking)
                host.split (false);
            if (relayout)
                relayout();
        };
        splitNote.setText (tr (u8"곡을 드럼, 베이스, 기타, 보컬, 피아노, 그 밖의 소리로 나눕니다. 몇 분 걸리며, 느린 컴퓨터에서는 곡 길이보다 오래 걸립니다. 나눈 뒤 기타는 꺼 둡니다.",
                               u8"Splits the song into drums, bass, guitar, vocals, piano and the rest. It takes a few minutes, longer than the song itself on slower computers. The guitar is muted afterwards."));
        modelNote.setText (tr (u8"트랙을 나누려면 모델 파일(약 55MB)이 필요합니다. Pedalo에 들어 있지 않으며, 누르면 Hugging Face(huggingface.co)에서 한 번 내려받습니다. "
                               u8"모델 제작자는 학습 자료 일부가 연구용이어서 가중치의 라이선스가 불분명하다고 밝혔습니다.",
                               u8"Splitting needs a model file (about 55 MB). It isn't part of Pedalo: pressing Download fetches it once from Hugging Face (huggingface.co). "
                               u8"Its authors say the licence of the weights is unclear, because part of the training data was for research use."));
        download.setButtonText (tr (u8"내려받기", u8"Download"));
        download.onClick = [this]
        {
            asking = false;
            host.split (true);
            if (relayout)
                relayout();
        };
        dontDownload.setButtonText (tr (u8"취소", u8"Cancel"));
        dontDownload.onClick = [this]
        {
            asking = false;
            if (relayout)
                relayout();
        };
        cancelJob.setButtonText (tr (u8"취소", u8"Cancel"));
        cancelJob.onClick = [this] { host.separator.cancel(); };
        progress.setPercentageDisplay (true);
        show (split, splitNote);
        addChildComponent (modelNote);
        addChildComponent (download);
        addChildComponent (dontDownload);
        addChildComponent (jobNote);
        addChildComponent (progress);
        addChildComponent (cancelJob);
       #endif
    }

    int layout (int width) override
    {
        // In the main window there is more width than height: the levels go beside the song
        const auto wide = width >= 860;
        Cursor c (width, wide ? 1160 : 620);
        Cursor right (c.x + c.w / 2 + 14, c.y, c.w / 2 - 14);
        if (wide)
            c.w = right.w;
        auto& levels = wide ? right : c;
        auto row = c.take (40);
        open.setBounds (row.removeFromLeft (row.getWidth() / 2 - 4));
        row.removeFromLeft (8);
        unload.setBounds (row);
        info.setBounds (c.take (info.heightFor (c.w), 10));
        found.setVisible (player.isLoaded());
        useTempo.setVisible (player.isLoaded() && player.analysis().bpm > 0);
        if (player.isLoaded())
        {
            row = c.take (40, 10);
            if (useTempo.isVisible())
                useTempo.setBounds (row.removeFromRight (130));
            found.setBounds (row);
        }
        row = c.take (40);
        play.setBounds (row.removeFromLeft (120));
        row.removeFromLeft (10);
        time.setBounds (row);
        wave.setBounds (c.take (84 + Wave::barHeight));
        row = c.take (40, 12);
        const auto third = (row.getWidth() - 16) / 3;
        setA.setBounds (row.removeFromLeft (third));
        row.removeFromLeft (8);
        setB.setBounds (row.removeFromLeft (third));
        row.removeFromLeft (8);
        clearLoop.setBounds (row);
        for (auto* r : { &speed, &key, &level })
            r->setBounds (levels.take (40));
        levels.y += 6;
        for (auto* t : rows)
            t->setBounds (levels.take (40, 4));
        levels.y += wide ? 0 : 10;
        exportMix.setBounds (c.take (40, 14).withWidth (juce::jmin (c.w, 220)));
       #if PEDALO_SEPARATION
        split.setBounds (c.take (40, 6).withWidth (juce::jmin (c.w, 220)));
        splitNote.setBounds (c.take (splitNote.heightFor (c.w), 12));
        modelNote.setVisible (asking);
        download.setVisible (asking);
        dontDownload.setVisible (asking);
        if (asking)
        {
            modelNote.setBounds (c.take (modelNote.heightFor (c.w), 8));
            row = c.take (40, 12);
            download.setBounds (row.removeFromLeft (juce::jmin (160, row.getWidth() / 2 - 4)));
            row.removeFromLeft (8);
            dontDownload.setBounds (row.removeFromLeft (juce::jmin (120, row.getWidth())));
        }
        const auto busy = host.separator.state() != Separator::State::idle;
        for (auto* j : std::initializer_list<juce::Component*> { &jobNote, &progress, &cancelJob })
            j->setVisible (busy);
        if (busy)
        {
            jobNote.setBounds (c.take (jobNote.heightFor (c.w), 6));
            row = c.take (32, 12);
            cancelJob.setBounds (row.removeFromRight (100));
            row.removeFromRight (8);
            progress.setBounds (row);
        }
       #endif
        return juce::jmax (c.y, levels.y) + 6;
    }

    void refresh() override
    {
        wave.refresh();
        const auto loaded = player.isLoaded(), recording = host.practice.recorder.isRecording();
        follow (speed.slider, player.speed.load() * 100);
        follow (key.slider, player.semitones.load());
        follow (level.slider, player.gainDb.load());
        speed.slider.setEnabled (! recording); // a take keeps the speed it began with
        open.setEnabled (! recording);
        play.setEnabled (loaded);
        play.setButtonText (player.isPlaying() ? tr (u8"일시정지", u8"Pause") : tr (u8"재생", u8"Play"));
        play.setToggleState (player.isPlaying(), juce::dontSendNotification);
        unload.setEnabled (loaded && ! recording);
        exportMix.setEnabled (loaded);
        for (auto* b : { &setA, &setB })
            b->setEnabled (loaded);
        clearLoop.setEnabled (player.hasLoop() || wave.pendingA >= 0);
        auto t = loaded ? clock (player.position()) + " / " + clock (player.length()) : juce::String();
        if (player.hasLoop())
            t << tr (u8"   반복 ", u8"   Loop ") << clock (player.loopStartSeconds()) << juce::String (u8" – ") << clock (player.loopEndSeconds());
        time.setText (t);

        juce::StringArray names;
        for (int i = 0; i < player.numTracks(); ++i)
            names.add (player.tracks[(size_t) i].name);
        auto shape = names.joinIntoString ("\n");
        if (player.isLoading())
            info.setText (tr (u8"여는 중…", u8"Opening…"));
        else if (! loaded)
           #if JUCE_IOS || JUCE_ANDROID
            info.setText (tr (u8"wav, aiff, flac, ogg, mp3 파일을 1~6개 여세요. 여러 개면 한 곡의 트랙으로 함께 재생합니다.", u8"Open one to six files (wav, aiff, flac, ogg, mp3). Several play together as the tracks of one song."));
           #else
            info.setText (tr (u8"wav, aiff, flac, ogg, mp3 파일을 1~6개 여세요. 여러 개면 한 곡의 트랙으로 함께 재생합니다. 여기로 끌어 놓아도 됩니다.",
                              u8"Open one to six files (wav, aiff, flac, ogg, mp3), or drop them here. Several play together as the tracks of one song."));
           #endif
        else
            info.setText (names.size() == 1 ? names[0] : tr (u8"트랙 %1개", u8"%1 tracks").replace ("%1", juce::String (names.size())));
        if (names.size() < 2)
            names.clear(); // one file has no rows of its own: the level above is its level
        if (names != shownNames)
        {
            shownNames = names;
            rows.clear();
            for (int i = 0; i < names.size(); ++i)
                addAndMakeVisible (rows.add (new TrackRow (player.tracks[(size_t) i])));
        }
        for (auto* r : rows)
            r->refresh();
        shape << info.text << (int) loaded << (int) (player.analysis().bpm > 0);
        if (loaded)
        {
            const auto& a = player.analysis();
            const auto shift = juce::roundToInt (player.semitones.load());
            auto s = a.heard (player.speed, player.semitones);
            if (a.otherTonic >= 0)
                s << tr (u8" (또는 %1)", u8" (or %1)").replace ("%1", SongAnalysis::keyName (a.otherTonic, a.otherMinor, shift));
            found.setText (player.isAnalysing() ? tr (u8"템포와 키를 찾는 중…", u8"Finding tempo and key…") : s.isEmpty() ? tr (u8"템포와 키를 찾지 못했습니다", u8"No tempo or key found") : s);
        }
       #if PEDALO_SEPARATION
        const auto state = host.separator.state();
        split.setEnabled (player.numTracks() == 1 && ! player.isLoading() && state == Separator::State::idle);
        jobNote.setText (state == Separator::State::downloading ? tr (u8"모델을 내려받는 중…", u8"Downloading the model…")
                                                                : tr (u8"트랙을 나누는 중… 몇 분 걸립니다. 이 화면을 닫아도 계속됩니다.", u8"Splitting into tracks… This takes a few minutes, and goes on if you close this view."));
        jobProgress = host.separator.progress();
        shape << (int) state << (int) asking;
       #endif
        if (shape != shownShape)
        {
            shownShape = shape;
            if (relayout)
                relayout();
        }
    }

    Player& player;
    juce::TextButton open, unload, play, setA, setB, clearLoop, exportMix, useTempo;
    Note found { 16.0f, text, true }, info, time { 14.0f, text };
    Wave wave;
    SliderRow speed { 25, 150, 1, " %" }, key { -12, 12, 1, {} }, level { -60, 12, 0.1, " dB", -12 };
    juce::OwnedArray<TrackRow> rows;
    juce::StringArray shownNames;
    juce::String shownShape;
   #if PEDALO_SEPARATION
    juce::TextButton split, download, dontDownload, cancelJob;
    Note splitNote, modelNote { 14.0f, text }, jobNote;
    double jobProgress = 0;
    juce::ProgressBar progress { jobProgress };
    bool asking = false;
   #endif
};

struct LooperPage : Page
{
    explicit LooperPage (PracticeHost& h) : Page (h), looper (h.practice.looper)
    {
        press.onClick = [this] { looper.press(); };
        stop.setButtonText (tr (u8"멈춤", u8"Stop"));
        stop.onClick = [this] { looper.stop(); };
        undo.setButtonText (tr (u8"되돌리기", u8"Undo"));
        undo.setTooltip (tr (u8"마지막 겹쳐 녹음을 지웁니다", u8"Takes out the last overdub"));
        undo.onClick = [this] { looper.undo(); };
        clear.setButtonText (tr (u8"모두 지우기", u8"Clear"));
        clear.setColour (juce::TextButton::textColourOffId, danger);
        clear.onClick = [this] { looper.clear(); };
        level.setCaption (tr (u8"볼륨", u8"Level"));
        setLevel (level, looper.gainDb);
        hint.setText (tr (u8"누를 때마다 녹음 → 재생 → 겹쳐 녹음 → 재생. 리듬이 켜져 있으면 첫 녹음을 마디에 맞춥니다. 최대 2분, 앱을 닫으면 사라집니다.",
                          u8"Each press: record, play, overdub, play. With the rhythm running, the first take is fitted to whole bars. Up to two minutes; gone when the app closes."));
        show (press, bar, info, stop, undo, level, hint, clear);
    }

    int layout (int width) override
    {
        Cursor c (width, 620);
        press.setBounds (c.take (96, 10));
        bar.setBounds (c.take (10, 8));
        info.setBounds (c.take (22, 10));
        auto row = c.take (40, 14);
        stop.setBounds (row.removeFromLeft (row.getWidth() / 2 - 4));
        row.removeFromLeft (8);
        undo.setBounds (row);
        level.setBounds (c.take (40, 14));
        hint.setBounds (c.take (hint.heightFor (c.w), 28));
        clear.setBounds (c.take (40).removeFromRight (juce::jmin (c.w, 160))); // well away from the big button
        return c.y + 6;
    }

    void refresh() override
    {
        using S = Looper::State;
        const auto s = looper.state();
        switch (s)
        {
            case S::empty:       press.set (tr (u8"녹음", u8"Record"), tr (u8"비어 있음", u8"Empty"), raised); break;
            case S::recording:   press.set (tr (u8"재생", u8"Play"), tr (u8"녹음 중", u8"Recording"), danger); break;
            case S::playing:     press.set (tr (u8"겹쳐 녹음", u8"Overdub"), tr (u8"재생 중", u8"Playing"), good); break;
            case S::overdubbing: press.set (tr (u8"재생", u8"Play"), tr (u8"겹쳐 녹음 중", u8"Overdubbing"), accent); break;
            case S::stopped:     press.set (tr (u8"재생", u8"Play"), tr (u8"멈춤", u8"Stopped"), raised); break;
        }
        const auto recording = s == S::recording;
        bar.set (recording ? (float) (looper.position() / Looper::maxSeconds) : looper.length() > 0 ? (float) (looper.position() / looper.length()) : 0.0f,
                 recording ? danger : s == S::overdubbing ? accent : good);
        info.setText (recording ? clock (looper.position()) + tr (u8" (최대 2:00)", u8" (at most 2:00)")
                                : tr (u8"길이 ", u8"Length ") + (looper.length() > 0 ? juce::String (looper.length(), 1) + tr (u8"초", u8" s") : juce::String (u8"–")));
        stop.setEnabled (s != S::empty && s != S::stopped);
        undo.setEnabled (looper.canUndo());
        clear.setEnabled (s != S::empty);
    }

    Looper& looper;
    BigButton press;
    Bar bar;
    Note info { 14.0f, text }, hint;
    juce::TextButton stop, undo, clear;
    SliderRow level { -60, 12, 0.1, " dB", -12 };
};

}

//==============================================================================
PracticePanel::PracticePanel (PracticeHost& h, Kind k) : kind (k), host (h)
{
    page = kind == rhythm ? std::unique_ptr<Page> (std::make_unique<RhythmPage> (h))
         : kind == backing ? std::unique_ptr<Page> (std::make_unique<BackingPage> (h))
         : kind == looper ? std::unique_ptr<Page> (std::make_unique<LooperPage> (h))
         : makeRecordingPage (h);
    page->relayout = [this] { resized(); };
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);
    footer = std::make_unique<Note> (13.5f, dim);
    addAndMakeVisible (*footer);
    page->refresh();
    viewport.setViewedComponent (page.get(), false);
    setSize (620, 700);
    startTimerHz (30);
}

PracticePanel::~PracticePanel() { viewport.setViewedComponent (nullptr, false); }

void PracticePanel::paint (juce::Graphics& g)
{
    g.fillAll (panel);
    if (footer->isVisible())
    {
        g.setColour (background);
        g.fillRect (getLocalBounds().withTop (footer->getY() - 8));
    }
}

void PracticePanel::resized()
{
    auto r = getLocalBounds();
    auto* note = static_cast<Note*> (footer.get());
    const auto footerHeight = kind != rhythm ? note->heightFor (r.getWidth() - 36) : 0; // it is never about the rhythm
    note->setVisible (footerHeight > 0);
    if (footerHeight > 0)
        note->setBounds (r.removeFromBottom (footerHeight + 16).reduced (18, 8));
    viewport.setBounds (r);
    auto width = viewport.getWidth();
    if (page->layout (width) > viewport.getHeight())
        width -= viewport.getScrollBarThickness();
    page->setSize (width, page->layout (width));
    repaint();
}

bool PracticePanel::isSong (const juce::File& f) { return f.hasFileExtension ("wav;aif;aiff;flac;ogg;mp3;m4a;caf"); }

bool PracticePanel::isInterestedInFileDrag (const juce::StringArray& files)
{
    return (kind == backing || kind == recording) && std::any_of (files.begin(), files.end(), [] (auto& f) { return isSong (juce::File (f)); });
}

void PracticePanel::filesDropped (const juce::StringArray& paths, int, int)
{
    juce::Array<juce::File> songs;
    for (auto& p : paths)
        if (isSong (juce::File (p)))
            songs.add (juce::File (p));
    host.load (songs);
}

void PracticePanel::timerCallback()
{
    page->refresh();
    auto* note = static_cast<Note*> (footer.get());
    note->setInk (host.messageIsError ? danger : dim);
    if (host.message != note->text)
    {
        note->setText (host.message);
        resized();
    }
}

juce::StringArray PracticePanel::cutOff (juce::Component& c)
{
    juce::StringArray found;
    if (! c.isVisible())
        return found;
    const auto wide = [] (const juce::Font& f, const juce::String& t) { return juce::GlyphArrangement::getStringWidthInt (f, t); };
    if (auto* n = dynamic_cast<Note*> (&c); n != nullptr && n->heightFor (n->getWidth()) > n->getHeight() + 1)
        found.add (n->text);
    if (auto* b = dynamic_cast<juce::TextButton*> (&c); b != nullptr && ! b->getProperties().contains ("icon")
        && wide (b->getLookAndFeel().getTextButtonFont (*b, b->getHeight()), b->getButtonText()) > b->getWidth() - 8)
        found.add (b->getButtonText());
    if (auto* b = dynamic_cast<BigButton*> (&c); b != nullptr && wide (font (22, true), b->getButtonText()) > b->getWidth() - 24)
        found.add (b->getButtonText());
    if (auto* t = dynamic_cast<juce::ToggleButton*> (&c))
    {
        const auto size = juce::jmin (15.0f, (float) t->getHeight() * 0.75f); // as LookAndFeel_V4 draws it
        if (wide (juce::Font (juce::FontOptions (size)), t->getButtonText()) > t->getWidth() - (int) (size * 1.1f) - 14)
            found.add (t->getButtonText());
    }
    if (auto* x = dynamic_cast<juce::ComboBox*> (&c); x != nullptr && wide (font (15), x->getText()) > x->getWidth() - 34)
        found.add (x->getText());
    for (auto* child : c.getChildren())
        found.addArray (cutOff (*child));
    return found;
}
