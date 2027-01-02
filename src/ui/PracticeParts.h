#pragma once
#include "PracticePanel.h"

/** Pieces that the practice pages, the recording time line and the tools around the chain have in common. */
namespace parts
{
using namespace style;

inline juce::String clock (double seconds)
{
    const auto s = juce::jmax (0, (int) seconds);
    return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
}

/** Wrapped text that knows how tall it is. */
struct Note : juce::Component
{
    explicit Note (float size = 13.5f, juce::Colour c = dim, bool isBold = false) : height (size), colour (c), bold (isBold) { setInterceptsMouseClicks (false, false); }
    void setText (const juce::String& t)
    {
        if (t != text)
        {
            text = t;
            setTitle (t); // for screen readers
            repaint();
        }
    }
    void setInk (juce::Colour c)
    {
        if (c != colour)
        {
            colour = c;
            repaint();
        }
    }
    juce::AttributedString attributed() const
    {
        juce::AttributedString a;
        a.setJustification (justification);
        a.append (text, font (height, bold), colour);
        return a;
    }
    int heightFor (int width) const
    {
        if (text.isEmpty())
            return 0;
        juce::TextLayout layout;
        layout.createLayout (attributed(), (float) width);
        return (int) std::ceil (layout.getHeight()) + 2;
    }
    void paint (juce::Graphics& g) override { attributed().draw (g, getLocalBounds().toFloat()); }

    juce::String text;
    float height;
    juce::Colour colour;
    bool bold;
    juce::Justification justification = juce::Justification::topLeft;
};

struct SliderRow : juce::Component
{
    SliderRow (double lo, double hi, double step, const juce::String& suffix, double mid = 0)
    {
        slider.setRange (lo, hi, step);
        if (mid != 0)
            slider.setSkewFactorFromMidPoint (mid);
        slider.setTextValueSuffix (suffix);
        slider.setNumDecimalPlacesToDisplay (step < 1 ? 1 : 0);
        slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 76, 26);
        slider.setColour (juce::Slider::thumbColourId, accent);
        slider.setColour (juce::Slider::trackColourId, accent.withAlpha (0.55f));
        slider.setColour (juce::Slider::backgroundColourId, raised);
        slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        slider.setViewportIgnoreDragFlag (true); // a finger moving the slider must not also scroll the page
        caption.justification = juce::Justification::centredLeft;
        addAndMakeVisible (caption);
        addAndMakeVisible (slider);
    }
    void setCaption (const juce::String& t)
    {
        caption.setText (t);
        slider.setTitle (t);
    }
    void resized() override
    {
        auto r = getLocalBounds();
        caption.setBounds (r.removeFromLeft (juce::jmin (110, r.getWidth() / 4)));
        slider.setBounds (r);
    }

    Note caption { 14.0f, text };
    juce::Slider slider { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
};

/** A large button whose words and colour say what the next press does. */
struct BigButton : juce::Button
{
    BigButton() : Button ({}) {}
    void set (const juce::String& main, const juce::String& under, juce::Colour c)
    {
        if (main == getButtonText() && under == small && c == fill)
            return;
        setButtonText (main);
        setTitle (main);
        small = under;
        fill = c;
        repaint();
    }
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour ((down ? fill.brighter (0.2f) : over ? fill.brighter (0.08f) : fill).withMultipliedAlpha (isEnabled() ? 1.0f : 0.5f));
        g.fillRoundedRectangle (r, 10);
        g.setColour (hasKeyboardFocus (true) ? accent : outline);
        g.drawRoundedRectangle (r, 10, 1);
        const auto ink = fill == raised ? style::text : background; // dark words on the bright colours
        auto area = getLocalBounds().reduced (12, 6);
        if (small.isNotEmpty())
        {
            g.setColour (ink.withAlpha (0.8f));
            g.setFont (font (14));
            g.drawText (small, area.removeFromBottom (area.getHeight() / 3), juce::Justification::centredTop);
        }
        g.setColour (ink);
        g.setFont (font (22, true));
        g.drawText (getButtonText(), area, juce::Justification::centred);
    }
    juce::String small;
    juce::Colour fill = raised;
};

/** Goes down a column, which stays in the middle of pages wider than it needs. */
struct Cursor
{
    Cursor (int left, int top, int width) : x (left), y (top), w (width) {}
    Cursor (int pageWidth, int most) : Cursor ((pageWidth - juce::jmin (most, pageWidth - 28)) / 2, 14, juce::jmin (most, pageWidth - 28)) {}
    int x, y, w;
    juce::Rectangle<int> take (int h, int after = 8)
    {
        const juce::Rectangle<int> r (x, y, w, h);
        y += h + after;
        return r;
    }
};

/** The song's peaks, filled up to where it is, and below them a bar whose handle can be dragged to go elsewhere.
    Dragging over the peaks sets the loop, and dragging one of its ends moves that. */
struct Wave : juce::Component
{
    static constexpr int barHeight = 20;

    explicit Wave (Player& p) : player (p) { setViewportIgnoreDragFlag (true); }

    void refresh()
    {
        if (player.files() != shownFiles || player.length() != shownLength)
        {
            shownFiles = player.files();
            shownLength = player.length();
            peaks = player.overview (1024); // once per song: it reads every frame
            pendingA = -1;
            repaint();
        }
        const auto state = juce::String (x (player.position())) + " " + juce::String (player.loopStartSeconds()) + " " + juce::String (player.loopEndSeconds()) + " " + juce::String (pendingA);
        if (state != shown)
        {
            shown = state;
            repaint();
        }
    }
    float x (double seconds) const { return shownLength > 0 ? (float) (seconds / shownLength) * (float) getWidth() : 0.0f; }
    double secondsAt (float px) const { return juce::jlimit (0.0, shownLength, (double) px / juce::jmax (1, getWidth()) * shownLength); }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        const auto bar = shownLength > 0 ? r.removeFromBottom ((float) barHeight) : juce::Rectangle<float>();
        g.setColour (raised);
        g.fillRoundedRectangle (r, 6);
        if (shownLength <= 0)
        {
            g.setColour (dim);
            g.setFont (font (13.5f));
            g.drawFittedText (tr (u8"곡을 열면 여기에 파형이 나옵니다.", u8"Open a song to see it here."), getLocalBounds().reduced (10), juce::Justification::centred, 2);
            return;
        }
        if (player.hasLoop())
        {
            g.setColour (accent.withAlpha (0.18f));
            const auto a = x (player.loopStartSeconds()), b = x (player.loopEndSeconds());
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (a, r.getY(), b, r.getBottom()));
            g.setColour (accent);
            g.fillRect (a - 1, r.getY(), 2.0f, r.getHeight());
            g.fillRect (b - 1, r.getY(), 2.0f, r.getHeight());
        }
        const auto at = juce::jlimit (0.0f, r.getRight(), x (dragged >= 0 ? dragged : player.position()));
        const auto mid = r.getCentreY(), half = r.getHeight() / 2 - 4;
        for (int px = 0; px < getWidth(); ++px)
        {
            const auto peak = peaks.empty() ? 0.0f : juce::jmin (1.0f, peaks[(size_t) px * peaks.size() / (size_t) getWidth()]);
            g.setColour ((float) px < at ? accent : dim.withAlpha (0.8f));
            g.fillRect ((float) px, mid - peak * half, 1.0f, juce::jmax (1.0f, 2 * peak * half));
        }
        if (pendingA >= 0)
        {
            g.setColour (accent);
            g.fillRect (x (pendingA) - 1, r.getY(), 2.0f, r.getHeight());
        }
        if (r.getHeight() >= 60) // flags on the ends of the loop
        {
            const auto flag = [&] (double seconds, const char* name, bool toTheRight)
            {
                const auto box = juce::Rectangle<float> (x (seconds) - (toTheRight ? 0.0f : 16.0f), r.getY(), 16, 16);
                g.setColour (accent);
                g.fillRect (box);
                g.setColour (background);
                g.setFont (font (12, true));
                g.drawText (name, box, juce::Justification::centred);
            };
            if (pendingA >= 0)
                flag (pendingA, "A", true);
            else if (player.hasLoop())
            {
                flag (player.loopStartSeconds(), "A", true);
                flag (player.loopEndSeconds(), "B", false);
            }
        }
        g.setColour (text);
        g.fillRect (at - 1, r.getY(), 2.0f, r.getHeight());

        const auto line = bar.withSizeKeepingCentre (bar.getWidth(), 4);
        g.setColour (outline);
        g.fillRoundedRectangle (line, 2);
        g.setColour (accent);
        g.fillRoundedRectangle (line.withRight (at), 2);
        const auto radius = dragged >= 0 ? 8.0f : 7.0f;
        g.fillEllipse (juce::Rectangle<float> (radius * 2, radius * 2).withCentre ({ juce::jlimit (radius, juce::jmax (radius, r.getRight() - radius), at), bar.getCentreY() }));
    }
    bool isOnBar (const juce::MouseEvent& e) const { return shownLength > 0 && e.getMouseDownY() >= getHeight() - barHeight; }
    /** The end of the loop under a point: 1 for A, 2 for B, 0 for neither. */
    int endAt (juce::Point<int> p) const
    {
        if (shownLength <= 0 || ! player.hasLoop() || p.y >= getHeight() - barHeight)
            return 0;
        const auto a = std::abs (x (player.loopStartSeconds()) - (float) p.x), b = std::abs (x (player.loopEndSeconds()) - (float) p.x);
        return juce::jmin (a, b) > 7 ? 0 : a < b ? 1 : 2;
    }
    void mouseMove (const juce::MouseEvent& e) override
    {
        setMouseCursor (shownLength > 0 && e.y >= getHeight() - barHeight ? juce::MouseCursor::PointingHandCursor : endAt (e.getPosition()) != 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        held = endAt (e.getPosition());
        if (isOnBar (e))
            dragTo (e);
    }
    /** The sound follows at once while paused, and when the handle is let go while playing: a jump per pixel would only crackle. */
    void dragTo (const juce::MouseEvent& e)
    {
        dragged = secondsAt ((float) e.x);
        if (! player.isPlaying())
            player.seek (dragged);
        repaint();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (isOnBar (e))
            return dragTo (e);
        if (held != 0)
        {
            const auto to = secondsAt ((float) e.x), a = player.loopStartSeconds(), b = player.loopEndSeconds();
            if (held == 1 ? to < b - 0.1 : to > a + 0.1)
                player.setLoop (held == 1 ? to : a, held == 1 ? b : to);
            return repaint();
        }
        if (shownLength <= 0 || std::abs (e.getDistanceFromDragStartX()) < 6)
            return;
        const auto a = secondsAt ((float) juce::jmin (e.getMouseDownX(), e.x)), b = secondsAt ((float) juce::jmax (e.getMouseDownX(), e.x));
        player.setLoop (a, b);
        pendingA = -1;
        repaint();
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (isOnBar (e))
        {
            player.seek (secondsAt ((float) e.x));
            dragged = -1;
            repaint();
            return;
        }
        if (std::exchange (held, 0) != 0 && e.mouseWasDraggedSinceMouseDown())
            return;
        if (shownLength > 0 && std::abs (e.getDistanceFromDragStartX()) < 6)
            player.seek (secondsAt ((float) e.x));
        else if (shownLength <= 0 && onEmptyClick != nullptr)
            onEmptyClick();
    }

    Player& player;
    std::function<void()> onEmptyClick;
    std::vector<float> peaks;
    juce::Array<juce::File> shownFiles;
    double shownLength = 0, pendingA = -1; // pendingA: a loop start waiting for its end
    int held = 0;        // the end of the loop that is being dragged, as of endAt()
    double dragged = -1; // where the handle is held, in seconds
    juce::String shown;
};

struct Bar : juce::Component
{
    void set (float f, juce::Colour c)
    {
        if (std::abs (f - fraction) > 0.002f || c != colour)
        {
            fraction = f;
            colour = c;
            repaint();
        }
    }
    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (raised);
        g.fillRoundedRectangle (r, r.getHeight() / 2);
        g.setColour (colour);
        g.fillRoundedRectangle (r.withWidth (juce::jmax (r.getHeight(), r.getWidth() * juce::jlimit (0.0f, 1.0f, fraction))), r.getHeight() / 2);
    }
    float fraction = 0;
    juce::Colour colour = accent;
};

inline void setLevel (SliderRow& row, std::atomic<float>& gain)
{
    row.slider.setValue (gain.load(), juce::dontSendNotification);
    row.slider.setDoubleClickReturnValue (true, 0);
    row.slider.onValueChange = [&row, &gain] { gain = (float) row.slider.getValue(); };
}

enum class Glyph { rewind, play, pause, record, stop, expand, trash, back, ahead };

/** A button with a drawing; its words are for the tooltip and screen readers. */
struct IconButton : juce::Button
{
    explicit IconButton (Glyph g, juce::Colour c = style::text) : Button ({}), glyph (g), colour (c) {}
    void set (Glyph g, const juce::String& words)
    {
        if (g == glyph && words == getTitle())
            return;
        glyph = g;
        setTitle (words);
        setTooltip (words);
        repaint();
    }
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto box = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (getToggleState() ? colour.withAlpha (0.28f) : down ? raised.brighter (0.2f) : over ? raised.brighter (0.08f) : raised);
        g.fillRoundedRectangle (box, 6);
        g.setColour (hasKeyboardFocus (true) ? accent : outline);
        g.drawRoundedRectangle (box, 6, 1);
        const auto size = juce::jmin (16.0f, box.getHeight() * 0.5f);
        const auto r = box.withSizeKeepingCentre (size, size);
        const auto at = [r] (float x, float y) { return r.getRelativePoint (x, y); };
        g.setColour (colour.withMultipliedAlpha (isEnabled() ? 1.0f : 0.35f));
        juce::Path p;
        switch (glyph)
        {
            case Glyph::rewind:
                g.fillRect (r.withWidth (size * 0.16f));
                p.addTriangle (at (1, 0), at (1, 1), at (0.2f, 0.5f));
                break;
            case Glyph::back: // two triangles
            case Glyph::ahead:
                for (auto x : { 0.0f, 0.5f })
                    if (glyph == Glyph::back)
                        p.addTriangle (at (x + 0.5f, 0.1f), at (x + 0.5f, 0.9f), at (x, 0.5f));
                    else
                        p.addTriangle (at (x, 0.1f), at (x, 0.9f), at (x + 0.5f, 0.5f));
                break;
            case Glyph::play:   p.addTriangle (at (0.12f, 0), at (0.12f, 1), at (1, 0.5f)); break;
            case Glyph::pause:
                p.addRectangle (r.withWidth (size * 0.32f).translated (size * 0.08f, 0));
                p.addRectangle (r.withWidth (size * 0.32f).translated (size * 0.60f, 0));
                break;
            case Glyph::record: p.addEllipse (r); break;
            case Glyph::stop:   p.addRoundedRectangle (r.reduced (size * 0.06f), 1.5f); break;
            case Glyph::expand: // two arrows, out to the corners
            case Glyph::trash:
            {
                if (glyph == Glyph::expand)
                    for (auto [cx, cy, d] : { std::tuple { 1.0f, 0.0f, 1.0f }, { 0.0f, 1.0f, -1.0f } })
                    {
                        p.startNewSubPath (at (cx - 0.42f * d, cy));
                        p.lineTo (at (cx, cy));
                        p.lineTo (at (cx, cy + 0.42f * d));
                        p.startNewSubPath (at (cx, cy));
                        p.lineTo (at (cx - 0.40f * d, cy + 0.40f * d));
                    }
                else
                {
                    for (auto [x1, y1, x2, y2] : { std::tuple { 0.05f, 0.2f, 0.95f, 0.2f }, { 0.36f, 0.02f, 0.64f, 0.02f }, { 0.4f, 0.42f, 0.4f, 0.8f }, { 0.6f, 0.42f, 0.6f, 0.8f } })
                    {
                        p.startNewSubPath (at (x1, y1));
                        p.lineTo (at (x2, y2));
                    }
                    p.startNewSubPath (at (0.16f, 0.2f));
                    p.lineTo (at (0.22f, 1.0f));
                    p.lineTo (at (0.78f, 1.0f));
                    p.lineTo (at (0.84f, 0.2f));
                }
                g.strokePath (p, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                return;
            }
        }
        g.fillPath (p);
    }

    Glyph glyph;
    juce::Colour colour;
};

/** How many bars are counted before a loop, a take or a marked part begins; one setting, shown on each of their pages. */
struct CountBox : juce::ComboBox
{
    explicit CountBox (Practice& p) : practice (p)
    {
        addItem (tr (u8"카운트인 없음", u8"No count-in"), 1);
        addItem (tr (u8"카운트인 1마디", u8"Count-in: 1 bar"), 2);
        addItem (tr (u8"카운트인 2마디", u8"Count-in: 2 bars"), 3);
        setTitle (tr (u8"카운트인", u8"Count-in"));
        setTooltip (tr (u8"루퍼의 첫 녹음, 녹음, 반복 구간 재생을 박자를 센 뒤 시작합니다. 리듬이 켜져 있으면 리듬의 마디에 맞춰 셉니다",
                        u8"Counts before the looper's first take, a recording, or a marked part starts. With the rhythm running it counts along, from its next bar"));
        onChange = [this] { practice.countInBars = getSelectedId() - 1; };
        refresh();
    }
    void refresh() { setSelectedId (practice.countInBars + 1, juce::dontSendNotification); }
    Practice& practice;
};

/** The buttons that move through the song and record, the same wherever they are. */
struct Transport
{
    explicit Transport (PracticeHost& h) : host (h)
    {
        rewind.set (Glyph::rewind, tr (u8"처음으로", u8"Go to the start"));
        stop.set (Glyph::stop, tr (u8"멈추고 처음으로", u8"Stop and go to the start"));
        rewind.onClick = [this] { host.practice.player.seek (0); };
        play.onClick = [this] { host.togglePlay(); };
        record.onClick = [this] { host.toggleRecording(); };
        stop.onClick = [this] { host.stopPlaying(); };
        refresh();
    }
    void refresh()
    {
        const auto& p = host.practice.player;
        const auto recording = host.practice.recorder.isRecording();
        const auto any = p.totalLength() > 0;
        const auto playing = host.isPlaying() && ! recording;
        play.set (playing ? Glyph::pause : Glyph::play, playing ? tr (u8"일시정지", u8"Pause") : tr (u8"재생", u8"Play"));
        play.setToggleState (playing, juce::dontSendNotification);
        play.setEnabled (any && ! recording && ! host.isRendering());
        rewind.setEnabled (any && ! recording);
        stop.setEnabled (any || recording);
        record.set (Glyph::record, recording ? tr (u8"녹음 정지", u8"Stop recording") : tr (u8"녹음 시작", u8"Start recording"));
        record.setToggleState (recording, juce::dontSendNotification);
        record.setEnabled (! host.isStopping() && ! host.isRendering());
    }

    PracticeHost& host;
    IconButton rewind { Glyph::rewind }, play { Glyph::play }, record { Glyph::record, danger }, stop { Glyph::stop };
};

/** Every pattern there is, under two headings. */
struct PatternBox : juce::ComboBox
{
    explicit PatternBox (Rhythm& r) : rhythm (r)
    {
        const auto& all = Rhythm::builtIn();
        for (int i = 0; i < (int) all.size(); ++i)
        {
            if (i == 0)
                addSectionHeading (tr (u8"메트로놈", u8"Metronome"));
            else if (! all[(size_t) i].id.startsWith ("click") && all[(size_t) i - 1].id.startsWith ("click"))
                addSectionHeading (tr (u8"드럼", u8"Drums"));
            addItem (language::korean() ? all[(size_t) i].korean : all[(size_t) i].english, i + 1);
        }
        setTitle (tr (u8"패턴", u8"Pattern"));
        setTextWhenNothingSelected (tr (u8"패턴 선택", u8"Choose a pattern"));
        refresh();
        onChange = [this]
        {
            if (const auto i = getSelectedId() - 1; juce::isPositiveAndBelow (i, (int) Rhythm::builtIn().size()))
                rhythm.setPattern (Rhythm::builtIn()[(size_t) i]);
            if (onPattern != nullptr)
                onPattern();
        };
    }
    /** Follows a choice made elsewhere; returns whether there was one. */
    bool refresh()
    {
        const auto id = rhythm.pattern().id;
        if (id == shown)
            return false;
        shown = id;
        const auto& all = Rhythm::builtIn();
        for (int i = 0; i < (int) all.size(); ++i)
            if (all[(size_t) i].id == id)
                setSelectedId (i + 1, juce::dontSendNotification);
        return true;
    }

    Rhythm& rhythm;
    juce::String shown;
    std::function<void()> onPattern;
};

/** Sets the tempo to that of its presses. */
struct TapButton : juce::TextButton
{
    explicit TapButton (std::atomic<float>& b) : bpm (b)
    {
        setButtonText (tr (u8"탭", u8"Tap"));
        setTooltip (tr (u8"박자에 맞춰 여러 번 누르세요", u8"Press it a few times on the beat"));
        onClick = [this]
        {
            const auto now = juce::Time::getMillisecondCounterHiRes();
            if (! taps.empty() && now - taps.back() > 2000)
                taps.clear();
            taps.push_back (now);
            if (taps.size() > 5)
                taps.erase (taps.begin());
            if (taps.size() >= 2)
                bpm = (float) juce::jlimit (30.0, 300.0, std::round (60000.0 * (double) (taps.size() - 1) / (taps.back() - taps.front())));
        };
    }
    std::atomic<float>& bpm;
    std::vector<double> taps;
};

/** The plate that belongs together lies on, with an optional heading. */
inline void paintCard (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& heading = {})
{
    if (area.isEmpty())
        return;
    const auto r = area.toFloat().reduced (0.5f);
    g.setColour (background.withAlpha (0.55f));
    g.fillRoundedRectangle (r, 10);
    g.setColour (outline.withAlpha (0.7f));
    g.drawRoundedRectangle (r, 10, 1);
    g.setColour (dim);
    g.setFont (font (13, true));
    g.drawText (heading, area.reduced (14, 0).withHeight (34), juce::Justification::centredLeft);
}

/** Shows a value that other controls change as well. */
inline void follow (juce::Slider& s, double value)
{
    if (! s.isMouseButtonDown() && std::abs (s.getValue() - value) > 0.05)
        s.setValue (value, juce::dontSendNotification);
}
}

//==============================================================================
struct PracticePanel::Page : juce::Component
{
    explicit Page (PracticeHost& h) : host (h) {}
    /** Places everything for this width, and returns the height that takes. */
    virtual int layout (int width) = 0;
    virtual void refresh() {}
    virtual juce::PopupMenu menu() { return {}; }
    virtual bool drop (const juce::Array<juce::File>&) { return false; } // false: songs for the backing player
    int viewHeight = 0; // what can be seen of it without scrolling; set before layout()
    void resized() override { layout (getWidth()); }
    template <typename... C>
    void show (C&... c) { (addAndMakeVisible (c), ...); }

    PracticeHost& host;
    std::function<void()> relayout;
};

/** Two guitar lanes and the backing track on one time line. */
std::unique_ptr<PracticePanel::Page> makeRecordingPage (PracticeHost&);
std::unique_ptr<PracticePanel::Page> makeBackingPage (PracticeHost&);
std::unique_ptr<PracticePanel::Page> makeLooperPage (PracticeHost&);
/** Backing tracks from the web and from files, with a fretboard for their keys. */
std::unique_ptr<PracticePanel::Page> makeJamPage (PracticeHost&);
