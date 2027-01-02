#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "Language.h"
#include "Skin.h"
#include "Gear.h"
#include "engine/Block.h"

namespace style
{
inline const juce::Colour background { 0xff0b1114 }, panel { 0xff111a1f }, raised { 0xff1b262c }, outline { 0xff31404a },
                          text { 0xffe9ecef }, dim { 0xff9aa4ae }, accent { 0xfff2a33c }, active { 0xff3d9eea }, danger { 0xffff6b5e }, good { 0xff5fd08a };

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
        case BlockType::studioCompressor: return juce::Colour (0xff8fc79a);
        case BlockType::wah:        return juce::Colour (0xffcfc667);
        // drives: warm
        case BlockType::overdrive:  return juce::Colour (0xffe98d55);
        case BlockType::distortion: return juce::Colour (0xffe8705c);
        case BlockType::highGain:   return juce::Colour (0xffe0554d);
        case BlockType::fuzz:       return juce::Colour (0xffdc6672);
        case BlockType::sustainer:  return juce::Colour (0xffd4866c);
        // modulation: indigo
        case BlockType::chorus:     return juce::Colour (0xff8e9cf0);
        case BlockType::flanger:    return juce::Colour (0xffb48af0);
        case BlockType::phaser:     return juce::Colour (0xffa990ee);
        case BlockType::tremolo:    return juce::Colour (0xff7d8ddc);
        // time: sky
        case BlockType::delay:      return juce::Colour (0xff62c6dc);
        case BlockType::digitalDelay: return juce::Colour (0xff7fd0e8);
        case BlockType::reverb:     return juce::Colour (0xff8ac4e6);
        case BlockType::trebleBoost:      return juce::Colour (0xffd9a06a);
        case BlockType::transparentDrive: return juce::Colour (0xff9fb8d8);
        case BlockType::goldDrive:        return juce::Colour (0xffe0b45a);
        case BlockType::bluesDrive:       return juce::Colour (0xff5f9be0);
        case BlockType::orangeDistortion: return juce::Colour (0xfff08a3a);
        case BlockType::opAmpFuzz:        return juce::Colour (0xffd87a9a);
        case BlockType::cleanBoost:       return juce::Colour (0xffe6c27a);
        case BlockType::graphicEq:        return juce::Colour (0xffb9a8ee);
        case BlockType::acoustic:         return juce::Colour (0xffc79a68);
        case BlockType::vibrato:          return juce::Colour (0xff6fb0c8);
        case BlockType::octaver:          return juce::Colour (0xff9a8fe8);
        case BlockType::pitch:            return juce::Colour (0xffe06a78);
        case BlockType::volume:           return juce::Colour (0xffb0b8c0);
        case BlockType::noiseReducer:     return juce::Colour (0xff6fc3c0);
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

enum class Icon { none, tuner, midi, audio, save, add, mute, sound, rhythm, backing, looper, recording, jam, tools, flow, guitar, phones, gauge, chip, home, undo, redo };

/** Line drawings for the buttons around the chain. */
inline void paintIcon (juce::Graphics& g, Icon icon, juce::Rectangle<float> r, juce::Colour colour)
{
    juce::Path p;
    const auto at = [r] (float x, float y) { return r.getRelativePoint (x, y); };
    switch (icon)
    {
        case Icon::none: return;
        case Icon::tuner: // a fork
            p.startNewSubPath (at (0.24f, 0.04f));
            p.lineTo (at (0.24f, 0.36f));
            p.quadraticTo (at (0.26f, 0.60f), at (0.50f, 0.60f));
            p.quadraticTo (at (0.74f, 0.60f), at (0.76f, 0.36f));
            p.lineTo (at (0.76f, 0.04f));
            p.startNewSubPath (at (0.50f, 0.60f));
            p.lineTo (at (0.50f, 0.96f));
            break;
        case Icon::midi: // the socket
            p.addEllipse (r.reduced (r.getWidth() * 0.05f));
            for (int i = 0; i < 5; ++i)
            {
                const auto c = r.getCentre().getPointOnCircumference (r.getWidth() * 0.25f, juce::MathConstants<float>::pi * (float) (i - 2) / 4);
                p.addEllipse (juce::Rectangle<float> (1.2f, 1.2f).withCentre (c.translated (0, r.getHeight() * 0.06f)));
            }
            break;
        case Icon::save: // a disk
            p.startNewSubPath (at (0.06f, 0.06f));
            for (auto [x, y] : { std::pair { 0.72f, 0.06f }, { 0.94f, 0.28f }, { 0.94f, 0.94f }, { 0.06f, 0.94f } })
                p.lineTo (at (x, y));
            p.closeSubPath();
            p.startNewSubPath (at (0.28f, 0.08f));
            p.lineTo (at (0.28f, 0.34f));
            p.lineTo (at (0.64f, 0.34f));
            p.lineTo (at (0.64f, 0.08f));
            p.startNewSubPath (at (0.26f, 0.92f));
            p.lineTo (at (0.26f, 0.58f));
            p.lineTo (at (0.74f, 0.58f));
            p.lineTo (at (0.74f, 0.92f));
            break;
        case Icon::add:
            p.startNewSubPath (at (0.50f, 0.10f));
            p.lineTo (at (0.50f, 0.90f));
            p.startNewSubPath (at (0.10f, 0.50f));
            p.lineTo (at (0.90f, 0.50f));
            break;
        case Icon::mute:  // a speaker and a cross
        case Icon::sound: // a speaker and its waves
            p.startNewSubPath (at (0.04f, 0.34f));
            for (auto [x, y] : { std::pair { 0.22f, 0.34f }, { 0.50f, 0.10f }, { 0.50f, 0.90f }, { 0.22f, 0.66f }, { 0.04f, 0.66f } })
                p.lineTo (at (x, y));
            p.closeSubPath();
            if (icon == Icon::sound)
            {
                for (auto [x, reach, half] : { std::tuple { 0.66f, 0.18f, 0.16f }, { 0.80f, 0.30f, 0.32f } })
                {
                    p.startNewSubPath (at (x, 0.5f - half));
                    p.quadraticTo (at (x + reach, 0.5f), at (x, 0.5f + half));
                }
                break;
            }
            p.startNewSubPath (at (0.68f, 0.35f));
            p.lineTo (at (0.98f, 0.65f));
            p.startNewSubPath (at (0.98f, 0.35f));
            p.lineTo (at (0.68f, 0.65f));
            break;
        case Icon::rhythm: // a metronome, its arm swung out
            p.startNewSubPath (at (0.36f, 0.06f));
            for (auto [x, y] : { std::pair { 0.64f, 0.06f }, { 0.88f, 0.94f }, { 0.12f, 0.94f } })
                p.lineTo (at (x, y));
            p.closeSubPath();
            p.startNewSubPath (at (0.50f, 0.74f));
            p.lineTo (at (0.80f, 0.20f));
            break;
        case Icon::tools: // a window with its side and foot marked off
            p.addRoundedRectangle (r.reduced (r.getWidth() * 0.04f, r.getHeight() * 0.10f), 2);
            p.startNewSubPath (at (0.34f, 0.10f));
            p.lineTo (at (0.34f, 0.66f));
            p.startNewSubPath (at (0.04f, 0.66f));
            p.lineTo (at (0.96f, 0.66f));
            break;
        case Icon::flow: // boxes on a line that forks
            p.addRoundedRectangle (juce::Rectangle<float> (r.getWidth() * 0.28f, r.getHeight() * 0.26f).withCentre (at (0.14f, 0.5f)), 1.5f);
            p.addRoundedRectangle (juce::Rectangle<float> (r.getWidth() * 0.28f, r.getHeight() * 0.26f).withCentre (at (0.84f, 0.2f)), 1.5f);
            p.addRoundedRectangle (juce::Rectangle<float> (r.getWidth() * 0.28f, r.getHeight() * 0.26f).withCentre (at (0.84f, 0.8f)), 1.5f);
            p.startNewSubPath (at (0.28f, 0.5f));
            p.lineTo (at (0.49f, 0.5f));
            p.startNewSubPath (at (0.70f, 0.2f));
            p.lineTo (at (0.49f, 0.2f));
            p.lineTo (at (0.49f, 0.8f));
            p.lineTo (at (0.70f, 0.8f));
            break;
        case Icon::looper: // round and round
            p.addCentredArc (r.getCentreX(), r.getCentreY(), r.getWidth() * 0.42f, r.getHeight() * 0.42f, 0, 0.9f, 6.0f, true);
            p.startNewSubPath (at (0.84f, 0.02f));
            p.lineTo (at (0.84f, 0.27f));
            p.lineTo (at (0.58f, 0.27f));
            break;
        case Icon::recording: // a dot in a ring
            p.addEllipse (r.reduced (r.getWidth() * 0.05f));
            g.setColour (colour);
            g.fillEllipse (r.reduced (r.getWidth() * 0.29f));
            break;
        case Icon::jam: // a screen with a play sign, and a stand
            p.addRoundedRectangle (r.withTrimmedTop (r.getHeight() * 0.10f).withTrimmedBottom (r.getHeight() * 0.22f), 2.5f);
            p.addTriangle (at (0.40f, 0.28f), at (0.40f, 0.60f), at (0.68f, 0.44f));
            p.startNewSubPath (at (0.28f, 0.95f));
            p.lineTo (at (0.72f, 0.95f));
            break;
        case Icon::backing: // two notes under a beam
            p.addEllipse (juce::Rectangle<float> (r.getWidth() * 0.28f, r.getHeight() * 0.22f).withCentre (at (0.20f, 0.82f)));
            p.addEllipse (juce::Rectangle<float> (r.getWidth() * 0.28f, r.getHeight() * 0.22f).withCentre (at (0.76f, 0.72f)));
            p.startNewSubPath (at (0.34f, 0.82f));
            p.lineTo (at (0.34f, 0.16f));
            p.lineTo (at (0.90f, 0.06f));
            p.lineTo (at (0.90f, 0.72f));
            p.startNewSubPath (at (0.34f, 0.36f));
            p.lineTo (at (0.90f, 0.26f));
            break;
        case Icon::undo: case Icon::redo: // an arrow that turns back
            p.startNewSubPath (at (0.34f, 0.08f));
            p.lineTo (at (0.08f, 0.34f));
            p.lineTo (at (0.34f, 0.60f));
            p.startNewSubPath (at (0.08f, 0.34f));
            p.lineTo (at (0.62f, 0.34f));
            p.cubicTo (at (1.02f, 0.34f), at (1.02f, 0.88f), at (0.62f, 0.88f));
            p.lineTo (at (0.34f, 0.88f));
            if (icon == Icon::redo)
                p.applyTransform (juce::AffineTransform::scale (-1.0f, 1.0f, r.getCentreX(), r.getCentreY()));
            break;
        case Icon::home: // roof, walls and door
            p.startNewSubPath (at (0.06f, 0.50f));
            p.lineTo (at (0.50f, 0.10f));
            p.lineTo (at (0.94f, 0.50f));
            p.startNewSubPath (at (0.19f, 0.42f));
            p.lineTo (at (0.19f, 0.90f));
            p.lineTo (at (0.81f, 0.90f));
            p.lineTo (at (0.81f, 0.42f));
            p.startNewSubPath (at (0.40f, 0.90f));
            p.lineTo (at (0.40f, 0.62f));
            p.lineTo (at (0.60f, 0.62f));
            p.lineTo (at (0.60f, 0.90f));
            break;
        case Icon::guitar: // body and neck
            p.addEllipse (juce::Rectangle<float> (r.getWidth() * 0.52f, r.getHeight() * 0.52f).withCentre (at (0.30f, 0.70f)));
            p.addEllipse (juce::Rectangle<float> (r.getWidth() * 0.16f, r.getHeight() * 0.16f).withCentre (at (0.30f, 0.70f)));
            p.startNewSubPath (at (0.48f, 0.52f));
            p.lineTo (at (0.84f, 0.16f));
            p.startNewSubPath (at (0.76f, 0.08f));
            p.lineTo (at (0.92f, 0.24f));
            break;
        case Icon::phones: // headphones
            p.startNewSubPath (at (0.10f, 0.62f));
            p.cubicTo (at (0.06f, -0.06f), at (0.94f, -0.06f), at (0.90f, 0.62f));
            for (auto x : { 0.06f, 0.74f })
                p.addRoundedRectangle (juce::Rectangle<float> (at (x, 0.56f), at (x + 0.20f, 0.94f)), 2);
            break;
        case Icon::gauge: // a dial with its needle
            p.addCentredArc (r.getCentreX(), r.getCentreY(), r.getWidth() * 0.44f, r.getHeight() * 0.44f, 0, -2.3f, 2.3f, true);
            p.startNewSubPath (at (0.50f, 0.58f));
            p.lineTo (at (0.70f, 0.30f));
            break;
        case Icon::chip: // a processor and its legs
            p.addRoundedRectangle (r.reduced (r.getWidth() * 0.20f), 2);
            for (auto i : { 0.35f, 0.50f, 0.65f })
                for (auto [from, to] : { std::pair { 0.04f, 0.20f }, { 0.80f, 0.96f } })
                {
                    p.startNewSubPath (at (i, from));
                    p.lineTo (at (i, to));
                    p.startNewSubPath (at (from, i));
                    p.lineTo (at (to, i));
                }
            break;
        case Icon::audio: // three faders
            for (auto [x, y] : { std::pair { 0.16f, 0.66f }, { 0.50f, 0.30f }, { 0.84f, 0.56f } })
            {
                p.startNewSubPath (at (x, 0.04f));
                p.lineTo (at (x, 0.96f));
                p.startNewSubPath (at (x - 0.13f, y));
                p.lineTo (at (x + 0.13f, y));
            }
            break;
    }
    g.setColour (colour);
    g.strokePath (p, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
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
        if (b.getProperties().contains ("toggle")) // on a picture
        {
            paintGearToggle (g, r.getCentre(), (float) b.getProperties()["toggle"], b.getToggleState(), over);
            if (b.hasKeyboardFocus (true))
            {
                g.setColour (accent);
                g.drawRoundedRectangle (r, 5.0f, 1.0f);
            }
            return;
        }
        if (b.getProperties().contains ("ghost")) // on a picture: over the plate with the name, or beside it
        {
            const auto arrow = isArrow (b);
            g.setColour (arrow ? juce::Colours::black.withAlpha (down ? 0.75f : over ? 0.6f : 0.42f) : juce::Colours::white.withAlpha (down ? 0.25f : over ? 0.14f : 0.0f));
            g.fillRoundedRectangle (r, 5.0f);
            if (b.hasKeyboardFocus (true))
            {
                g.setColour (accent);
                g.drawRoundedRectangle (r, 5.0f, 1.0f);
            }
            return;
        }
        if (b.getProperties().contains ("bar") && ! (b.getToggleState() && b.isColourSpecified (juce::TextButton::buttonOnColourId))) // what is on has a line under it, or its own colour
        {
            const auto on = b.getToggleState();
            g.setColour (down ? raised.brighter (0.15f) : over || on ? raised : panel);
            g.fillRoundedRectangle (r, 6.0f);
            g.setColour (b.hasKeyboardFocus (true) ? accent : on ? text.withAlpha (0.55f) : outline);
            g.drawRoundedRectangle (r, 6.0f, 1.0f);
            if (on)
            {
                g.setColour (active);
                g.fillRoundedRectangle (r.withSizeKeepingCentre (r.getWidth() * 0.5f, 3).withBottomY (r.getBottom() + 0.5f), 1.5f);
            }
            return;
        }
        auto c = b.findColour (b.getToggleState() ? juce::TextButton::buttonOnColourId : juce::TextButton::buttonColourId);
        g.setColour (down ? c.brighter (0.2f) : over ? c.brighter (0.1f) : c);
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (b.hasKeyboardFocus (true) ? accent : outline);
        g.drawRoundedRectangle (r, 5.0f, 1.0f);
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool over, bool down) override
    {
        if (b.getProperties().contains ("toggle")) // it is in the picture
            return;
        if (b.getProperties().contains ("ghost") && ! isArrow (b))
        {
            if (const auto label = juce::Colour ((juce::uint32) (juce::int64) b.getProperties()["label"]); ! label.isTransparent()) // else the name is in the picture
            {
                g.setColour (label.withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.45f));
                g.setFont (font (14.0f, true));
                g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (6, 0), juce::Justification::centred, 1, 0.7f);
            }
            return;
        }
        if (auto icon = (Icon) (int) b.getProperties()["icon"]; icon != Icon::none)
        {
            const auto colour = ! b.isEnabled() ? text.withAlpha (0.28f) : b.getToggleState() || over ? text : text.withAlpha (0.82f);
            if (icon == Icon::mute && ! b.getToggleState())
                icon = Icon::sound; // it has no words, so it shows what is the case
            if (b.getWidth() <= b.getHeight() + 8) // a square: the words are in its tooltip
                return paintIcon (g, icon, b.getLocalBounds().toFloat().withSizeKeepingCentre (17, 17), colour);
            if (b.getProperties().contains ("stacked")) // phones: the word goes under the icon
            {
                auto r = b.getLocalBounds().reduced (2, 4);
                g.setColour (colour);
                g.setFont (font (11.5f));
                g.drawFittedText (b.getButtonText(), r.removeFromBottom (13), juce::Justification::centred, 1, 0.75f);
                return paintIcon (g, icon, r.toFloat().withSizeKeepingCentre (15, 15), colour);
            }
            g.setFont (getTextButtonFont (b, b.getHeight()));
            const auto wanted = (float) juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), b.getButtonText());
            auto r = b.getLocalBounds().toFloat().withSizeKeepingCentre (juce::jmin ((float) b.getWidth() - 10, wanted + 22), (float) b.getHeight());
            paintIcon (g, icon, r.removeFromLeft (15).withSizeKeepingCentre (icon == Icon::add ? 12.0f : 15.0f, icon == Icon::add ? 12.0f : 15.0f), icon == Icon::add ? accent : colour);
            r.removeFromLeft (7);
            g.setColour (colour);
            g.drawFittedText (b.getButtonText(), r.toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
            return;
        }
        const auto back = b.getButtonText() == juce::String (u8"◀");
        if (! isArrow (b))
            return juce::LookAndFeel_V4::drawButtonText (g, b, over, down);

        // Drawn, not written: in the iOS font these are too wide for the button and turn into "...".
        const auto r = b.getLocalBounds().toFloat().withSizeKeepingCentre (9.0f, 10.0f);
        const auto base = back ? r.getRight() : r.getX(), tip = back ? r.getX() : r.getRight();
        juce::Path p;
        p.addTriangle (base, r.getY(), base, r.getBottom(), tip, r.getCentreY());
        g.setColour (b.findColour (juce::TextButton::textColourOffId).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.5f));
        g.fillPath (p);
    }

    static bool isArrow (const juce::Button& b) { return b.getButtonText() == juce::String (u8"◀") || b.getButtonText() == juce::String (u8"▶"); }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s) override
    {
        const auto area = juce::Rectangle<int> (x, y, w, h).toFloat();
        const auto radius = juce::jmin (area.getWidth(), area.getHeight()) / 2.0f - 3.0f;
        const auto c = area.getCentre();
        const auto fill = s.findColour (juce::Slider::rotarySliderFillColourId);
        const auto angle = start + pos * (end - start);

        // Bipolar controls fill from their centre, so "no change" looks like no change.
        const auto from = s.getMinimum() < 0 && s.getMaximum() > 0 ? start + (float) s.valueToProportionOfLength (0.0) * (end - start) : start;

        if (const auto kind = s.getProperties()["gear"].toString(); kind.isNotEmpty())
            return paintGearKnob (g, kind, c, juce::jmax (3.0f, radius - 2.0f), angle, s.isMouseOverOrDragging());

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

    /** With the name and the value to the right of the knob, for a low bar. */
    void setBeside (bool shouldBeBeside)
    {
        beside = shouldBeBeside;
        slider.setTextBoxStyle (beside ? juce::Slider::TextBoxRight : juce::Slider::TextBoxBelow, false, 74, 18);
        slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        resized();
        repaint();
    }

    void resized() override { slider.setBounds (getLocalBounds().withTrimmedTop (gear == nullptr && ! beside ? 18 : 0)); }
    /** A dot says that MIDI turns it. */
    void setMapped (const juce::String& by)
    {
        if (mapped == by)
            return;
        mapped = by;
        slider.setTooltip (by);
        repaint();
    }
    void paintOverChildren (juce::Graphics& g) override
    {
        if (mapped.isEmpty())
            return;
        const auto dot = juce::Rectangle<float> (7, 7).withCentre ({ (float) getWidth() - 9, gear == nullptr ? 24.0f : 8.0f });
        g.setColour (background);
        g.fillEllipse (dot.expanded (1.5f));
        g.setColour (active);
        g.fillEllipse (dot);
    }

    void paint (juce::Graphics& g) override
    {
        if (gear != nullptr) // the caption is in the picture
            return;
        g.setColour (captionColour);
        g.setFont (font (beside ? 12.0f : 13.0f));
        g.drawText (caption, beside ? getLocalBounds().removeFromRight (74).withHeight (getHeight() / 2 - 8) : getLocalBounds().removeFromTop (18), juce::Justification::centred);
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

    /** On a picture (or not, with nullptr): only the knob and its value. Comes after setSkin(). */
    void setGear (const Gear* newGear)
    {
        gear = newGear;
        slider.getProperties().set ("gear", gear != nullptr ? gear->knob : juce::String());
        if (gear != nullptr)
            slider.setColour (juce::Slider::textBoxTextColourId, gear->ink);
        resized();
        repaint();
    }

    struct Dial : juce::Slider
    {
        using Slider::Slider;
        std::function<void()> onMenu; // a right click
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (inMenu = onMenu != nullptr && e.mods.isPopupMenu(); inMenu)
                onMenu();
            else
                Slider::mouseDown (e);
        }
        void mouseDrag (const juce::MouseEvent& e) override { if (! inMenu) Slider::mouseDrag (e); }
        void mouseUp (const juce::MouseEvent& e) override { if (! std::exchange (inMenu, false)) Slider::mouseUp (e); }
        bool inMenu = false;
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
    juce::String caption, mapped;
    juce::Colour captionColour = dim;
    bool beside = false;
    const Gear* gear = nullptr;
};

class PowerButton : public juce::Button
{
public:
    PowerButton() : Button ("Power") { setTitle (tr (u8"켜기/끄기", u8"On/off")); }
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        if (isSwitch)
        {
            const auto r = getLocalBounds().toFloat().reduced (1.5f);
            const auto on = getToggleState();
            g.setColour (on ? switchColour : background);
            g.fillRoundedRectangle (r, r.getHeight() / 2);
            g.setColour (hasKeyboardFocus (true) || over ? style::text : on ? switchColour.brighter (0.3f) : outline.brighter (0.3f));
            g.drawRoundedRectangle (r, r.getHeight() / 2, 1.2f);
            const auto d = r.getHeight() - 6;
            g.setColour (on ? background : dim);
            g.fillEllipse (on ? r.getRight() - 3 - d : r.getX() + 3, r.getY() + 3, d, d);
            return;
        }
        if (gear != nullptr) // the lamp is elsewhere on the picture
        {
            const auto r = getLocalBounds().toFloat();
            if (! gear->isPedal)
                paintGearToggle (g, r.getCentre(), radius, getToggleState(), over);
            else if (over || down)
            {
                g.setColour (down ? juce::Colours::black.withAlpha (0.28f) : juce::Colours::white.withAlpha (0.10f));
                g.fillRoundedRectangle (r, juce::jmin (radius, 30.0f) * (radius > 30 ? 0.35f : 1.0f));
            }
            if (hasKeyboardFocus (true))
            {
                g.setColour (accent);
                g.drawRoundedRectangle (r.reduced (0.5f), 6, 1);
            }
            return;
        }
        paintLamp (g, getLocalBounds().toFloat(), lamp, colour, getToggleState(), over);
    }

    void setSkin (const Skin& s)
    {
        colour = s.lamp;
        lamp = s.lampStyle;
        repaint();
    }

    void setGear (const Gear* newGear, float newRadius = 0)
    {
        gear = newGear;
        radius = newRadius;
        repaint();
    }

    /** A plain sliding switch instead of a lamp. */
    void setSwitch (juce::Colour c)
    {
        isSwitch = true;
        switchColour = c;
    }

private:
    bool isSwitch = false;
    juce::Colour switchColour;
    const Gear* gear = nullptr;
    float radius = 0;
    juce::Colour colour;
    LampStyle lamp = LampStyle::stomp;
};
} // namespace style
