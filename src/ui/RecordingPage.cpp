#include "PracticeParts.h"

using namespace style;
using namespace parts;

namespace
{
constexpr int numLanes = Player::numGuitars + 1, songLane = Player::numGuitars;
constexpr int rulerHeight = 26, laneHeight = 64, laneGap = 6, barHeight = 12;

juce::Colour laneColour (int lane) { return lane == 0 ? danger : lane == 1 ? active : juce::Colour (0xffb06cff); }
juce::String laneName (int lane) { return lane == songLane ? tr (u8"백킹트랙", u8"Backing track") : tr (u8"기타 ", u8"Guitar ") + juce::String (lane + 1); }

/** The left end of a lane: what it is, mute, level, and the bin. A press chooses a guitar lane for the next take. */
struct LaneHead : juce::Component
{
    LaneHead (PracticeHost& h, int l) : host (h), lane (l), gain (l == songLane ? h.practice.player.gainDb : h.practice.player.guitars[(size_t) l].gainDb),
                                        muted (l == songLane ? h.practice.player.songMuted : h.practice.player.guitars[(size_t) l].muted)
    {
        const auto name = laneName (lane);
        setTitle (name);
        mute.setButtonText ("M");
        mute.setColour (juce::TextButton::buttonOnColourId, danger);
        mute.setTitle (tr (u8"%1 음소거", u8"Mute %1").replace ("%1", name));
        mute.setTooltip (mute.getTitle());
        mute.onClick = [this] { muted = ! muted; refresh(); };
        bin.set (Glyph::trash, (lane == songLane ? tr (u8"%1 비우기", u8"Unload %1") : tr (u8"%1 비우기 (파일은 남습니다)", u8"Clear %1 (its files stay)")).replace ("%1", name));
        bin.onClick = [this]
        {
            if (lane == songLane)
                host.unload();
            else
                host.practice.player.clearTake (lane);
        };
        level.setRange (-60, 12, 0.1);
        level.setSkewFactorFromMidPoint (-12);
        level.setTextValueSuffix (" dB");
        level.setPopupDisplayEnabled (true, true, nullptr);
        level.setColour (juce::Slider::thumbColourId, laneColour (lane));
        level.setColour (juce::Slider::trackColourId, laneColour (lane).withAlpha (0.55f));
        level.setColour (juce::Slider::backgroundColourId, background);
        level.setDoubleClickReturnValue (true, 0);
        level.setViewportIgnoreDragFlag (true);
        level.setTitle (tr (u8"%1 볼륨", u8"Level of %1").replace ("%1", name));
        level.setTooltip (level.getTitle());
        level.onValueChange = [this] { gain = (float) level.getValue(); };
        for (auto* c : std::initializer_list<juce::Component*> { &mute, &bin, &level })
            addAndMakeVisible (c);
        refresh();
    }
    void refresh()
    {
        auto& p = host.practice.player;
        const auto recording = host.practice.recorder.isRecording();
        mute.setToggleState (muted, juce::dontSendNotification);
        follow (level, gain.load());
        juce::String now;
        if (lane == songLane)
        {
            bin.setEnabled (p.isLoaded() && ! recording);
            now = p.isLoading() ? tr (u8"여는 중…", u8"Opening…") : p.numTracks() == 1 ? p.tracks[0].name
                : p.isLoaded() ? tr (u8"트랙 %1개", u8"%1 tracks").replace ("%1", juce::String (p.numTracks())) : tr (u8"눌러서 파일 열기", u8"Press to open files");
        }
        else
        {
            const auto t = p.take (lane);
            bin.setEnabled (t.has_value() && ! recording);
            now = recording && p.laneBeingRecorded() == lane ? tr (u8"녹음 중 ", u8"Recording ") + clock (host.practice.recorder.seconds())
                : ! t ? tr (u8"비어 있음", u8"Empty")
                : std::abs (t->speed - p.pace()) > 1.0e-4f ? tr (u8"%1%에서만 들림", u8"Heard at %1% only").replace ("%1", juce::String (juce::roundToInt (t->speed * 100)))
                : clock (t->length);
        }
        const auto chosen = host.armedGuitar == lane;
        if (now != under || chosen != armed)
        {
            under = now;
            armed = chosen;
            repaint();
        }
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mouseWasDraggedSinceMouseDown() || host.practice.recorder.isRecording())
            return;
        if (lane != songLane)
            host.armedGuitar = lane;
        else if (! host.practice.player.isLoaded())
            host.openSongs();
        refresh();
    }
    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (armed ? raised.brighter (0.12f) : raised);
        g.fillRoundedRectangle (r, 6);
        g.setColour (laneColour (lane));
        g.fillRoundedRectangle (r.withWidth (5), 2.5f);
        if (armed)
            g.drawRoundedRectangle (r.reduced (0.5f), 6, 1);
        auto area = getLocalBounds().withTrimmedLeft (14).withTrimmedRight (4);
        g.setColour (text);
        g.setFont (font (15, true));
        g.drawFittedText (laneName (lane), area.removeFromTop (getHeight() / 2).withRight (mute.getX() - 4), juce::Justification::centredLeft, 1, 0.75f);
        g.setColour (dim);
        g.setFont (font (13));
        g.drawFittedText (under, area.withRight (level.isVisible() ? level.getX() - 4 : bin.getX() - 4), juce::Justification::centredLeft, 1, 0.8f);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (6, 5);
        level.setVisible (getWidth() >= 220);
        if (level.isVisible())
        {
            auto top = r.removeFromTop (28);
            bin.setBounds (top.removeFromRight (32));
            top.removeFromRight (5);
            mute.setBounds (top.removeFromRight (32));
            level.setBounds (r.removeFromRight (120));
            return;
        }
        auto right = r.removeFromRight (30); // phones: one above the other
        mute.setBounds (right.removeFromTop (26));
        bin.setBounds (right.removeFromBottom (26));
    }

    PracticeHost& host;
    const int lane;
    std::atomic<float>& gain;
    std::atomic<bool>& muted;
    juce::TextButton mute;
    IconButton bin { Glyph::trash };
    juce::Slider level { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    juce::String under;
    bool armed = false;
};

/** The ruler and the lanes. A click goes there, a drag marks a part (the loop). */
struct TimeLine : juce::Component, private juce::ScrollBar::Listener
{
    static constexpr float maxZoom = 64;

    explicit TimeLine (PracticeHost& h) : host (h), player (h.practice.player)
    {
        for (int lane = 0; lane < numLanes; ++lane)
            addAndMakeVisible (heads.add (new LaneHead (host, lane)));
        bar.setAutoHide (false);
        bar.setColour (juce::ScrollBar::thumbColourId, dim.withAlpha (0.6f));
        bar.addListener (this);
        addAndMakeVisible (bar);
        setViewportIgnoreDragFlag (true);
        setTitle (tr (u8"타임라인", u8"Time line"));
    }
    static int height() { return rulerHeight + numLanes * (laneHeight + laneGap) + barHeight; }

    double whole() const // what the width shows at zoom 1
    {
        const auto end = juce::jmax (player.totalLength(), player.position());
        return end > 0 ? juce::jmax (4.0, end * (host.practice.recorder.isRecording() ? 1.15 : 1.01)) : 30.0;
    }
    double visible() const { return whole() / zoom; }
    juce::Rectangle<int> lanes() const { return getLocalBounds().withTrimmedLeft (headWidth() + 8).withTrimmedBottom (barHeight); }
    int headWidth() const { return getWidth() < 640 ? 132 : 250; }
    float x (double seconds) const { return (float) lanes().getX() + (float) ((seconds - from) / visible()) * (float) lanes().getWidth(); }
    double secondsAt (float px) const { return juce::jlimit (0.0, whole(), from + (double) (px - (float) lanes().getX()) / juce::jmax (1, lanes().getWidth()) * visible()); }
    juce::Rectangle<int> row (int lane) const { return lanes().withTrimmedTop (rulerHeight + lane * (laneHeight + laneGap)).withHeight (laneHeight); }

    void setZoom (float z, std::optional<double> around = {})
    {
        const auto middle = around.value_or (juce::jlimit (from, from + visible(), player.position()));
        const auto share = (middle - from) / visible();
        zoom = juce::jlimit (1.0f, maxZoom, z);
        setFrom (middle - share * visible());
        if (onZoom != nullptr)
            onZoom();
    }
    void setFrom (double f)
    {
        from = juce::jlimit (0.0, juce::jmax (0.0, whole() - visible()), f);
        bar.setRangeLimits (0, whole(), juce::dontSendNotification);
        bar.setCurrentRange (from, visible(), juce::dontSendNotification);
        repaint();
    }

    void refresh()
    {
        for (auto* h : heads)
            h->refresh();
        if (player.files() != songShown || player.length() != songLength)
        {
            songShown = player.files();
            songLength = player.length();
            songPeaks = player.overview (1 << 14);
            repaint();
        }
        for (int lane = 0; lane < Player::numGuitars; ++lane)
        {
            const auto t = player.take (lane);
            const auto key = t ? t->file.getFullPathName() + juce::String (t->start) + " " + juce::String (t->length) : juce::String();
            if (key != takeShown[(size_t) lane])
            {
                takeShown[(size_t) lane] = key;
                takePeaks[(size_t) lane] = player.takeOverview (lane, 1 << 13);
                repaint();
            }
        }
        const auto at = player.position();
        // Turn the page when the line leaves it, unless the view was just moved by hand
        if (player.isPlaying() && ! isMouseButtonDown (true) && zoom > 1 && (at > from + visible() * 0.98 || at < from))
            setFrom (at - visible() * 0.05);
        const auto state = juce::String (x (at), 1) + " " + juce::String (whole()) + " " + juce::String (player.loopStartSeconds()) + " " + juce::String (player.loopEndSeconds())
                         + " " + juce::String (player.laneBeingRecorded()) + " " + juce::String (player.pace()) + " " + juce::String (host.armedGuitar) + juce::String ((int) player.songMuted.load())
                         + juce::String ((int) player.guitars[0].muted.load()) + juce::String ((int) player.guitars[1].muted.load());
        if (state != shown)
        {
            shown = state;
            setFrom (from);
        }
    }

    void drawClip (juce::Graphics& g, int lane, double start, double length, const std::vector<float>& peaks, const juce::String& name, bool audible) const
    {
        const auto r = row (lane).toFloat();
        const auto left = x (start), right = x (start + length);
        if (length <= 0 || right < r.getX() || left > r.getRight())
            return;
        const auto colour = laneColour (lane).withMultipliedAlpha (audible ? 1.0f : 0.4f);
        const auto clip = juce::Rectangle<float>::leftTopRightBottom (left, r.getY(), juce::jmax (left + 2, right), r.getBottom());
        g.setColour (colour.withMultipliedAlpha (0.22f));
        g.fillRoundedRectangle (clip, 4);
        g.setColour (colour.withMultipliedAlpha (0.8f));
        g.drawRoundedRectangle (clip.reduced (0.5f), 4, 1);
        const auto area = clip.withTrimmedTop (18).reduced (0, 2);
        const auto first = (int) juce::jmax (r.getX(), left), last = (int) juce::jmin (r.getRight(), right);
        g.setColour (colour);
        if (! peaks.empty())
            for (int px = first; px < last; ++px)
            {
                const auto share = [&] (int p) { return juce::jlimit (0, (int) peaks.size() - 1, (int) (((float) p - left) / (right - left) * (float) peaks.size())); };
                auto peak = 0.0f;
                for (int i = share (px); i <= juce::jmax (share (px), share (px + 1) - 1); ++i)
                    peak = juce::jmax (peak, peaks[(size_t) i]);
                const auto h = juce::jmax (1.0f, juce::jmin (1.0f, peak) * area.getHeight());
                g.fillRect ((float) px, area.getCentreY() - h / 2, 1.0f, h);
            }
        g.setColour (text.withAlpha (audible ? 0.9f : 0.5f));
        g.setFont (font (12.5f));
        g.drawText (name, juce::Rectangle<float>::leftTopRightBottom ((float) first + 6, r.getY() + 1, (float) last - 4, r.getY() + 18), juce::Justification::centredLeft);
    }

    void paint (juce::Graphics& g) override
    {
        const auto all = lanes();
        g.saveState();
        g.reduceClipRegion (all);
        for (int lane = 0; lane < numLanes; ++lane)
        {
            g.setColour (background);
            g.fillRoundedRectangle (row (lane).toFloat(), 4);
        }
        // The ruler: lines as close as their times can be read
        double step = 300;
        for (auto s : { 120.0, 60.0, 30.0, 15.0, 10.0, 5.0, 2.0, 1.0 })
            if (s / visible() * all.getWidth() >= 64)
                step = s;
        g.setFont (font (12.5f));
        for (auto t = std::floor (from / step) * step; t <= from + visible(); t += step)
        {
            g.setColour (outline.withAlpha (0.6f));
            g.fillRect (x (t), (float) rulerHeight - 6, 1.0f, (float) all.getHeight());
            g.setColour (dim);
            g.drawText (clock (t), juce::Rectangle<float> (x (t) + 4, 0, 60, (float) rulerHeight - 4), juce::Justification::centredLeft);
        }
        if (player.hasLoop())
        {
            const auto marked = juce::Rectangle<float>::leftTopRightBottom (x (player.loopStartSeconds()), 0, x (player.loopEndSeconds()), (float) all.getBottom());
            g.setColour (accent.withAlpha (0.16f));
            g.fillRect (marked);
            g.setColour (accent);
            g.fillRect (marked.withHeight (3));
        }

        const auto recordingTo = host.practice.recorder.isRecording() ? player.laneBeingRecorded() : -1;
        drawClip (g, songLane, 0, songLength, songPeaks, songShown.size() == 1 ? songShown[0].getFileName() : tr (u8"트랙 %1개", u8"%1 tracks").replace ("%1", juce::String (songShown.size())), ! player.songMuted);
        for (int lane = 0; lane < Player::numGuitars; ++lane)
        {
            if (lane == recordingTo)
            {
                const auto start = host.practice.takeStart.load();
                drawClip (g, lane, start, player.position() - start, host.livePeaks, tr (u8"녹음 중", u8"Recording"), true);
            }
            else if (const auto t = player.take (lane))
                drawClip (g, lane, t->start, t->length, takePeaks[(size_t) lane], t->file.getParentDirectory().getFileName(), ! player.guitars[(size_t) lane].muted && std::abs (t->speed - player.pace()) < 1.0e-4f);
            else
            {
                g.setColour (dim.withAlpha (0.8f));
                g.setFont (font (13));
                g.drawFittedText (host.armedGuitar == lane ? tr (u8"녹음을 누르면 여기에 녹음됩니다", u8"Press record to record here") : tr (u8"%1을 고르고 녹음을 누르세요", u8"Choose %1 and press record").replace ("%1", laneName (lane)),
                                  row (lane).reduced (8, 0), juce::Justification::centred, 2, 0.8f);
            }
        }
        if (songShown.isEmpty())
        {
            g.setColour (dim.withAlpha (0.8f));
            g.setFont (font (13));
            g.drawFittedText (tr (u8"곡을 열거나 끌어 놓으세요. 없어도 녹음할 수 있습니다.", u8"Open a song or drop it here. You can record without one, too."), row (songLane).reduced (8, 0), juce::Justification::centred, 2, 0.8f);
        }
        const auto line = x (player.position());
        g.setColour (danger);
        g.fillRect (line - 0.75f, 8.0f, 1.5f, (float) all.getHeight());
        juce::Path head;
        head.addTriangle (line - 6, 2, line + 6, 2, line, 12);
        g.fillPath (head);
        g.restoreState();
    }

    void resized() override
    {
        for (int lane = 0; lane < numLanes; ++lane)
            heads[lane]->setBounds (row (lane).withX (0).withWidth (headWidth()));
        bar.setBounds (getLocalBounds().removeFromBottom (barHeight).withTrimmedLeft (headWidth() + 8));
        setFrom (from);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.getMouseDownX() >= lanes().getX() && player.totalLength() > 0 && std::abs (e.getDistanceFromDragStartX()) >= 6)
        {
            const auto end = player.totalLength();
            player.setLoop (juce::jmin (end, secondsAt ((float) juce::jmin (e.getMouseDownX(), e.x))), juce::jmin (end, secondsAt ((float) juce::jmax (e.getMouseDownX(), e.x))));
        }
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.getMouseDownX() < lanes().getX() || std::abs (e.getDistanceFromDragStartX()) >= 6)
            return;
        if (player.totalLength() > 0)
            player.seek (secondsAt ((float) e.x));
        else if (row (songLane).contains (e.getPosition()))
            host.openSongs();
    }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (e.mods.isCommandDown() || e.mods.isCtrlDown())
            setZoom (zoom * std::exp (w.deltaY * 1.5f), secondsAt ((float) e.x));
        else if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
            setFrom (from - (w.deltaX != 0 ? w.deltaX : w.deltaY) * visible() * 0.5);
        else
            Component::mouseWheelMove (e, w); // the page's
    }
    void scrollBarMoved (juce::ScrollBar*, double start) override { setFrom (start); }

    PracticeHost& host;
    Player& player;
    juce::OwnedArray<LaneHead> heads;
    juce::ScrollBar bar { false };
    float zoom = 1;
    double from = 0;
    std::function<void()> onZoom;
    juce::Array<juce::File> songShown;
    double songLength = 0;
    std::vector<float> songPeaks;
    std::array<juce::String, Player::numGuitars> takeShown;
    std::array<std::vector<float>, Player::numGuitars> takePeaks;
    juce::String shown;
};

struct RecordingPage : PracticePanel::Page
{
    explicit RecordingPage (PracticeHost& h) : Page (h), player (h.practice.player), transport (h), line (h)
    {
        time.justification = juce::Justification::centredLeft;
        whole.justification = juce::Justification::centredLeft;
        zoom.setRange (0, 1);
        zoom.setColour (juce::Slider::thumbColourId, text);
        zoom.setColour (juce::Slider::trackColourId, raised);
        zoom.setColour (juce::Slider::backgroundColourId, raised);
        zoom.setTitle (tr (u8"확대", u8"Zoom"));
        zoom.setTooltip (tr (u8"확대 (Ctrl+휠)", u8"Zoom (Ctrl+wheel)"));
        zoom.onValueChange = [this] { line.setZoom (std::pow (TimeLine::maxZoom, (float) zoom.getValue())); };
        line.onZoom = [this] { zoom.setValue (std::log (line.zoom) / std::log (TimeLine::maxZoom), juce::dontSendNotification); };
        for (auto [b, words, title, step] : { std::tuple { &out, "-", tr (u8"축소", u8"Zoom out"), 0.5f }, { &in, "+", tr (u8"확대", u8"Zoom in"), 2.0f } })
        {
            b->setButtonText (words);
            b->setTitle (title);
            b->setTooltip (title);
            b->onClick = [this, step = step] { line.setZoom (line.zoom * step); };
        }
        fit.setButtonText (tr (u8"전체", u8"Fit"));
        fit.setTooltip (tr (u8"처음부터 끝까지 보기", u8"Show it from start to end"));
        fit.onClick = [this] { line.setZoom (1); };

        exportAll.setButtonText (tr (u8"전체 내보내기…", u8"Export all…"));
        exportAll.setTooltip (tr (u8"기타와 백킹트랙을 들리는 그대로 WAV 한 파일로", u8"Guitars and backing track in one WAV, as they are heard"));
        exportAll.onClick = [this] { save (0, player.totalLength()); };
        exportPart.setButtonText (tr (u8"선택 구간 내보내기…", u8"Export selection…"));
        exportPart.setTooltip (tr (u8"타임라인에서 끌어 고른 구간만", u8"Only the part marked by dragging on the time line"));
        exportPart.onClick = [this] { save (player.loopStartSeconds(), juce::jmin (player.loopEndSeconds(), player.totalLength())); };
        clearPart.setButtonText (tr (u8"선택 해제", u8"Clear selection"));
        clearPart.onClick = [this] { player.clearLoop(); };
        reveal.setButtonText (tr (u8"폴더 열기", u8"Show folder"));
        reveal.onClick = [this] { host.lastTake.revealToUser(); };
        loadMix.setButtonText (tr (u8"백킹트랙으로 열기", u8"Open as backing track"));
        loadMix.setTooltip (tr (u8"마지막 녹음의 Mix.wav를 백킹트랙으로", u8"The last take's Mix.wav becomes the backing track"));
        loadMix.onClick = [this] { host.load ({ host.lastTake.getChildFile ("Mix.wav") }); };
       #if JUCE_IOS
        const auto where = tr (u8"파일 앱의 Pedalo › Recordings", u8"Pedalo › Recordings in the Files app");
       #else
        const auto where = host.newTake().getParentDirectory().getFullPathName();
       #endif
        info.setText (tr (u8"끌어서 구간을 고르면 반복하며, 녹음 중에는 반복하지 않습니다. 같은 레인에 다시 녹음하면 화면의 테이크만 바뀌고 이전 파일은 남습니다. 녹음마다 Guitar.wav, DI.wav, Backing.wav, Mix.wav를 저장합니다: ",
                          u8"Drag to mark a part: it loops, except while recording. Recording to a lane again replaces the take you see; the files of the old one stay. Each take is saved as Guitar.wav, DI.wav, Backing.wav and Mix.wav in: ")
                      + where);
        show (time, whole, transport.rewind, transport.play, transport.record, transport.stop, out, zoom, in, fit, line, exportAll, exportPart, clearPart, loadMix, info);
       #if ! (JUCE_IOS || JUCE_ANDROID) // revealToUser() does nothing there
        addAndMakeVisible (reveal);
       #endif
    }

    void save (double from, double to)
    {
        host.exportTo ("Pedalo mix.wav", [&p = player, from, to] (const juce::File& f, std::function<void (juce::String)> done) { p.exportTimeline (f, from, to, std::move (done)); });
    }

    int layout (int width) override
    {
        Cursor c (width, 1600);
        const auto narrow = c.w < 640;
        auto row = c.take (40, narrow ? 8 : 12);
        time.setBounds (row.removeFromLeft (100));
        whole.setBounds (row.removeFromLeft (64).withTrimmedTop (3));
        auto zoomRow = narrow ? c.take (36, 10) : row.removeFromRight (250);
        for (auto* b : { &transport.rewind, &transport.play, &transport.record, &transport.stop })
        {
            b->setBounds (row.removeFromLeft (narrow ? 38 : 52));
            row.removeFromLeft (4);
        }
        fit.setBounds (zoomRow.removeFromRight (56));
        zoomRow.removeFromRight (6);
        in.setBounds (zoomRow.removeFromRight (34));
        out.setBounds (zoomRow.removeFromLeft (34));
        zoom.setBounds (zoomRow);
        line.setBounds (c.take (TimeLine::height(), 12));

        std::vector<std::pair<juce::Button*, int>> buttons { { &exportAll, 140 }, { &exportPart, 170 }, { &clearPart, 130 }, { &loadMix, 190 } };
       #if ! (JUCE_IOS || JUCE_ANDROID)
        buttons.push_back ({ &reveal, 120 });
       #endif
        const juce::Rectangle<int> area (c.x, c.y, c.w, 0);
        int x = area.getX();
        for (auto [b, w] : buttons)
        {
            if (x > area.getX() && x + w > area.getRight())
            {
                x = area.getX();
                c.y += 42;
            }
            b->setBounds (x, c.y, juce::jmin (w, c.w), 36);
            x += w + 8;
        }
        c.y += 46;
        info.setBounds (c.take (info.heightFor (c.w), 6));
        return c.y + 4;
    }

    void refresh() override
    {
        transport.refresh();
        line.refresh();
        const auto at = player.position();
        time.setText (juce::String ((int) at / 60).paddedLeft ('0', 2) + ":" + juce::String (std::fmod (std::floor (at * 10) / 10, 60.0), 1).paddedLeft ('0', 4));
        whole.setText ("/ " + clock (player.totalLength()));
        const auto recording = host.practice.recorder.isRecording(), any = player.totalLength() > 0 && ! recording;
        exportAll.setEnabled (any);
        exportPart.setEnabled (any && player.hasLoop());
        clearPart.setEnabled (player.hasLoop());
        reveal.setEnabled (host.lastTake.isDirectory());
        loadMix.setEnabled (host.mixReady && ! recording);
    }

    Player& player;
    Note time { 25.0f, text }, whole { 15.0f }, info { 13.0f };
    Transport transport;
    juce::TextButton out, in, fit, exportAll, exportPart, clearPart, reveal, loadMix;
    juce::Slider zoom { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    TimeLine line;
};
}

std::unique_ptr<PracticePanel::Page> makeRecordingPage (PracticeHost& h) { return std::make_unique<RecordingPage> (h); }
