#include "PracticeParts.h"

using namespace style;
using namespace parts;

namespace
{
/** The loop as a clock face: its waveform around the button, bar lines, and a hand that goes round once per loop. */
struct Dial : BigButton
{
    bool hitTest (int x, int y) override { return juce::Point<int> (x, y).getDistanceFrom (getLocalBounds().getCentre()) <= juce::jmin (getWidth(), getHeight()) / 2; }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto all = getLocalBounds().toFloat().withSizeKeepingCentre ((float) juce::jmin (getWidth(), getHeight()), (float) juce::jmin (getWidth(), getHeight())).reduced (2);
        const auto centre = all.getCentre();
        const auto outer = all.getWidth() / 2, inner = outer * 0.68f, middle = (outer + inner) / 2;
        const auto angle = [] (float share) { return juce::MathConstants<float>::twoPi * share; };
        g.setColour (background);
        g.fillEllipse (all);
        g.setColour (outline);
        g.drawEllipse (all, 1);
        if (const auto n = peaks.size(); n > 0)
            for (size_t i = 0; i < n; ++i)
            {
                const auto share = (float) i / (float) n * drawn;
                const auto half = juce::jmax (1.0f, juce::jmin (1.0f, peaks[i]) * (outer - inner) * 0.46f);
                g.setColour (share <= progress ? ring : ring.withAlpha (0.4f));
                g.drawLine ({ centre.getPointOnCircumference (middle - half, angle (share)), centre.getPointOnCircumference (middle + half, angle (share)) }, juce::MathConstants<float>::twoPi * middle * drawn / (float) n * 0.7f);
            }
        if (bars > 1)
            for (int b = 0; b < bars; ++b)
            {
                g.setColour (dim);
                const auto a = angle ((float) b / (float) bars);
                g.drawLine ({ centre.getPointOnCircumference (inner + 1, a), centre.getPointOnCircumference (inner + 7, a) }, 2);
            }
        if (progress >= 0)
        {
            g.setColour (style::text);
            g.drawLine ({ centre.getPointOnCircumference (inner, angle (progress)), centre.getPointOnCircumference (outer - 1, angle (progress)) }, 2.5f);
        }
        const auto face = all.withSizeKeepingCentre (inner * 2 - 6, inner * 2 - 6);
        g.setColour (down ? fill.brighter (0.2f) : over ? fill.brighter (0.08f) : fill);
        g.fillEllipse (face);
        g.setColour (hasKeyboardFocus (true) ? accent : outline);
        g.drawEllipse (face, 1.5f);
        const auto ink = fill == raised ? style::text : background;
        const auto counting = getButtonText().length() == 1; // a beat, to be read from where one stands with the guitar
        auto words = face.toNearestInt().reduced (14, 0).withSizeKeepingCentre ((int) face.getWidth() - 28, counting ? 124 : 84);
        g.setColour (ink);
        g.setFont (font (counting ? 80.0f : 22.0f, true));
        g.drawFittedText (getButtonText(), words.removeFromTop (counting ? 90 : 34), juce::Justification::centred, 1, 0.8f);
        g.setFont (font (14));
        g.setColour (ink.withAlpha (0.8f));
        g.drawFittedText (small, words.removeFromTop (22), juce::Justification::centred, 1, 0.8f);
        g.drawText (time, words, juce::Justification::centred);
    }

    void show (std::vector<float> p, float howMuch, float at, int numBars, juce::Colour c, const juce::String& t)
    {
        if (p == peaks && juce::approximatelyEqual (howMuch, drawn) && std::abs (at - progress) < 0.001f && numBars == bars && c == ring && t == time)
            return;
        peaks = std::move (p);
        drawn = howMuch;
        progress = at;
        bars = numBars;
        ring = c;
        time = t;
        repaint();
    }

    std::vector<float> peaks;
    float drawn = 1, progress = -1; // drawn: how much of the circle the peaks take
    int bars = 0;
    juce::Colour ring = good;
    juce::String time;
};

struct LooperPage : PracticePanel::Page
{
    explicit LooperPage (PracticeHost& h) : Page (h), looper (h.practice.looper), rhythm (h.practice.rhythm), bpm (h.session.engine.bpm)
    {
        press.onClick = [this] { host.pressLooper(); };
        const auto name = [] (juce::TextButton& b, const juce::String& words, const juce::String& tip) { b.setButtonText (words); b.setTooltip (tip); };
        name (stop, tr (u8"멈춤", u8"Stop"), tr (u8"다시 누르면 처음부터 재생합니다", u8"The next press of the big button plays it from the start"));
        name (undo, tr (u8"되돌리기", u8"Undo"), tr (u8"마지막 겹쳐 녹음을 지웁니다", u8"Takes out the last overdub"));
        name (redo, tr (u8"다시 넣기", u8"Redo"), tr (u8"되돌린 겹쳐 녹음을 다시 넣습니다", u8"Puts the overdub back in"));
        name (clear, tr (u8"모두 지우기", u8"Clear"), tr (u8"루프 전체를 지웁니다", u8"Deletes the whole loop"));
        stop.onClick = [this] { host.practice.stopLooper(); };
        undo.onClick = [this] { looper.undo(); };
        redo.onClick = [this] { looper.redo(); };
        clear.onClick = [this] { host.practice.cancelCount (Practice::looperTake); looper.clear(); };
        clear.setColour (juce::TextButton::textColourOffId, danger);
        level.setCaption (tr (u8"볼륨", u8"Level"));
        setLevel (level, looper.gainDb);

        autoStart.setButtonText (tr (u8"첫 음에 맞춰 녹음 시작", u8"Start recording at the first note"));
        autoStart.setColour (juce::ToggleButton::tickColourId, accent);
        autoStart.setToggleState (looper.autoStart, juce::dontSendNotification);
        autoStart.onClick = [this] { looper.autoStart = autoStart.getToggleState(); };
        threshold.setCaption (tr (u8"감지 크기", u8"Sensitivity"));
        threshold.slider.setValue (looper.thresholdDb.load(), juce::dontSendNotification);
        threshold.slider.setDoubleClickReturnValue (true, -40);
        threshold.slider.onValueChange = [this] { looper.thresholdDb = (float) threshold.slider.getValue(); };

        drums.onClick = [this] { rhythm.isRunning() ? rhythm.stop() : host.startRhythm(); };
        tempo.setCaption (tr (u8"빠르기", u8"Tempo"));
        tempo.slider.onValueChange = [this] { bpm = (float) tempo.slider.getValue(); };

        name (save, tr (u8"WAV로 저장…", u8"Save as WAV…"), tr (u8"루프를 파일로 저장합니다", u8"Writes the loop to a file"));
        name (asSong, tr (u8"백킹트랙으로", u8"To backing track"), tr (u8"루프를 녹음 폴더에 저장하고 백킹트랙으로 엽니다", u8"Saves the loop in the recordings folder and opens it as the backing track"));
        save.onClick = [this] { host.exportTo ("Pedalo loop.wav", [this] (const juce::File& f, std::function<void (juce::String)> done) { write (f, std::move (done)); }); };
        asSong.onClick = [this]
        {
            const auto folder = host.newTake().getParentDirectory();
            folder.createDirectory();
            const auto f = folder.getNonexistentChildFile ("Loop " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H%M%S"), ".wav");
            write (f, [safe = juce::Component::SafePointer<LooperPage> (this), f] (juce::String error)
            {
                if (safe == nullptr)
                    return;
                auto& page = *safe;
                if (error.isEmpty())
                {
                    page.looper.stop();
                    page.host.load ({ f });
                }
                page.host.say (error.isNotEmpty() ? error : tr (u8"루프를 백킹트랙으로 열었습니다: ", u8"The loop is now the backing track: ") + f.getFileName(), error.isNotEmpty());
            });
        };
        info.justification = juce::Justification::centred;
        hint.setText (tr (u8"누를 때마다 녹음 → 재생 → 겹쳐 녹음 → 재생. 리듬이 켜져 있으면 첫 녹음을 마디에 맞춥니다. 최대 2분, 앱을 닫으면 사라집니다.",
                          u8"Each press: record, play, overdub, play. With the rhythm running, the first take is fitted to whole bars. Up to two minutes; gone when the app closes."));
        show (press, info, stop, undo, redo, clear, level, countIn, autoStart, threshold, drums, patterns, tempo, tap, save, asSong, hint);
    }

    /** `done` comes on the message thread. */
    void write (const juce::File& f, std::function<void (juce::String)> done)
    {
        if (! looper.canCopy())
            return done (tr (u8"재생 중이거나 멈춘 루프만 저장할 수 있습니다.", u8"Only a loop that plays or is stopped can be saved."));
        juce::Thread::launch ([loop = std::make_shared<juce::AudioBuffer<float>> (looper.copy()), sr = looper.sampleRate(), f, done = std::move (done)]
        {
            juce::TemporaryFile temp (f);
            auto ok = false;
            {
                std::unique_ptr<juce::OutputStream> stream = temp.getFile().createOutputStream();
                if (stream != nullptr)
                    if (const auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2).withBitsPerSample (24)))
                        ok = writer->writeFromAudioSampleBuffer (*loop, 0, loop->getNumSamples()) && writer->flush();
            }
            ok = ok && temp.overwriteTargetFileWithTemporary();
            juce::MessageManager::callAsync ([done, ok] { done (ok ? juce::String() : tr (u8"루프를 저장하지 못했습니다.", u8"The loop couldn't be saved.")); });
        });
    }

    int layout (int width) override
    {
        const auto wide = width >= 860;
        cards.clear();
        if (wide)
        {
            const auto height = juce::jmax (330, viewHeight);
            juce::Rectangle<int> page (14, 12, width - 28, height - 24);
            page = page.withSizeKeepingCentre (juce::jmin (1160, page.getWidth()), juce::jmin (520, page.getHeight()));
            auto left = page.removeFromLeft (juce::jmin (page.getHeight(), page.getWidth() * 42 / 100));
            page.removeFromLeft (18);
            info.setBounds (left.removeFromBottom (24));
            press.setBounds (left.reduced (4));
            auto columns = page;
            auto a = columns.removeFromLeft (columns.getWidth() / 2 - 6);
            columns.removeFromLeft (12);
            placeMain (a);
            placeMore (columns);
            return height;
        }
        Cursor c (width, 620);
        press.setBounds (c.take (juce::jmin (c.w, 270), 4));
        info.setBounds (c.take (24, 10));
        placeMain ({ c.x, c.y, c.w, 0 });
        c.y = cards.back().first.getBottom() + 12;
        placeMore ({ c.x, c.y, c.w, 0 });
        return cards.back().first.getBottom() + 14;
    }

    /** The buttons, the level and how it starts. */
    void placeMain (juce::Rectangle<int> r)
    {
        Cursor c (r.getX() + 12, r.getY() + 12, r.getWidth() - 24);
        const auto two = [&c] (juce::Component& a, juce::Component& b, int after)
        {
            auto row = c.take (40, after);
            a.setBounds (row.removeFromLeft (row.getWidth() / 2 - 4));
            row.removeFromLeft (8);
            b.setBounds (row);
        };
        two (stop, clear, 8);
        two (undo, redo, 10);
        level.setBounds (c.take (36, 6));
        countIn.setBounds (c.take (36, 6));
        autoStart.setBounds (c.take (32, 2));
        threshold.setBounds (c.take (36, 8));
        hint.setBounds (c.take (hint.heightFor (c.w), 10));
        cards.push_back ({ r.withBottom (c.y), {} });
    }

    /** What plays along, and where the loop can go. */
    void placeMore (juce::Rectangle<int> r)
    {
        Cursor c (r.getX() + 12, r.getY() + 34, r.getWidth() - 24);
        auto row = c.take (38);
        drums.setBounds (row.removeFromLeft (96));
        row.removeFromLeft (8);
        patterns.setBounds (row);
        row = c.take (38, 14);
        tap.setBounds (row.removeFromRight (64));
        row.removeFromRight (8);
        tempo.setBounds (row);
        const auto rhythmCard = r.withBottom (c.y);
        cards.push_back ({ rhythmCard, tr (u8"함께 칠 리듬", u8"Rhythm to play to") });
        const auto second = r.withTop (rhythmCard.getBottom() + 12);
        c.y = second.getY() + 34;
        row = c.take (40, 12);
        save.setBounds (row.removeFromLeft (row.getWidth() / 2 - 4));
        row.removeFromLeft (8);
        asSong.setBounds (row);
        cards.push_back ({ second.withBottom (c.y), tr (u8"루프 쓰기", u8"Use the loop") });
    }

    void paint (juce::Graphics& g) override
    {
        for (auto& [area, heading] : cards)
            paintCard (g, area, heading);
    }

    void refresh() override
    {
        using S = Looper::State;
        const auto s = looper.state();
        switch (s)
        {
            case S::empty:       press.set (tr (u8"녹음", u8"Record"), tr (u8"비어 있음", u8"Empty"), raised); break;
            case S::armed:       press.set (tr (u8"바로 녹음", u8"Record now"), tr (u8"첫 음을 기다리는 중", u8"Waiting for a note"), accent); break;
            case S::recording:   press.set (tr (u8"재생", u8"Play"), tr (u8"녹음 중", u8"Recording"), danger); break;
            case S::playing:     press.set (tr (u8"겹쳐 녹음", u8"Overdub"), tr (u8"재생 중", u8"Playing"), good); break;
            case S::overdubbing: press.set (tr (u8"재생", u8"Play"), tr (u8"겹쳐 녹음 중", u8"Overdubbing"), accent); break;
            case S::stopped:     press.set (tr (u8"재생", u8"Play"), tr (u8"멈춤", u8"Stopped"), raised); break;
        }
        const auto counting = host.practice.isCounting (Practice::looperTake);
        if (counting)
            press.set (host.countedBeat (Practice::looperTake), tr (u8"누르면 취소", u8"Press to cancel"), accent);
        const auto recording = s == S::recording, any = looper.length() > 0;
        // While recording, the circle is always the take so far
        const auto at = looper.position();
        press.show (recording || any ? looper.overview (150) : std::vector<float>(), 1.0f, recording ? 1.0f : any ? (float) (at / looper.length()) : -1.0f, looper.bars(),
                    recording ? danger : s == S::overdubbing ? accent : good,
                    recording ? clock (at) + " / 2:00" : any ? juce::String (at, 1) + " / " + juce::String (looper.length(), 1) + tr (u8"초", u8" s") : juce::String());
        juce::StringArray facts;
        if (any && ! recording)
        {
            facts.add (tr (u8"길이 ", u8"Length ") + juce::String (looper.length(), 1) + tr (u8"초", u8" s"));
            if (looper.bars() > 0)
                facts.add (looper.bars() == 1 ? tr (u8"1마디", u8"1 bar") : tr (u8"%1마디", u8"%1 bars").replace ("%1", juce::String (looper.bars())));
            facts.add (looper.layers() == 1 ? tr (u8"1겹", u8"1 layer") : tr (u8"%1겹", u8"%1 layers").replace ("%1", juce::String (looper.layers())));
        }
        info.setText (facts.joinIntoString (juce::String (u8"  ·  ")));
        stop.setEnabled (counting || (s != S::empty && s != S::stopped));
        countIn.refresh();
        countIn.setEnabled (! looper.autoStart); // the first note is the start then
        undo.setEnabled (looper.canUndo());
        redo.setEnabled (looper.canRedo());
        clear.setEnabled (s != S::empty);
        for (auto* b : { &save, &asSong })
            b->setEnabled (looper.canCopy());
        threshold.setEnabled (looper.autoStart);
        threshold.setAlpha (looper.autoStart ? 1.0f : 0.5f);
        follow (level.slider, looper.gainDb.load());
        drums.setButtonText (rhythm.isRunning() ? tr (u8"리듬 정지", u8"Stop beat") : tr (u8"리듬 시작", u8"Start beat"));
        drums.setToggleState (rhythm.isRunning(), juce::dontSendNotification);
        patterns.refresh();
        follow (tempo.slider, bpm.load());
    }

    Looper& looper;
    Rhythm& rhythm;
    std::atomic<float>& bpm;
    Dial press;
    Note info { 14.0f, text }, hint { 13.0f };
    juce::TextButton stop, undo, redo, clear, drums, save, asSong;
    SliderRow level { -60, 12, 0.1, " dB", -12 }, threshold { -70, -20, 1, " dB" }, tempo { 30, 300, 1, " BPM" };
    juce::ToggleButton autoStart;
    PatternBox patterns { rhythm };
    CountBox countIn { host.practice };
    TapButton tap { bpm };
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> cards;
};
}

std::unique_ptr<PracticePanel::Page> makeLooperPage (PracticeHost& h) { return std::make_unique<LooperPage> (h); }
