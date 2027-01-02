#include "PracticeParts.h"

using namespace style;
using namespace parts;

namespace
{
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

struct BackingPage : PracticePanel::Page
{
    explicit BackingPage (PracticeHost& h) : Page (h), player (h.practice.player), wave (player)
    {
        open.setButtonText (tr (u8"파일 열기…", u8"Open files…"));
        open.onClick = [this] { host.openSongs(); };
        recent.setButtonText (tr (u8"최근 곡 ▾", u8"Recent ▾"));
        recent.onClick = [this] { recentMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (recent).withDeletionCheck (*this)); };
        unload.setButtonText (tr (u8"비우기", u8"Unload"));
        unload.onClick = [this] { host.unload(); };
        play.onClick = [this] { host.togglePlay(); };
        rewind.set (Glyph::rewind, tr (u8"처음으로 (반복 중이면 구간 처음으로)", u8"Go to the start (of the loop, if there is one)"));
        rewind.onClick = [this] { player.seek (player.hasLoop() ? player.loopStartSeconds() : 0); };
        back.set (Glyph::back, tr (u8"5초 뒤로", u8"Back 5 seconds"));
        ahead.set (Glyph::ahead, tr (u8"5초 앞으로", u8"Ahead 5 seconds"));
        back.onClick = [this] { player.seek (player.position() - 5); };
        ahead.onClick = [this] { player.seek (juce::jmin (player.length(), player.position() + 5)); };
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

        partsButton.setButtonText (tr (u8"구간 목록 ▾", u8"Saved loops ▾"));
        partsButton.setTooltip (tr (u8"반복 구간을 이 곡에 저장해 두고 다시 고릅니다", u8"Keeps loops with this song, to come back to"));
        partsButton.onClick = [this] { partsMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (partsButton).withDeletionCheck (*this)); };

        speed.setCaption (tr (u8"빠르기", u8"Speed"));
        speed.slider.setValue (player.speed.load() * 100, juce::dontSendNotification);
        speed.slider.setDoubleClickReturnValue (true, 100);
        speed.slider.onValueChange = [this] { player.speed = (float) speed.slider.getValue() / 100; };
        for (size_t i = 0; i < presets.size(); ++i)
        {
            const auto percent = 50 + 10 * (int) i;
            presets[i].setButtonText (juce::String (percent) + "%");
            presets[i].setTitle (tr (u8"빠르기 %1%", u8"Speed %1%").replace ("%1", juce::String (percent)));
            presets[i].onClick = [this, percent] { player.speed = (float) percent / 100; };
            addAndMakeVisible (presets[i]);
        }
        key.setCaption (tr (u8"키", u8"Key"));
        key.slider.textFromValueFunction = [] (double v) { return (v > 0 ? "+" : "") + juce::String (juce::roundToInt (v)) + tr (u8" 반음", u8" st"); };
        key.slider.valueFromTextFunction = [] (const juce::String& t) { return (double) t.retainCharacters ("+-0123456789").getIntValue(); };
        key.slider.setValue (player.semitones.load(), juce::dontSendNotification);
        key.slider.setDoubleClickReturnValue (true, 0);
        key.slider.onValueChange = [this] { player.semitones = (float) key.slider.getValue(); };
        key.slider.updateText();

        auto& up = host.speedUp;
        speedUp.setButtonText (tr (u8"반복할수록 빠르게", u8"Faster as it loops"));
        speedUp.setTooltip (tr (u8"A–B 구간을 정하고 느린 빠르기에서 시작하세요. 반복하면서 목표까지 올립니다", u8"Set a loop from A to B and start slowly: the speed rises to the target as it repeats"));
        speedUp.setColour (juce::ToggleButton::tickColourId, accent);
        speedUp.onClick = [this] { host.speedUp.on = speedUp.getToggleState(); host.speedUp.seen = player.loopPasses(); };
        const auto fill = [this] (juce::ComboBox& box, const juce::String& title, std::initializer_list<int> values, std::function<juce::String (int)> words, int now, std::function<void (int)> chosen)
        {
            for (auto v : values)
                box.addItem (words (v), v);
            box.setTitle (title);
            box.setTooltip (title);
            box.setSelectedId (now, juce::dontSendNotification);
            box.onChange = [&box, chosen] { chosen (box.getSelectedId()); };
            addAndMakeVisible (box);
        };
        fill (upBy, tr (u8"한 번에 올릴 만큼", u8"How much faster each time"), { 1, 2, 5, 10 }, [] (int v) { return "+" + juce::String (v) + "%"; }, juce::roundToInt (up.add), [this] (int v) { host.speedUp.add = (float) v; });
        fill (upEvery, tr (u8"몇 번 반복할 때마다", u8"After how many repeats"), { 1, 2, 3, 4, 8 }, [] (int v) { return tr (u8"%1번마다", u8"every %1").replace ("%1", juce::String (v)); }, up.every, [this] (int v) { host.speedUp.every = v; });
        fill (upTo, tr (u8"목표 빠르기", u8"Target speed"), { 80, 90, 100, 110, 120 }, [] (int v) { return tr (u8"%1%까지", u8"to %1%").replace ("%1", juce::String (v)); }, juce::roundToInt (up.target), [this] (int v) { host.speedUp.target = (float) v; });

        countNote.justification = juce::Justification::centredLeft;
        countNote.setText (tr (u8"반복 구간 시작 전", u8"Before a loop starts"));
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
        show (open, recent, unload, info, found, useTempo, rewind, back, play, ahead, time, wave, setA, setB, clearLoop, partsButton, speed, key, countIn, countNote, speedUp, level, exportMix);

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

    static juce::String nameOf (const juce::StringArray& files)
    {
        const juce::File first (files[0]);
        return files.size() == 1 ? first.getFileNameWithoutExtension()
                                 : first.getParentDirectory().getFileName() + tr (u8" (트랙 %1개)", u8" (%1 tracks)").replace ("%1", juce::String (files.size()));
    }

    juce::PopupMenu recentMenu()
    {
        juce::PopupMenu m;
        for (auto& s : host.songs.songs())
        {
            juce::Array<juce::File> files;
            for (auto& f : s.files)
                files.add (juce::File (f));
            const auto there = std::all_of (files.begin(), files.end(), [] (auto& f) { return f.existsAsFile(); });
            m.addItem (nameOf (s.files), there, files == player.files(), [this, files] { host.load (files); });
        }
        if (host.songs.songs().empty())
            m.addItem (tr (u8"아직 연 곡이 없습니다", u8"No songs yet"), false, false, nullptr);
        return m;
    }

    juce::PopupMenu partsMenu()
    {
        juce::PopupMenu m, remove;
        const auto files = player.files();
        const auto* song = host.songs.find (files);
        const auto count = song != nullptr ? (int) song->parts.size() : 0;
        for (int i = 0; i < count; ++i)
        {
            const auto p = song->parts[(size_t) i];
            const auto isNow = player.hasLoop() && std::abs (player.loopStartSeconds() - p.from) < 0.01 && std::abs (player.loopEndSeconds() - p.to) < 0.01;
            m.addItem (p.name, true, isNow, [this, p] { player.setLoop (p.from, p.to); player.seek (p.from); });
            remove.addItem (p.name, [this, files, i] { host.songs.removePart (files, i); });
        }
        if (count > 0)
            m.addSeparator();
        m.addItem (tr (u8"지금 구간 저장", u8"Save this loop"), player.hasLoop() && song != nullptr && count < SongBook::mostParts, false, [this, files]
        {
            const auto a = player.loopStartSeconds(), b = player.loopEndSeconds();
            host.songs.addPart (files, { clock (a) + juce::String (u8" – ") + clock (b), a, b });
        });
        if (count > 0)
            m.addSubMenu (tr (u8"지우기", u8"Delete"), remove);
        return m;
    }

    int layout (int width) override
    {
        cards.clear();
        const auto wide = width >= 760;
        Cursor c (width, 1240);
        const auto loaded = player.isLoaded();
        found.setVisible (loaded);
        useTempo.setVisible (loaded && player.analysis().bpm > 0);

        // What it is, and where it comes from
        juce::Rectangle<int> row;
        if (wide)
        {
            row = c.take (40, 8);
            unload.setBounds (row.removeFromRight (84));
            row.removeFromRight (6);
            recent.setBounds (row.removeFromRight (104));
            row.removeFromRight (6);
            open.setBounds (row.removeFromRight (110));
            row.removeFromRight (12);
            if (useTempo.isVisible())
            {
                useTempo.setBounds (row.removeFromRight (124));
                row.removeFromRight (8);
            }
            if (loaded)
                found.setBounds (row.removeFromRight (juce::jmin (row.getWidth() / 2, 250)));
        }
        else
        {
            row = c.take (40);
            const auto third = (row.getWidth() - 12) / 3;
            open.setBounds (row.removeFromLeft (third));
            row.removeFromLeft (6);
            recent.setBounds (row.removeFromLeft (third));
            row.removeFromLeft (6);
            unload.setBounds (row);
        }
        found.justification = wide ? juce::Justification::centredRight : juce::Justification::centredLeft;
        info.justification = juce::Justification::centredLeft;
        if (wide)
        {
            info.setBounds (row.withSizeKeepingCentre (row.getWidth(), juce::jmax (row.getHeight(), info.heightFor (row.getWidth()))));
            c.y += juce::jmax (0, info.getHeight() - 40);
        }
        else
        {
            info.setBounds (c.take (info.heightFor (c.w), 8));
            if (loaded)
            {
                row = c.take (40, 10);
                if (useTempo.isVisible())
                    useTempo.setBounds (row.removeFromRight (124));
                found.setBounds (row);
            }
        }

        // The song, and moving through it
        const auto belowWave = 52 + 272; // in a wide view
        wave.setBounds (c.take ((wide ? juce::jlimit (70, 190, viewHeight - c.y - belowWave - Wave::barHeight - 30) : 84) + Wave::barHeight, 8));
        const auto transport = [&] (juce::Rectangle<int> r)
        {
            for (auto [b, w] : { std::pair<juce::Component*, int> { &rewind, 40 }, { &back, 40 }, { &play, 104 }, { &ahead, 40 } })
            {
                b->setBounds (r.removeFromLeft (w));
                r.removeFromLeft (6);
            }
            time.setBounds (r.withTrimmedLeft (4));
        };
        const auto loop = [&] (juce::Rectangle<int> r, int last)
        {
            const auto each = (r.getWidth() - last - 18) / 3;
            for (auto* b : { &setA, &setB, &clearLoop })
            {
                b->setBounds (r.removeFromLeft (each));
                r.removeFromLeft (6);
            }
            partsButton.setBounds (r);
        };
        if (wide)
        {
            row = c.take (40, 12);
            loop (row.removeFromRight (juce::jmin (440, row.getWidth() / 2)), 130);
            row.removeFromRight (8);
            transport (row);
        }
        else
        {
            transport (c.take (40));
            row = c.take (40);
            const auto third = (row.getWidth() - 12) / 3;
            for (auto* b : { &setA, &setB })
            {
                b->setBounds (row.removeFromLeft (third));
                row.removeFromLeft (6);
            }
            clearLoop.setBounds (row);
            partsButton.setBounds (c.take (40, 12));
        }

        // Two plates: how it is played, and how loud
        const auto top = c.y;
        const auto half = wide ? c.w / 2 - 6 : c.w;
        Cursor a (c.x + 12, top + 32, half - 24);
        speed.setBounds (a.take (36, 4));
        row = a.take (30, 6);
        const auto each = (row.getWidth() - 5 * (int) (presets.size() - 1)) / (int) presets.size();
        for (auto& b : presets)
        {
            b.setBounds (row.removeFromLeft (each));
            row.removeFromLeft (5);
        }
        key.setBounds (a.take (36, 6));
        row = a.take (34, 6);
        countIn.setBounds (row.removeFromRight (juce::jmin (200, row.getWidth() / 2)));
        countNote.setBounds (row);
        const auto boxes = [&] (juce::Rectangle<int> r)
        {
            const auto w = (r.getWidth() - 12) / 3;
            for (auto* b : { &upBy, &upEvery, &upTo })
            {
                b->setBounds (r.removeFromLeft (w));
                r.removeFromLeft (6);
            }
        };
        if (a.w >= 500)
        {
            row = a.take (34, 10);
            speedUp.setBounds (row.removeFromLeft (row.getWidth() - 320));
            boxes (row);
        }
        else
        {
            speedUp.setBounds (a.take (32, 2));
            boxes (a.take (34, 10));
        }

        Cursor b (wide ? c.x + half + 24 : c.x + 12, wide ? top + 32 : a.y + 12 + 32, half - 24);
        const auto secondTop = b.y - 32;
        level.setBounds (b.take (36, 4));
        for (auto* t : rows)
            t->setBounds (b.take (36, 4));
        b.y += 4;
        row = b.take (36, 8);
        exportMix.setBounds (row.removeFromLeft (row.getWidth() / 2 - 4));
       #if PEDALO_SEPARATION
        row.removeFromLeft (8);
        split.setBounds (row);
        const auto busy = host.separator.state() != Separator::State::idle;
        splitNote.setVisible (! busy && ! asking);
        if (splitNote.isVisible())
            splitNote.setBounds (b.take (splitNote.heightFor (b.w), 8));
        modelNote.setVisible (asking);
        download.setVisible (asking);
        dontDownload.setVisible (asking);
        if (asking)
        {
            modelNote.setBounds (b.take (modelNote.heightFor (b.w), 8));
            row = b.take (40, 12);
            download.setBounds (row.removeFromLeft (juce::jmin (160, row.getWidth() / 2 - 4)));
            row.removeFromLeft (8);
            dontDownload.setBounds (row.removeFromLeft (juce::jmin (120, row.getWidth())));
        }
        for (auto* j : std::initializer_list<juce::Component*> { &jobNote, &progress, &cancelJob })
            j->setVisible (busy);
        if (busy)
        {
            jobNote.setBounds (b.take (jobNote.heightFor (b.w), 6));
            row = b.take (32, 12);
            cancelJob.setBounds (row.removeFromRight (100));
            row.removeFromRight (8);
            progress.setBounds (row);
        }
       #endif
        const auto bottom = wide ? juce::jmax (a.y, b.y) : a.y;
        cards.push_back ({ juce::Rectangle<int>::leftTopRightBottom (c.x, top, c.x + half, bottom), tr (u8"빠르기와 키", u8"Speed and key") });
        cards.push_back ({ juce::Rectangle<int>::leftTopRightBottom (b.x - 12, secondTop, b.x + b.w + 12, wide ? bottom : b.y), tr (u8"볼륨과 트랙", u8"Level and tracks") });
        return (wide ? bottom : b.y) + 12;
    }

    void paint (juce::Graphics& g) override
    {
        for (auto& [area, heading] : cards)
            paintCard (g, area, heading);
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
        const auto counted = host.countedBeat (Practice::songLoop);
        play.setButtonText (counted.isNotEmpty() ? tr (u8"취소  ", u8"Cancel  ") + counted : player.isPlaying() ? tr (u8"일시정지", u8"Pause") : tr (u8"재생", u8"Play"));
        countIn.refresh();
        play.setToggleState (host.isPlaying(), juce::dontSendNotification);
        unload.setEnabled (loaded && ! recording);
        exportMix.setEnabled (loaded);
        for (auto* b : std::initializer_list<juce::Component*> { &setA, &setB, &partsButton, &rewind, &back, &ahead })
            b->setEnabled (loaded);
        recent.setEnabled (! recording);
        for (auto& b : presets)
        {
            b.setEnabled (! recording);
            b.setToggleState (juce::roundToInt (player.speed * 100) == b.getButtonText().getIntValue(), juce::dontSendNotification);
        }
        speedUp.setToggleState (host.speedUp.on, juce::dontSendNotification);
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
    juce::TextButton open, recent, unload, play, setA, setB, clearLoop, partsButton, exportMix, useTempo;
    std::array<juce::TextButton, 6> presets; // 50 to 100 %
    IconButton rewind { Glyph::rewind }, back { Glyph::back }, ahead { Glyph::ahead };
    juce::ToggleButton speedUp;
    juce::ComboBox upBy, upEvery, upTo;
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> cards;
    Note found { 15.0f, accent, true }, info { 15.0f, text }, time { 14.0f, text }, countNote { 14.0f };
    CountBox countIn { host.practice };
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
}

std::unique_ptr<PracticePanel::Page> makeBackingPage (PracticeHost& h) { return std::make_unique<BackingPage> (h); }
