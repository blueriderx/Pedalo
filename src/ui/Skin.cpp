#include "Skin.h"

namespace style
{
namespace
{
using M = Skin::Material;
using D = Skin::Motif;
constexpr float pi = juce::MathConstants<float>::pi;

Skin pedal (M material, D motif, juce::uint32 body, juce::uint32 ink, juce::uint32 knob, juce::uint32 mark, juce::uint32 lamp, KnobStyle style = KnobStyle::fluted)
{
    Skin s;
    s.material = material;
    s.motif = motif;
    s.body = s.panel = juce::Colour (body);
    s.ink = s.panelInk = juce::Colour (ink);
    s.knob = juce::Colour (knob);
    s.mark = juce::Colour (mark);
    s.lamp = juce::Colour (lamp);
    s.knobStyle = style;
    return s;
}

Skin withScreen (Skin s, juce::uint32 colour)
{
    s.screen = juce::Colour (colour);
    return s;
}

Skin amp (M material, juce::uint32 body, juce::uint32 ink, juce::uint32 panel, juce::uint32 panelInk, juce::uint32 knob, juce::uint32 mark, juce::uint32 lamp, KnobStyle style)
{
    auto s = pedal (material, D::none, body, ink, knob, mark, lamp, style);
    s.panel = juce::Colour (panel);
    s.panelInk = juce::Colour (panelInk);
    s.lampStyle = LampStyle::jewel;
    return s;
}

Skin cabinet (M material, juce::uint32 body, juce::uint32 ink, juce::uint32 grille, int rows, int perRow, float size)
{
    auto s = amp (material, body, ink, 0xff34383d, 0xffeceff1, 0xff17181a, 0xffffffff, 0xff56e0c4, KnobStyle::fluted);
    s.grille = juce::Colour (grille);
    s.speakerRows = rows;
    s.speakersPerRow = perRow;
    s.speakerSize = size;
    return s;
}

/** A number from 0 to 1 that depends only on the place. */
float speck (int x, int y) noexcept
{
    auto h = (juce::uint32) x * 374761393u + (juce::uint32) y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float) ((h ^ (h >> 16)) & 0xffff) / 65535.0f;
}

float smoothSpeck (float x, float y) noexcept
{
    const auto fx = std::floor (x), fy = std::floor (y);
    const auto ix = (int) fx, iy = (int) fy;
    const auto u = x - fx, v = y - fy;
    return juce::jmap (v, juce::jmap (u, speck (ix, iy), speck (ix + 1, iy)), juce::jmap (u, speck (ix, iy + 1), speck (ix + 1, iy + 1)));
}

/** How much lighter or darker the material is at a place, around 0. */
float grain (M m, float x, float y) noexcept
{
    switch (m)
    {
        case M::enamel:  return 0.05f * (smoothSpeck (x * 1.4f, y * 1.4f) - 0.5f);
        case M::brushed: return 0.10f * (smoothSpeck (x * 0.03f, y * 1.6f) - 0.5f);
        case M::tolex:
        {
            // Lit from above: the slope of a leathery surface
            const auto height = [x] (float yy) { return smoothSpeck (x * 0.42f, yy * 0.42f) + 0.5f * smoothSpeck (x * 0.9f, yy * 0.9f); };
            return 0.42f * (height (y + 0.8f) - height (y - 0.8f));
        }
        case M::tweed:
        {
            const auto thread = std::sin ((x + y) * pi / 2.6f), cross = std::sin ((x - y) * pi / 1.3f);
            return 0.09f * thread + 0.03f * cross + 0.05f * (smoothSpeck (x, y) - 0.5f);
        }
    }
    return 0;
}

/** Works the grain into what has been painted so far, where it is inside the area. */
void roughen (juce::Image& image, juce::Rectangle<float> area, float scale, M material, float strength)
{
    const auto r = (area * scale).getSmallestIntegerContainer().getIntersection (image.getBounds());
    if (r.isEmpty())
        return;
    juce::Image::BitmapData data (image, r.getX(), r.getY(), r.getWidth(), r.getHeight(), juce::Image::BitmapData::readWrite);
    for (int y = 0; y < r.getHeight(); ++y)
        for (int x = 0; x < r.getWidth(); ++x)
        {
            auto& p = *reinterpret_cast<juce::PixelARGB*> (data.getPixelPointer (x, y));
            const auto a = (int) p.getAlpha();
            if (a == 0)
                continue;
            // Dark cases need a part that is added, or there would be nothing to see
            const auto t = strength * grain (material, (float) (x + r.getX()) / scale, (float) (y + r.getY()) / scale);
            const auto shade = [t, a] (juce::uint8 c) { return (juce::uint8) juce::jlimit (0, a, juce::roundToInt ((float) c * (1 + t) + 22.0f * t * (float) a / 255.0f)); };
            p.setARGB ((juce::uint8) a, shade (p.getRed()), shade (p.getGreen()), shade (p.getBlue()));
        }
}

void screw (juce::Graphics& g, float x, float y, float turn)
{
    const auto r = juce::Rectangle<float> (6.4f, 6.4f).withCentre ({ x, y });
    g.setGradientFill ({ juce::Colour (0xffd9dcdf), r.getX(), r.getY(), juce::Colour (0xff6d7278), r.getRight(), r.getBottom(), false });
    g.fillEllipse (r);
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    const juce::Point<float> c (x, y);
    g.drawLine ({ c.getPointOnCircumference (2.4f, turn), c.getPointOnCircumference (2.4f, turn + pi) }, 1.0f);
}

void drawMotif (juce::Graphics& g, D motif, juce::Rectangle<float> r, juce::Colour ink)
{
    juce::Graphics::ScopedSaveState state (g);
    if (motif != D::band)
        r = r.withLeft (r.getRight() - juce::jmin (110.0f, r.getWidth() * 0.36f)); // beside the text, not behind it
    g.reduceClipRegion (r.toNearestInt());
    const auto line = ink.withAlpha (0.12f);
    g.setColour (line);
    const auto wave = [&] (float from, float to, float period, float height, float shift, auto&& envelope)
    {
        juce::Path p;
        for (float x = from; x <= to; x += 1.5f)
        {
            const auto y = r.getCentreY() - height * envelope (x) * std::sin (2 * pi * (x - from) / period + shift);
            x == from ? p.startNewSubPath (x, y) : p.lineTo (x, y);
        }
        g.strokePath (p, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    const auto even = [] (float) { return 1.0f; };
    const auto right = r.getRight(), mid = r.getCentreY();

    switch (motif)
    {
        case D::none: break;
        case D::press: // squeezed from both sides
            for (int i = 0; i < 4; ++i)
            {
                const auto inset = 5.0f * (float) i;
                g.fillRect (right - 74 + inset * 1.6f, r.getY() + inset, 74 - inset * 3.2f, 2.5f);
                g.fillRect (right - 74 + inset * 1.6f, r.getBottom() - inset - 2.5f, 74 - inset * 3.2f, 2.5f);
            }
            break;
        case D::tread:
            for (float x = r.getX(); x < right; x += 9)
                g.fillRoundedRectangle (x, r.getY(), 4.5f, r.getHeight(), 2);
            break;
        case D::rings:
            for (float d = 18; d < 190; d += 18)
                g.drawEllipse (juce::Rectangle<float> (d, d).withCentre ({ right - 34, mid }), 2.5f);
            break;
        case D::facets: // a rounded top, twice
            wave (right - 110, right, 55, r.getHeight() * 0.42f, 0, even);
            wave (right - 110, right, 55, r.getHeight() * 0.25f, 0, even);
            break;
        case D::stripes:
            for (float x = right - 96; x < right + 30; x += 14)
            {
                juce::Path p;
                p.addQuadrilateral (x, r.getBottom(), x + 7, r.getBottom(), x + 7 + r.getHeight() * 0.6f, r.getY(), x + r.getHeight() * 0.6f, r.getY());
                g.fillPath (p);
            }
            break;
        case D::band:
            g.setColour (juce::Colour (0xffb3261e).withAlpha (0.24f));
            g.fillRect (r.withTop (r.getBottom() - 7));
            g.fillRect (r.withTop (r.getBottom() - 13).withHeight (3));
            break;
        case D::swirl:
            for (int arm = 0; arm < 4; ++arm)
            {
                juce::Path p;
                for (float t = 0; t < 1; t += 0.03f)
                {
                    const auto point = juce::Point<float> (right - 34, mid).getPointOnCircumference (4 + 62 * t, (float) arm * pi / 2 + 2.6f * t);
                    t == 0 ? p.startNewSubPath (point) : p.lineTo (point);
                }
                g.strokePath (p, juce::PathStrokeType (3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
            break;
        case D::waves:
            for (int i = 0; i < 3; ++i)
                wave (r.getX(), right, 92, r.getHeight() * 0.3f, 0.7f * (float) i, even);
            break;
        case D::pulse:
            wave (r.getX(), right, 9, r.getHeight() * 0.44f, 0, [&] (float x) { return 0.5f + 0.5f * std::sin (2 * pi * (x - r.getX()) / 88); });
            break;
        case D::echoes:
            for (int i = 0; i < 7; ++i)
            {
                const auto h = r.getHeight() * std::pow (0.76f, (float) i);
                g.setColour (ink.withAlpha (0.22f * std::pow (0.82f, (float) i)));
                g.fillRoundedRectangle (r.getX() + r.getWidth() * (float) i / 7, mid - h / 2, r.getWidth() * 0.07f, h, 2);
            }
            break;
        case D::lanes: break; // paintFace()
        case D::plate: // a sheet hung in a frame
        {
            const auto frame = juce::Rectangle<float> (juce::jmin (78.0f, r.getWidth() - 4), r.getHeight() - 4).withRightX (right - 2).withY (r.getY() + 2);
            const auto sheet = frame.reduced (10, 8);
            g.drawRect (frame, 2.5f);
            g.fillRect (sheet);
            g.drawLine ({ frame.getTopLeft(), sheet.getTopLeft() }, 1.5f);
            g.drawLine ({ frame.getTopRight(), sheet.getTopRight() }, 1.5f);
            g.drawLine ({ frame.getBottomLeft(), sheet.getBottomLeft() }, 1.5f);
            g.drawLine ({ frame.getBottomRight(), sheet.getBottomRight() }, 1.5f);
            break;
        }
    }
}

void drawGrille (juce::Graphics& g, const Skin& s, juce::Rectangle<float> r)
{
    juce::Graphics::ScopedSaveState state (g);
    juce::Path window;
    window.addRoundedRectangle (r, 5);
    g.reduceClipRegion (window);
    g.setColour (juce::Colour (0xff0d0e0f));
    g.fillRect (r);

    // The speakers, behind the cloth
    const auto cell = juce::jmin (r.getHeight() / (float) s.speakerRows, r.getWidth() / (float) s.speakersPerRow);
    const auto size = (cell - 4) * s.speakerSize;
    const auto pitch = juce::jmin (r.getWidth() / (float) s.speakersPerRow, cell * 1.35f);
    for (int row = 0; row < s.speakerRows; ++row)
        for (int i = 0; i < s.speakersPerRow; ++i)
        {
            const juce::Point<float> c (r.getCentreX() + pitch * ((float) i - 0.5f * (float) (s.speakersPerRow - 1)),
                                        r.getCentreY() + cell * ((float) row - 0.5f * (float) (s.speakerRows - 1)));
            const auto ring = [&] (float part) { return juce::Rectangle<float> (size * part, size * part).withCentre (c); };
            g.setColour (juce::Colour (0xff4c5156));
            g.fillEllipse (ring (1));
            g.setGradientFill ({ juce::Colour (0xff17181a), c.x, c.y, juce::Colour (0xff34373b), c.x, c.y - size * 0.45f, true });
            g.fillEllipse (ring (0.9f));
            g.setColour (juce::Colours::black.withAlpha (0.5f));
            g.drawEllipse (ring (0.76f), 1);
            g.setGradientFill ({ juce::Colour (0xff5d6268), c.x - size * 0.08f, c.y - size * 0.1f, juce::Colour (0xff202225), c.x + size * 0.14f, c.y + size * 0.16f, true });
            g.fillEllipse (ring (0.34f));
        }

    // The cloth: threads both ways, so that the speakers show through
    g.setColour (s.grille.withAlpha (0.30f));
    for (float y = r.getY(); y < r.getBottom(); y += 3)
        g.fillRect (r.getX(), y, r.getWidth(), 1.0f);
    g.setColour (s.grille.withAlpha (0.18f));
    for (float x = r.getX(); x < r.getRight(); x += 3)
        g.fillRect (x, r.getY(), 1.0f, r.getHeight());

    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.drawRoundedRectangle (r, 5, 3);
}

/** A small display, set into the case around the text. */
void drawScreen (juce::Graphics& g, juce::Colour colour, juce::Rectangle<float> r)
{
    g.setColour (juce::Colours::white.withAlpha (0.16f));
    g.fillRoundedRectangle (r.translated (0, 1), 5);
    g.setGradientFill ({ juce::Colour (0xff0b0d0e), 0, r.getY(), juce::Colour (0xff0b0d0e).interpolatedWith (colour, 0.10f), 0, r.getBottom(), false });
    g.fillRoundedRectangle (r, 5);
    g.setColour (juce::Colours::black.withAlpha (0.8f));
    g.drawRoundedRectangle (r, 5, 1.2f);
}

void corner (juce::Graphics& g, juce::Rectangle<float> r, bool left, bool top)
{
    // A metal protector around the corner of the case
    constexpr float size = 19, round = 9;
    juce::Path p;
    p.startNewSubPath (0, size);
    p.lineTo (0, round);
    p.quadraticTo (0, 0, round, 0);
    p.lineTo (size, 0);
    p.quadraticTo (size * 0.36f, size * 0.36f, 0, size);
    p.closeSubPath();
    p.applyTransform (juce::AffineTransform::scale (left ? 1.0f : -1.0f, top ? 1.0f : -1.0f).translated (left ? r.getX() : r.getRight(), top ? r.getY() : r.getBottom()));
    const auto b = p.getBounds();
    g.setGradientFill ({ juce::Colour (0xffb4b9bd), b.getX(), b.getY(), juce::Colour (0xff595e63), b.getRight(), b.getBottom(), false });
    g.fillPath (p);
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.strokePath (p, juce::PathStrokeType (0.8f));
}
}

//==============================================================================
const Skin& skinFor (const Block& b)
{
    static const auto gate       = pedal (M::enamel,  D::none,    0xff39444e, 0xfff1f4f6, 0xff17191b, 0xffffffff, 0xff6fe39a);
    static const auto eq         = pedal (M::brushed, D::none,    0xff373350, 0xfff1eff8, 0xffd9dbe2, 0xff1b1b22, 0xffc9a4f2, KnobStyle::capped);
    static const auto compressor = pedal (M::enamel,  D::press,   0xff9c2a28, 0xfffff4ee, 0xff1a1a1b, 0xffffffff, 0xffffe08a);
    static const auto wah        = pedal (M::tolex,   D::tread,   0xff25272a, 0xfff2f2ee, 0xffc9cdd1, 0xff17181a, 0xffffe15a, KnobStyle::capped);
    static const auto fuzz       = pedal (M::enamel,  D::rings,   0xff27557f, 0xfff4f8fc, 0xff17191c, 0xffffffff, 0xffff5a4f, KnobStyle::pointer);
    static const auto overdrive  = pedal (M::enamel,  D::facets,  0xff1f6340, 0xfff3fbf3, 0xff17191b, 0xffffffff, 0xffff6a55);
    static const auto distortion = pedal (M::enamel,  D::stripes, 0xff202022, 0xfff6f1e4, 0xffe9e2cf, 0xff1d1c1a, 0xffff4a3d, KnobStyle::skirted);
    static const auto sustainer  = pedal (M::brushed, D::band,    0xffc3c7ca, 0xff17191b, 0xff1b1c1e, 0xffffffff, 0xffff4a3d);
    static const auto phaser     = pedal (M::enamel,  D::swirl,   0xffee8b2b, 0xff1c1006, 0xff1b1a19, 0xffffffff, 0xffff3d2e);
    static const auto chorus     = pedal (M::enamel,  D::waves,   0xff93c4db, 0xff0d1e28, 0xfff2f4f5, 0xff16242c, 0xffff4a3d);
    static const auto tremolo    = pedal (M::enamel,  D::pulse,   0xffe3d5b0, 0xff271e10, 0xff4a2a1b, 0xfffff3d6, 0xffff5b3a, KnobStyle::pointer);
    static const auto delay      = pedal (M::enamel,  D::echoes,  0xff722956, 0xfffdf3f9, 0xff17171a, 0xffffffff, 0xff7fe3ff);
    static const auto reverb     = pedal (M::brushed, D::plate,   0xff1d5356, 0xfff0fafa, 0xffd4d9db, 0xff14282a, 0xffa9f0ff, KnobStyle::capped);

    static const auto studioCompressor = pedal (M::brushed, D::press, 0xff244a70, 0xfff0f6fb, 0xffd4d9db, 0xff14202a, 0xff8fe0a0, KnobStyle::capped);
    static const auto highGain     = pedal (M::enamel,  D::stripes, 0xff4a1012, 0xfffbeeee, 0xff161617, 0xffffffff, 0xffff3b2f);
    static const auto flanger      = pedal (M::enamel,  D::swirl,   0xff4a347c, 0xfff6f2fd, 0xfff2f4f5, 0xff1c1530, 0xffd0a8ff);
    static const auto digitalDelay = pedal (M::enamel,  D::echoes,  0xffd4dade, 0xff12181c, 0xff17171a, 0xffffffff, 0xff3da0ff);

    static const auto trebleBoost = pedal (M::enamel, D::none, 0xff8b8f92, 0xff121314, 0xff17191b, 0xffffffff, 0xffff4a3d);
    static const auto transparentDrive = pedal (M::enamel, D::none, 0xff8fa6c4, 0xff10161e, 0xff17191b, 0xffffffff, 0xffff4a3d);
    static const auto goldDrive = pedal (M::brushed, D::none, 0xffc79a3c, 0xff1d1405, 0xff17191b, 0xffffffff, 0xffff4a3d);
    static const auto bluesDrive = pedal (M::enamel, D::none, 0xff2456a8, 0xffffffff, 0xff17191b, 0xffffffff, 0xffff4a3d);
    static const auto orangeDistortion = pedal (M::enamel, D::stripes, 0xffe8702a, 0xff1a0c04, 0xff17191b, 0xffffffff, 0xffff4a3d);
    static const auto opAmpFuzz = pedal (M::brushed, D::band, 0xffc8cacc, 0xff17191b, 0xff17191b, 0xffffffff, 0xffff4a3d);
    static const auto cleanBoost = pedal (M::enamel, D::facets, 0xfff0ece0, 0xff1a1a1a, 0xff17191b, 0xffffffff, 0xffff4a3d);
    static const auto graphicEq = pedal (M::brushed, D::none, 0xff3a3f46, 0xffffffff, 0xff17191b, 0xffffffff, 0xffff4a3d);
    static const auto acoustic = pedal (M::enamel, D::rings, 0xff8a5a30, 0xffffffff, 0xff17191b, 0xffffffff, 0xffff4a3d);
    static const auto vibrato = pedal (M::enamel, D::waves, 0xff1f2c3c, 0xffffffff, 0xff17191b, 0xffffffff, 0xffff4a3d);
    static const auto octaver = pedal (M::enamel, D::lanes, 0xff3a2f6a, 0xffffffff, 0xff17191b, 0xffffffff, 0xffff4a3d);
    static const auto pitch = pedal (M::enamel, D::tread, 0xffa81e24, 0xffffffff, 0xff17191b, 0xffffffff, 0xffff4a3d);
    static const auto noiseReducer = pedal (M::enamel, D::none, 0xff2f6f73, 0xffffffff, 0xff17191b, 0xffffffff, 0xff6fe39a);
    static const auto volume = pedal (M::tolex, D::tread, 0xff26282b, 0xffffffff, 0xff17191b, 0xffffffff, 0xffff4a3d);

    // What plays files and plug-ins: rack units with a display
    static const auto nam    = withScreen (pedal (M::brushed, D::none, 0xff363a40, 0xfff3f1ec, 0xff141517, 0xffffb454, 0xffffa733), 0xffffc774);
    static const auto plugin = withScreen (pedal (M::brushed, D::none, 0xff2b3a55, 0xfff0f4fb, 0xffd5d9e0, 0xff1a2130, 0xff79a8ff, KnobStyle::capped), 0xffa9c8ff);
    static const auto ir     = cabinet (M::tolex, 0xff2a3034, 0xffeff3f4, 0xff9fb4b0, 1, 1, 1);
    static const auto mix    = pedal (M::enamel, D::lanes, 0xff4b2f3f, 0xfffdf2f7, 0xff17171a, 0xffffffff, 0xffff9cc4);

    // In the order of AmpBlock's and CabinetBlock's models
    static const std::vector<Skin> amps {
        amp (M::tolex, 0xff1d1f21, 0xffeef1f3, 0xff2b3640, 0xffeef3f6, 0xff131415, 0xffffffff, 0xffff4433, KnobStyle::skirted),
        amp (M::tweed, 0xffcba45e, 0xff241505, 0xffced2d5, 0xff17181a, 0xff161616, 0xfff7f3e6, 0xffff5a30, KnobStyle::pointer),
        amp (M::tolex, 0xff191a1b, 0xfff1efe8, 0xffcda650, 0xff1b1405, 0xff151515, 0xff1b1405, 0xffff3b2f, KnobStyle::capped),
        amp (M::tolex, 0xffd6c8a6, 0xff241505, 0xff4a2a22, 0xfff6ede0, 0xfff0ead8, 0xff231b0f, 0xffff5a30, KnobStyle::skirted),
        amp (M::tolex, 0xff5a1c20, 0xfff8ece4, 0xffcda650, 0xff1b1405, 0xff151515, 0xff1b1405, 0xffff3b2f, KnobStyle::capped),
        amp (M::tolex, 0xff1b1c1e, 0xfff1efe8, 0xff7d3a26, 0xfffbeee6, 0xff161616, 0xfff7f3e6, 0xffff4433, KnobStyle::pointer),
        amp (M::tolex, 0xff3c2554, 0xfff4eefb, 0xff1c1c20, 0xffeef0f4, 0xffc9ccd2, 0xff17181a, 0xffb48cff, KnobStyle::capped),
    };
    static const std::vector<Skin> cabinets {
        cabinet (M::tolex, 0xff1d1f21, 0xffeef1f3, 0xffb9c3cb, 1, 2, 1),
        cabinet (M::tolex, 0xff3b2422, 0xfff8ece4, 0xffb98d5a, 1, 2, 1),
        cabinet (M::tolex, 0xff191a1b, 0xfff1efe8, 0xffd2cdbb, 2, 2, 1),
        cabinet (M::tolex, 0xff202327, 0xffeef1f3, 0xff6d747c, 2, 2, 1),
        cabinet (M::tweed, 0xffcba45e, 0xff241505, 0xff9b6a3c, 1, 1, 0.9f),
        cabinet (M::tolex, 0xff4a3526, 0xfffaf0e4, 0xffc9ab78, 1, 1, 1),
        cabinet (M::tolex, 0xffded3b8, 0xff231b0f, 0xff8a3a34, 1, 2, 0.84f),
        cabinet (M::tolex, 0xff22303a, 0xfff0f5f8, 0xffc4c9cc, 2, 2, 1),
        cabinet (M::tolex, 0xff1a1a1c, 0xfff1f1f1, 0xff8f969d, 2, 2, 1),
    };
    const auto ofModel = [&b] (const std::vector<Skin>& skins) -> const Skin& { return skins[(size_t) juce::jlimit (0, (int) skins.size() - 1, juce::roundToInt (b.param ("model")->get()))]; };

    switch (b.type)
    {
        case BlockType::gate:       return gate;
        case BlockType::eq:         return eq;
        case BlockType::compressor: return compressor;
        case BlockType::wah:        return wah;
        case BlockType::fuzz:       return fuzz;
        case BlockType::overdrive:  return overdrive;
        case BlockType::distortion: return distortion;
        case BlockType::sustainer:  return sustainer;
        case BlockType::phaser:     return phaser;
        case BlockType::chorus:     return chorus;
        case BlockType::tremolo:    return tremolo;
        case BlockType::delay:      return delay;
        case BlockType::reverb:     return reverb;
        case BlockType::studioCompressor: return studioCompressor;
        case BlockType::highGain:         return highGain;
        case BlockType::flanger:          return flanger;
        case BlockType::digitalDelay:     return digitalDelay;
        case BlockType::trebleBoost:      return trebleBoost;
        case BlockType::transparentDrive: return transparentDrive;
        case BlockType::goldDrive:        return goldDrive;
        case BlockType::bluesDrive:       return bluesDrive;
        case BlockType::orangeDistortion: return orangeDistortion;
        case BlockType::opAmpFuzz:        return opAmpFuzz;
        case BlockType::cleanBoost:       return cleanBoost;
        case BlockType::graphicEq:        return graphicEq;
        case BlockType::acoustic:         return acoustic;
        case BlockType::vibrato:          return vibrato;
        case BlockType::octaver:          return octaver;
        case BlockType::pitch:            return pitch;
        case BlockType::volume:           return volume;
        case BlockType::noiseReducer:     return noiseReducer;
        case BlockType::amp:        return ofModel (amps);
        case BlockType::cabinet:    return ofModel (cabinets);
        case BlockType::nam:        return nam;
        case BlockType::ir:         return ir;
        case BlockType::plugin:     return plugin;
        case BlockType::mix:        break;
    }
    return mix;
}

juce::Image paintFace (const Skin& s, juce::Rectangle<int> card, juce::Rectangle<int> detailArea, juce::Rectangle<int> panelArea, juce::Rectangle<int> grilleArea, float scale)
{
    // A software image: the grain is written straight into its pixels
    juce::Image image (juce::Image::ARGB, juce::jmax (1, juce::roundToInt ((float) card.getWidth() * scale)), juce::jmax (1, juce::roundToInt ((float) card.getHeight() * scale)), true, juce::SoftwareImageType());
    const auto r = card.toFloat().reduced (1);
    const auto isPedal = s.lampStyle == LampStyle::stomp;
    const auto round = 9.0f;
    {
        juce::Graphics g (image);
        g.addTransform (juce::AffineTransform::scale (scale));
        g.setGradientFill ({ s.body.brighter (isPedal ? 0.10f : 0.04f), 0, r.getY(), s.body.darker (isPedal ? 0.14f : 0.06f), 0, r.getBottom(), false });
        g.fillRoundedRectangle (r, round);
    }
    roughen (image, r, scale, s.material, s.material == M::tolex && s.body.getPerceivedBrightness() > 0.5f ? 0.35f : 1.0f);
    if (s.hasPanel() && ! panelArea.isEmpty())
    {
        juce::Graphics g (image);
        g.addTransform (juce::AffineTransform::scale (scale));
        const auto p = panelArea.toFloat();
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (p.translated (0, 1.5f).expanded (1), 5);
        g.setGradientFill ({ s.panel.brighter (0.10f), 0, p.getY(), s.panel.darker (0.08f), 0, p.getBottom(), false });
        g.fillRoundedRectangle (p, 4);
    }
    if (s.hasPanel() && ! panelArea.isEmpty())
        roughen (image, panelArea.toFloat().reduced (1), scale, M::brushed, 1);

    juce::Graphics g (image);
    g.addTransform (juce::AffineTransform::scale (scale));
    if (! detailArea.isEmpty())
    {
        if (s.hasScreen())
            drawScreen (g, s.screen, detailArea.expanded (4, 3).toFloat());
        else
            drawMotif (g, s.motif, detailArea.toFloat(), s.ink);
    }
    if (s.motif == D::lanes && ! panelArea.isEmpty())
    {
        // What belongs to A on the left, what belongs to B on the right, down to the buttons
        const auto both = panelArea.withTrimmedTop ((panelArea.getHeight() - 36) / 3).toFloat();
        for (auto strip : { both.withWidth (both.getWidth() / 2 - 2), both.withLeft (both.getCentreX() + 2) })
        {
            g.setColour (juce::Colours::black.withAlpha (0.22f));
            g.fillRoundedRectangle (strip, 6);
            g.setColour (s.ink.withAlpha (0.16f));
            g.drawRoundedRectangle (strip.reduced (0.5f), 6, 1);
        }
    }
    if (s.speakerRows > 0 && ! grilleArea.isEmpty())
        drawGrille (g, s, grilleArea.toFloat());

    // Light on the upper edge, shade on the lower one
    g.setGradientFill ({ juce::Colours::white.withAlpha (0.38f), 0, r.getY(), juce::Colours::black.withAlpha (0.45f), 0, r.getBottom(), false });
    g.drawRoundedRectangle (r.reduced (1), round - 1, 1.4f);
    g.setColour (juce::Colours::black.withAlpha (0.7f));
    g.drawRoundedRectangle (r, round, 1);
    if (isPedal)
    {
        screw (g, r.getX() + 8, r.getY() + 8, 0.6f);
        screw (g, r.getRight() - 8, r.getY() + 8, 2.0f);
        screw (g, r.getX() + 8, r.getBottom() - 8, 1.2f);
        screw (g, r.getRight() - 8, r.getBottom() - 8, 0.1f);
    }
    else
        for (auto left : { true, false })
            for (auto top : { true, false })
                corner (g, r, left, top);
    return image;
}

//==============================================================================
void paintKnob (juce::Graphics& g, juce::Point<float> c, float radius, float angle, KnobStyle style, juce::Colour face, juce::Colour mark, bool hover)
{
    if (hover)
        face = face.brighter (0.18f);
    const auto disc = [c] (float r) { return juce::Rectangle<float> (r * 2, r * 2).withCentre (c); };
    const auto light = [&] (juce::Colour colour, float r) { g.setGradientFill ({ colour.brighter (0.35f), c.x - r * 0.5f, c.y - r, colour.darker (0.45f), c.x + r * 0.5f, c.y + r, false }); };
    const auto line = [&] (float from, float to, float width) { g.setColour (mark); g.drawLine ({ c.getPointOnCircumference (from, angle), c.getPointOnCircumference (to, angle) }, width); };
    const auto fluted = [&] (float r)
    {
        juce::Path p;
        for (int i = 0; i < 72; ++i)
        {
            const auto point = c.getPointOnCircumference (i % 4 < 2 ? r : r * 0.94f, angle + (float) i * pi / 36);
            i == 0 ? p.startNewSubPath (point) : p.lineTo (point);
        }
        p.closeSubPath();
        g.fillPath (p);
    };

    g.setColour (juce::Colours::black.withAlpha (0.28f));
    g.fillEllipse (disc (radius).translated (0, radius * 0.12f));

    switch (style)
    {
        case KnobStyle::fluted:
            light (face, radius);
            fluted (radius);
            light (face.brighter (0.12f), radius * 0.76f);
            g.fillEllipse (disc (radius * 0.76f));
            line (radius * 0.25f, radius * 0.95f, juce::jmax (1.8f, radius * 0.12f));
            break;
        case KnobStyle::skirted: // a wide foot with the mark on it, and a narrow top
            light (face, radius);
            g.fillEllipse (disc (radius));
            g.setColour (juce::Colours::black.withAlpha (0.35f));
            g.fillEllipse (disc (radius * 0.68f));
            light (face.brighter (0.10f), radius * 0.62f);
            fluted (radius * 0.62f);
            line (radius * 0.40f, radius * 0.96f, juce::jmax (1.8f, radius * 0.11f));
            break;
        case KnobStyle::pointer: // the whole top points
        {
            light (face, radius);
            g.fillEllipse (disc (radius * 0.80f));
            juce::Path p;
            p.startNewSubPath (0, -radius);
            p.lineTo (radius * 0.27f, -radius * 0.30f);
            p.quadraticTo (radius * 0.36f, radius * 0.40f, radius * 0.24f, radius * 0.86f);
            p.lineTo (-radius * 0.24f, radius * 0.86f);
            p.quadraticTo (-radius * 0.36f, radius * 0.40f, -radius * 0.27f, -radius * 0.30f);
            p.closeSubPath();
            p.applyTransform (juce::AffineTransform::rotation (angle).translated (c));
            light (face.brighter (0.22f), radius);
            g.fillPath (p);
            g.setColour (juce::Colours::black.withAlpha (0.4f));
            g.strokePath (p, juce::PathStrokeType (0.8f));
            line (radius * 0.30f, radius * 0.92f, juce::jmax (1.6f, radius * 0.10f));
            break;
        }
        case KnobStyle::capped: // a metal lid; its colour is lighter than a black foot
        {
            const auto dark = face.getBrightness() < 0.4f;
            light (dark ? face : juce::Colour (0xff26282b), radius);
            fluted (radius);
            const auto lid = dark ? juce::Colour (0xffd3b264) : face;
            g.setGradientFill ({ lid.brighter (0.4f), c.x - radius * 0.5f, c.y - radius * 0.6f, lid.darker (0.35f), c.x + radius * 0.5f, c.y + radius * 0.6f, false });
            g.fillEllipse (disc (radius * 0.72f));
            line (radius * 0.18f, radius * 0.70f, juce::jmax (1.8f, radius * 0.12f));
            break;
        }
    }
}

void paintLamp (juce::Graphics& g, juce::Rectangle<float> area, LampStyle style, juce::Colour colour, bool on, bool hover)
{
    const auto c = area.getCentre();
    const auto size = juce::jmin (area.getWidth(), area.getHeight());
    const auto disc = [c] (float d) { return juce::Rectangle<float> (d, d).withCentre (c); };

    if (on)
    {
        g.setGradientFill ({ colour.withAlpha (0.55f), c.x, c.y, colour.withAlpha (0.0f), c.x, c.y - size * 0.5f, true });
        g.fillEllipse (disc (size));
    }
    // The metal around it
    g.setGradientFill ({ juce::Colour (hover ? 0xffffffff : 0xffe3e6e8), c.x, c.y - size * 0.4f, juce::Colour (0xff62676d), c.x, c.y + size * 0.4f, false });
    if (style == LampStyle::jewel)
        g.fillEllipse (disc (size * 0.74f));
    else
    {
        juce::Path nut;
        nut.addPolygon (c, 6, size * 0.40f, pi / 6);
        g.fillPath (nut);
    }
    g.setColour (juce::Colour (0xff1a1b1d));
    g.fillEllipse (disc (size * 0.56f));

    const auto lens = disc (size * (style == LampStyle::jewel ? 0.50f : 0.42f));
    const auto glass = on ? colour : colour.withMultipliedSaturation (0.55f).withMultipliedBrightness (0.30f);
    g.setGradientFill ({ glass.brighter (on ? 0.9f : 0.15f), c.x - size * 0.05f, c.y - size * 0.08f, glass, c.x, c.y + size * 0.2f, true });
    g.fillEllipse (lens);
    if (style == LampStyle::jewel)
    {
        g.setColour (juce::Colours::white.withAlpha (on ? 0.35f : 0.12f));
        for (int i = 0; i < 6; ++i)
            g.drawLine ({ c, c.getPointOnCircumference (lens.getWidth() / 2, (float) i * pi / 3) }, 0.8f);
    }
}
} // namespace style
