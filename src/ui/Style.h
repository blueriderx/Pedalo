#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "Language.h"
#include "Skin.h"
#include "engine/Block.h"

namespace style
{
inline const juce::Colour background { 0xff15171a }, panel { 0xff202429 }, raised { 0xff2b3037 }, outline { 0xff3a4149 },
                          text { 0xffe9ecef }, dim { 0xff9aa4ae }, accent { 0xfff2a33c }, danger { 0xffff6b5e }, good { 0xff5fd08a };

inline juce::Colour colourFor (BlockType t)
{
    switch (t)
    {
        case BlockType::gate:   return juce::Colour (0xff8fb0c9);
        case BlockType::nam:    return accent;
        case BlockType::eq:     return juce::Colour (0xffc39be8);
        case BlockType::ir:     return juce::Colour (0xff56c2ae);
        case BlockType::plugin: return juce::Colour (0xff79a8ff);
        case BlockType::amp:     return accent; // like the files that do the same
        case BlockType::cabinet: return juce::Colour (0xff56c2ae);
        case BlockType::mix:    return juce::Colour (0xffe58fb1);
        // dynamics and filter: olive
        case BlockType::compressor: return juce::Colour (0xffa9c77a);
        case BlockType::wah:        return juce::Colour (0xffcfc667);
        // drives: warm
        case BlockType::overdrive:  return juce::Colour (0xffe98d55);
        case BlockType::distortion: return juce::Colour (0xffe8705c);
        case BlockType::fuzz:       return juce::Colour (0xffdc6672);
        case BlockType::sustainer:  return juce::Colour (0xffd4866c);
        // modulation: indigo
        case BlockType::chorus:     return juce::Colour (0xff8e9cf0);
        case BlockType::phaser:     return juce::Colour (0xffa990ee);
        case BlockType::tremolo:    return juce::Colour (0xff7d8ddc);
        // time: sky
        case BlockType::delay:      return juce::Colour (0xff62c6dc);
        case BlockType::reverb:     return juce::Colour (0xff8ac4e6);
    }
    return accent;
}

// Ships with the system, and covers both Latin and Hangul.
#if JUCE_MAC
inline const juce::String fontName { "Apple SD Gothic Neo" };
#elif JUCE_ANDROID
inline const juce::String fontName { juce::Font::getDefaultSansSerifFontName() }; // the system sans-serif, with Noto CJK for Hangul
#else
inline const juce::String fontName { "Malgun Gothic" };
#endif

inline juce::Font font (float height, bool bold = false)
{
    return juce::Font (juce::FontOptions (fontName, height, bold ? juce::Font::bold : juce::Font::plain));
}

class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel()
    {
        auto scheme = getDarkColourScheme();
        using S = juce::LookAndFeel_V4::ColourScheme;
        scheme.setUIColour (S::windowBackground, background);
        scheme.setUIColour (S::widgetBackground, raised);
        scheme.setUIColour (S::menuBackground, panel);
        scheme.setUIColour (S::outline, outline);
        scheme.setUIColour (S::defaultText, text);
        scheme.setUIColour (S::menuText, text);
        scheme.setUIColour (S::defaultFill, accent);
        scheme.setUIColour (S::highlightedFill, accent.withAlpha (0.25f));
        scheme.setUIColour (S::highlightedText, text);
        setColourScheme (scheme);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::textBoxTextColourId, text);
        setColour (juce::TextButton::buttonOnColourId, accent);
        setColour (juce::TextButton::textColourOnId, background);
       #if JUCE_ANDROID
        // JUCE 9.0.7 copies the whole 32 MB CJK font for each Hangul fallback there, until the app runs out of memory: use that font for all text.
        // shortcut: fixed system path; drop when JUCE's cloneWithVariableSettings (juce_Fonts_android.cpp) stops copying.
        if (juce::MemoryBlock data; juce::File ("/system/fonts/NotoSansCJK-Regular.ttc").loadFileAsData (data))
        {
            const auto regular = juce::Typeface::createSystemTypefaceFor (data.getData(), data.getSize());
            setDefaultSansSerifTypeface (regular);
            // The font is variable: bold is the same data at weight 700, made once here (each clone copies the 32 MB).
            const auto weight = juce::FontFeatureTag::fromString ("wght");
            if (const auto axes = regular != nullptr ? regular->getSupportedVariables() : juce::Span<const juce::FontFeatureTag>();
                std::find (axes.begin(), axes.end(), weight) != axes.end())
            {
                const juce::FontVariableSetting boldWeight[] { { weight, 700.0f } };
                bold = regular->cloneWithVariableSettings (boldWeight);
            }
        }
       #else
        setDefaultSansSerifTypefaceName (fontName);
       #endif
    }

    juce::Font getTextButtonFont (juce::TextButton&, int h) override { return font (juce::jmin (15.0f, (float) h * 0.55f)); }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return font (15.0f); }
    juce::Font getPopupMenuFont() override { return font (15.5f); }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override
    {
        const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        auto c = b.findColour (b.getToggleState() ? juce::TextButton::buttonOnColourId : juce::TextButton::buttonColourId);
        g.setColour (down ? c.brighter (0.2f) : over ? c.brighter (0.1f) : c);
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (b.hasKeyboardFocus (true) ? accent : outline);
        g.drawRoundedRectangle (r, 5.0f, 1.0f);
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool over, bool down) override
    {
        const auto back = b.getButtonText() == juce::String (u8"◀");
        if (! back && b.getButtonText() != juce::String (u8"▶"))
            return juce::LookAndFeel_V4::drawButtonText (g, b, over, down);

        // Drawn, not written: in the iOS font these are too wide for the button and turn into "...".
        const auto r = b.getLocalBounds().toFloat().withSizeKeepingCentre (9.0f, 10.0f);
        const auto base = back ? r.getRight() : r.getX(), tip = back ? r.getX() : r.getRight();
        juce::Path p;
        p.addTriangle (base, r.getY(), base, r.getBottom(), tip, r.getCentreY());
        g.setColour (b.findColour (juce::TextButton::textColourOffId).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.5f));
        g.fillPath (p);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s) override
    {
        const auto area = juce::Rectangle<int> (x, y, w, h).toFloat();
        const auto radius = juce::jmin (area.getWidth(), area.getHeight()) / 2.0f - 3.0f;
        const auto c = area.getCentre();
        const auto fill = s.findColour (juce::Slider::rotarySliderFillColourId);
        const auto angle = start + pos * (end - start);

        // Bipolar controls fill from their centre, so "no change" looks like no change.
        const auto from = s.getMinimum() < 0 && s.getMaximum() > 0 ? start + (float) s.valueToProportionOfLength (0.0) * (end - start) : start;

        if (s.getProperties().contains ("knob")) // on a block: marks printed on the case, those up to the value in full
        {
            const auto ink = s.findColour (juce::Slider::textBoxTextColourId);
            if (radius > 12)
                for (int i = 0; i <= 10; ++i)
                {
                    const auto a = start + (float) i * (end - start) / 10;
                    const auto lit = a >= juce::jmin (from, angle) - 0.01f && a <= juce::jmax (from, angle) + 0.01f;
                    g.setColour (ink.withAlpha (lit ? 1.0f : 0.35f));
                    g.drawLine ({ c.getPointOnCircumference (radius - 2.5f, a), c.getPointOnCircumference (radius + 2.0f, a) }, lit ? 2.2f : 1.4f);
                }
            paintKnob (g, c, juce::jmax (4.0f, radius - 5.5f), angle, (KnobStyle) (int) s.getProperties()["knob"],
                       s.findColour (juce::Slider::thumbColourId), s.findColour (juce::Slider::trackColourId), s.isMouseOverOrDragging());
            return;
        }

        juce::Path track, value;
        track.addCentredArc (c.x, c.y, radius, radius, 0, start, end, true);
        value.addCentredArc (c.x, c.y, radius, radius, 0, juce::jmin (from, angle), juce::jmax (from, angle), true);
        const juce::PathStrokeType stroke (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        g.setColour (outline);
        g.strokePath (track, stroke);
        g.setColour (fill);
        g.strokePath (value, stroke);

        const auto knob = radius - 6.0f;
        g.setColour (s.isMouseOverOrDragging() ? raised.brighter (0.15f) : raised);
        g.fillEllipse (juce::Rectangle<float> (knob * 2, knob * 2).withCentre (c));
        g.setColour (text);
        g.drawLine ({ c.getPointOnCircumference (knob * 0.45f, angle), c.getPointOnCircumference (knob * 0.88f, angle) }, 2.5f);
    }

#if JUCE_ANDROID
    juce::Typeface::Ptr getTypefaceForFont (const juce::Font& f) override
    {
        if (bold != nullptr && f.isBold() && f.getTypefaceName() == juce::Font::getDefaultSansSerifFontName())
            return bold;
        return LookAndFeel_V4::getTypefaceForFont (f);
    }

private:
    juce::Typeface::Ptr bold;
#endif
};

/** Rotary control with a caption, bound to a BlockParam or to an atomic. */
class Knob : public juce::Component
{
public:
    Knob (BlockParam& p, juce::Colour c) : Knob (p.name, p.min, p.max, p.defaultValue, p.get(), p.unit, c, p.skewMidPoint)
    {
        onChange = [&p] (float v) { p.set (v); };
        if (p.choices.size() > 1) // clicks from one name to the next
        {
            slider.setRange (0, p.choices.size() - 1, 1);
            slider.setTextValueSuffix ({});
            slider.textFromValueFunction = [names = p.choices] (double v) { return names[juce::roundToInt (v)]; };
            slider.valueFromTextFunction = [this, names = p.choices] (const juce::String& t)
            {
                const auto i = names.indexOf (t.trim(), true);
                return i >= 0 ? (double) i : slider.getValue();
            };
            slider.setValue (p.get(), juce::dontSendNotification);
            slider.updateText();
        }
    }

    Knob (const juce::String& name, float lo, float hi, float def, float value, const juce::String& unit, juce::Colour c, float mid = 0)
        : caption (name)
    {
        slider.setRange (lo, hi, hi - lo > 300 ? 1.0 : 0.1);
        if (mid > 0)
            slider.setSkewFactorFromMidPoint (mid);
        slider.setTextValueSuffix (" " + unit);
        slider.setNumDecimalPlacesToDisplay (hi - lo > 300 ? 0 : 1);
        slider.setValue (value, juce::dontSendNotification);
        slider.setDoubleClickReturnValue (true, def);
        slider.setColour (juce::Slider::rotarySliderFillColourId, c);
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 74, 18);
        slider.setTitle (name);
        slider.onValueChange = [this] { if (onChange) onChange ((float) slider.getValue()); };
        setViewportIgnoreDragFlag (true); // a finger turning the knob must not also scroll the chain
        addAndMakeVisible (slider);
    }

    void resized() override { slider.setBounds (getLocalBounds().withTrimmedTop (18)); }
    void paint (juce::Graphics& g) override
    {
        g.setColour (captionColour);
        g.setFont (font (13.0f));
        g.drawText (caption, getLocalBounds().removeFromTop (18), juce::Justification::centred);
    }

    void setSkin (const Skin& s)
    {
        captionColour = s.panelInk;
        slider.getProperties().set ("knob", (int) s.knobStyle);
        slider.setColour (juce::Slider::textBoxTextColourId, s.panelInk);
        slider.setColour (juce::Slider::thumbColourId, s.knob);
        slider.setColour (juce::Slider::trackColourId, s.mark);
        repaint();
    }

    struct Dial : juce::Slider
    {
        using Slider::Slider;
        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
        {
            if (e.mods.isCommandDown() || e.mods.isCtrlDown()) // zooms the chain
                Component::mouseWheelMove (e, w);
            else
                Slider::mouseWheelMove (e, w);
        }
    };
    std::function<void (float)> onChange;
    Dial slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };

private:
    juce::String caption;
    juce::Colour captionColour = dim;
};

class PowerButton : public juce::Button
{
public:
    PowerButton() : Button ("Power") { setTitle (tr (u8"켜기/끄기", u8"On/off")); }
    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        paintLamp (g, getLocalBounds().toFloat(), lamp, colour, getToggleState(), over);
    }

    void setSkin (const Skin& s)
    {
        colour = s.lamp;
        lamp = s.lampStyle;
        repaint();
    }

private:
    juce::Colour colour;
    LampStyle lamp = LampStyle::stomp;
};
} // namespace style
