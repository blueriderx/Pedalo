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
            now = recording && p.laneBeingRecorded() == lane && host.practice.recorder.isWaiting() ? tr (u8"카운트인", u8"Count-in")
                : recording && p.laneBeingRecorded() == lane && host.punchNow() && p.position() < host.punchNow()->from ? tr (u8"곧 녹음", u8"Get ready")
                : recording && p.laneBeingRecorded() == lane ? tr (u8"녹음 중 ", u8"Recording ") + clock (host.practice.recorder.seconds())
                : t && p.laneReamped() == lane ? tr (u8"리앰프로 듣는 중", u8"Through the chain")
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
            if (const auto part = host.punchNow(); lane == recordingTo && part)
            {
                if (const auto t = player.take (lane))
                    drawClip (g, lane, t->start, t->length, takePeaks[(size_t) lane], t->file.getParentDirectory().getFileName(), ! player.guitars[(size_t) lane].muted);
                if (const auto to = juce::jmin (player.position(), part->to); to > part->from)
                {
                    g.setColour (background);
                    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (x (part->from), (float) row (lane).getY(), x (to), (float) row (lane).getBottom()));
                    drawClip (g, lane, part->from, to - part->from, host.livePeaks, tr (u8"펀치 인", u8"Punch-in"), true);
                }
            }
            else if (lane == recordingTo)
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

        listen.setColour (juce::TextButton::buttonOnColourId, accent);
        listen.onClick = [this] { host.listenThroughChain (player.laneReamped() != host.armedGuitar); };
        listen.setTooltip (tr (u8"재생할 때 기타 대신 녹음한 원음(DI.wav)이 지금 체인을 지나갑니다", u8"While it plays, the recorded input (DI.wav) goes through the chain as it is now, in place of your guitar"));
        render.onClick = [this] { host.isRendering() ? host.cancelRender() : host.renderTake(); };
        render.setTooltip (tr (u8"고른 레인의 테이크를 지금 체인 소리로 다시 만듭니다. 이전 파일은 남습니다", u8"Makes the chosen lane's take again with the chain as it is now. The file it had stays"));
        reampNote.justification = juce::Justification::centredLeft;
        reampNote.setText (tr (u8"기타 레인을 고르고 ‘리앰프로 듣기’를 켠 뒤 재생하세요. 들으면서 홈에서 톤을 바꾸고, 마음에 들면 적용합니다.",
                               u8"Choose a guitar lane, turn on Re-amp and press Play. Change the tone on the home view, and apply it once you like it."));
        punch.setButtonText (tr (u8"고른 구간만 녹음", u8"Record the part only"));
        punch.setColour (juce::TextButton::buttonOnColourId, accent);
        punch.setTooltip (tr (u8"켜면 고른 레인의 테이크에서 표시한 구간만 새로 녹음한 것으로 바꿉니다. 이전 파일은 남습니다", u8"When on, recording replaces only the marked part of the chosen lane's take. The files of the old one stay"));
        punch.onClick = [this] { host.punching = ! host.punching; refresh(); };
        undo.setButtonText (tr (u8"이전 테이크로", u8"Undo punch-in"));
        undo.setTooltip (tr (u8"마지막 펀치 인 전의 테이크로 되돌립니다", u8"Brings back the take as it was before the last punch-in"));
        undo.onClick = [this] { host.undoPunch(); };
        punchNote.justification = juce::Justification::centredLeft;
        more.setButtonText (tr (u8"메뉴 ▾", u8"Menu ▾"));
        more.setTooltip (tr (u8"내보내기, 선택 구간, 백킹트랙으로 열기, 폴더", u8"Export, the selection, opening a take as backing track, the folder"));
        more.onClick = [this] { menu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (more).withDeletionCheck (*this)); };
       #if JUCE_IOS
        const auto where = tr (u8"파일 앱의 Pedalo › Recordings", u8"Pedalo › Recordings in the Files app");
       #else
        const auto where = host.newTake().getParentDirectory().getFullPathName();
       #endif
        info.setText (tr (u8"끌어서 구간을 고르면 반복하며, 녹음 중에는 반복하지 않습니다. 같은 레인에 다시 녹음하면 화면의 테이크만 바뀌고 이전 파일은 남습니다. 녹음마다 Guitar.wav, DI.wav, Backing.wav, Mix.wav를 저장합니다: ",
                          u8"Drag to mark a part: it loops, except while recording. Recording to a lane again replaces the take you see; the files of the old one stay. Each take is saved as Guitar.wav, DI.wav, Backing.wav and Mix.wav in: ")
                      + where);
        show (time, whole, transport.rewind, transport.play, transport.record, transport.stop, countIn, out, zoom, in, fit, more, line, punch, undo, punchNote, listen, render, reampNote, info);
    }

    void save (double from, double to)
    {
        host.exportTo ("Pedalo mix.wav", [&p = player, from, to] (const juce::File& f, std::function<void (juce::String)> done) { p.exportTimeline (f, from, to, std::move (done)); });
    }

    int layout (int width) override
    {
        Cursor c (width, 1600);
        const auto narrow = c.w < 640, twoRows = c.w < 940;
        auto row = c.take (40, twoRows ? 8 : 12);
        time.setBounds (row.removeFromLeft (100));
        whole.setBounds (row.removeFromLeft (64).withTrimmedTop (3));
        auto zoomRow = twoRows ? c.take (36, 10) : row.removeFromRight (350);
        more.setBounds (zoomRow.removeFromRight (90));
        zoomRow.removeFromRight (10);
        for (auto* b : { &transport.rewind, &transport.play, &transport.record, &transport.stop })
        {
            b->setBounds (row.removeFromLeft (narrow ? 38 : 52));
            row.removeFromLeft (4);
        }
        if (! narrow) // else below
            countIn.setBounds (row.withTrimmedLeft (8).withTrimmedRight (12).removeFromLeft (170).reduced (0, 2));
        fit.setBounds (zoomRow.removeFromRight (56));
        zoomRow.removeFromRight (6);
        in.setBounds (zoomRow.removeFromRight (34));
        out.setBounds (zoomRow.removeFromLeft (34));
        zoom.setBounds (zoomRow);
        if (narrow)
            countIn.setBounds (c.take (36, 10));
        line.setBounds (c.take (TimeLine::height(), 12));
        const auto place = [&] (juce::Rectangle<int>& card, juce::Button& first, juce::Button& second, Note& note, int noteHeight)
        {
            const auto top = c.y;
            c.y += 34;
            const juce::Rectangle<int> inside (c.x + 12, 0, c.w - 24, 0);
            if (narrow)
            {
                first.setBounds (inside.withY (c.take (40, 8).getY()).withHeight (40));
                second.setBounds (inside.withY (c.take (40, 8).getY()).withHeight (40));
                note.setBounds (inside.withY (c.take (noteHeight, 10).getY()).withHeight (noteHeight));
            }
            else
            {
                auto r = inside.withY (c.take (40, 12).getY()).withHeight (40);
                first.setBounds (r.removeFromLeft (190));
                r.removeFromLeft (8);
                second.setBounds (r.removeFromLeft (190));
                r.removeFromLeft (14);
                note.setBounds (r);
            }
            card = { c.x, top, c.w, c.y - top };
            c.y += 12;
        };
        place (punchCard, punch, undo, punchNote, 56); // its text changes
        place (card, listen, render, reampNote, reampNote.heightFor (c.w - 24));

        info.setBounds (c.take (info.heightFor (c.w), 6));
        return c.y + 4;
    }

    void paint (juce::Graphics& g) override 
    {
        paintCard (g, punchCard, tr (u8"펀치 인", u8"Punch-in"));
        paintCard (g, card, tr (u8"리앰프", u8"Re-amp"));
    }

    void refresh() override
    {
        transport.refresh();
        line.refresh();
        const auto making = host.isRendering(), able = host.diOf (host.armedGuitar) != juce::File() && ! host.practice.recorder.isRecording();
        const auto lane = juce::String (host.armedGuitar + 1);
        listen.setButtonText (tr (u8"기타 %1 리앰프로 듣기", u8"Re-amp guitar %1").replace ("%1", lane));
        listen.setToggleState (player.laneReamped() == host.armedGuitar, juce::dontSendNotification);
        listen.setEnabled (able && ! making);
        render.setButtonText (making ? tr (u8"취소  ", u8"Cancel  ") + juce::String (juce::roundToInt (host.renderProgress() * 100)) + "%" : tr (u8"기타 %1에 이 소리 적용", u8"Apply tone to guitar %1").replace ("%1", lane));
        render.setEnabled (able || making);
        const auto recording = host.practice.recorder.isRecording();
        punch.setToggleState (host.punching, juce::dontSendNotification);
        punch.setEnabled (! recording && ! host.isStopping());
        undo.setEnabled (host.canUndoPunch());
        if (! recording && ! host.isStopping())
        {
            const auto problem = host.punchProblem().fromFirstOccurrenceOf (": ", false, false);
            const auto tenths = [] (double s) { return juce::String ((int) s / 60) + ":" + juce::String (std::fmod (std::floor (s * 10) / 10, 60.0), 1).paddedLeft ('0', 4); };
            punchNote.setText (problem.isNotEmpty() ? problem
                               : tr (u8"녹음을 누르면 %1~%2만 바꿉니다. ", u8"Recording replaces %1 to %2 only. ").replace ("%1", tenths (player.loopStartSeconds())).replace ("%2", tenths (player.loopEndSeconds()))
                                     + (host.practice.countInBars > 0 ? tr (u8"박자를 센 뒤 구간에서 바로 시작하고 저절로 멈춥니다.", u8"It starts there after the count-in, and stops by itself.")
                                        : player.loopStartSeconds() < 1 ? tr (u8"바로 앞이 곡의 처음입니다. 준비할 시간이 필요하면 카운트인을 켜세요.", u8"The song begins just before it: turn on the count-in if you need time to get ready.")
                                                                      : tr (u8"2초 앞에서 재생을 시작하고 저절로 멈춥니다.", u8"It plays from two seconds before, and stops by itself.")));
        }
        countIn.refresh();
        const auto at = player.position();
        const auto counted = host.countedBeat (Practice::recorderTake | Practice::songLoop);
        time.setInk (counted.isNotEmpty() ? accent : text);
        time.setText (counted.isNotEmpty() ? counted : juce::String ((int) at / 60).paddedLeft ('0', 2) + ":" + juce::String (std::fmod (std::floor (at * 10) / 10, 60.0), 1).paddedLeft ('0', 4));
        whole.setText ("/ " + clock (player.totalLength()));
    }

    juce::PopupMenu menu() override
    {
        const auto recording = host.practice.recorder.isRecording(), any = player.totalLength() > 0 && ! recording;
        juce::PopupMenu m;
        m.addItem (tr (u8"전체 내보내기…", u8"Export all…"), any, false, [this] { save (0, player.totalLength()); });
        m.addItem (tr (u8"선택 구간 내보내기…", u8"Export selection…"), any && player.hasLoop(), false, [this] { save (player.loopStartSeconds(), juce::jmin (player.loopEndSeconds(), player.totalLength())); });
        m.addItem (tr (u8"선택 해제", u8"Clear selection"), player.hasLoop(), false, [this] { player.clearLoop(); });
        m.addSeparator();
        m.addItem (tr (u8"기타 %1에 녹음 불러오기…", u8"Open a recording on guitar %1…").replace ("%1", juce::String (host.armedGuitar + 1)), ! recording && ! host.isRendering(), false, [this] { host.openTake(); });
        m.addItem (tr (u8"백킹트랙으로 열기", u8"Open as backing track"), host.mixReady && ! recording, false, [this] { host.load ({ host.lastTake.getChildFile ("Mix.wav") }); });
       #if ! (JUCE_IOS || JUCE_ANDROID) // revealToUser() does nothing there
        m.addItem (tr (u8"폴더 열기", u8"Show folder"), host.lastTake.isDirectory(), false, [this] { host.lastTake.revealToUser(); });
       #endif
        return m;
    }

    Player& player;
    Note time { 25.0f, text }, whole { 15.0f }, info { 13.0f };
    Transport transport;
    Note reampNote { 13.5f };
    Note punchNote { 13.5f };
    juce::Rectangle<int> card, punchCard;
    juce::TextButton out, in, fit, more, listen, render, punch, undo;
    juce::Slider zoom { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    CountBox countIn { host.practice };
    TimeLine line;
};
}

std::unique_ptr<PracticePanel::Page> makeRecordingPage (PracticeHost& h) { return std::make_unique<RecordingPage> (h); }
