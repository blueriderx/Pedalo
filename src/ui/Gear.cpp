#include "Gear.h"
#include <PedaloData.h>

namespace style
{
namespace
{
juce::Image load (const juce::String& name)
{
    int size = 0;
    const auto* data = PedaloData::getNamedResource ((name.removeCharacters ("-") + "_webp").toRawUTF8(), size);
    jassert (data != nullptr);
    if (data == nullptr)
        return {};
    return juce::SoftwareImageType().convert (juce::ImageFileFormat::loadFrom (data, (size_t) size)).convertedToFormat (juce::Image::ARGB);
}

/** Every pixel is the mean of what it covers. JUCE looks at four pixels at most, which makes fine print and cloth flicker when made smaller. */
juce::Image resized (const juce::Image& source, int width, int height)
{
    width = juce::jmax (1, width);
    height = juce::jmax (1, height);
    if (! source.isValid() || (width == source.getWidth() && height == source.getHeight()))
        return source;
    if (width > source.getWidth() || height > source.getHeight())
        return source.rescaled (width, height, juce::Graphics::highResamplingQuality);

    struct Span { int first; std::vector<float> weights; };
    const auto spans = [] (int from, int to)
    {
        std::vector<Span> all;
        const auto step = (double) from / to;
        for (int i = 0; i < to; ++i)
        {
            const auto a = i * step, b = juce::jmin ((double) from, a + step);
            Span s { (int) a, {} };
            for (int k = s.first; k < from && k < b; ++k)
                s.weights.push_back ((float) ((juce::jmin (b, k + 1.0) - juce::jmax (a, (double) k)) / step));
            all.push_back (std::move (s));
        }
        return all;
    };
    const auto across = spans (source.getWidth(), width), down = spans (source.getHeight(), height);

    juce::Image result (juce::Image::ARGB, width, height, true, juce::SoftwareImageType());
    const juce::Image::BitmapData in (source, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData out (result, juce::Image::BitmapData::writeOnly);
    std::vector<float> rows ((size_t) (source.getHeight() * width * 4));
    for (int y = 0; y < source.getHeight(); ++y)
        for (int x = 0; x < width; ++x)
        {
            auto* sum = rows.data() + (size_t) ((y * width + x) * 4);
            const auto& s = across[(size_t) x];
            const auto* p = in.getPixelPointer (s.first, y);
            for (auto w : s.weights)
                for (int c = 0; c < 4; ++c)
                    sum[c] += w * (float) *p++;
        }
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            const auto& s = down[(size_t) y];
            auto* p = out.getPixelPointer (x, y);
            for (int c = 0; c < 4; ++c)
            {
                float sum = 0;
                for (size_t k = 0; k < s.weights.size(); ++k)
                    sum += s.weights[k] * rows[((size_t) s.first + k) * (size_t) width * 4 + (size_t) (x * 4 + c)];
                p[c] = (juce::uint8) juce::jlimit (0, 255, juce::roundToInt (sum));
            }
        }
    return result;
}

/** What has been decoded so far. Goes away with the message loop, as images must. */
struct Store : juce::DeletedAtShutdown
{
    Store()
    {
        const auto json = juce::JSON::parse (juce::String::fromUTF8 (PedaloData::gear_json, PedaloData::gear_jsonSize));
        frames = json["frames"];
        columns = json["columns"];
        sweep = juce::degreesToRadians ((float) json["sweep"]);
        const auto point = [] (const juce::var& v) { return juce::Point<float> ((float) v[0], (float) v[1]); };
        const auto area = [] (const juce::var& v) { return v.isArray() ? juce::Rectangle<float> ((float) v[0], (float) v[1], (float) v[2], (float) v[3]) : juce::Rectangle<float>(); };
        for (auto& [id, v] : json["gear"].getDynamicObject()->getProperties())
        {
            Gear g;
            g.name = id.toString();
            g.width = v["w"];
            g.height = v["h"];
            g.knob = v["knob"];
            g.knobRadius = v["r"];
            for (auto* set : { "knobs", "toggles" })
                for (auto& [param, place] : v[set].getDynamicObject()->getProperties())
                    g.controls[param.toString()] = point (place);
            g.lamp = point (v["lamp"]);
            g.lampRadius = v["lamp"][2];
            g.power = point (v["switch"]);
            g.powerRadius = v["switch"][2];
            g.text = area (v["text"]);
            g.badge = area (v["badge"]);
            g.grille = area (v["grille"]);
            g.ink = juce::Colour::fromString ("ff" + v["ink"].toString());
            g.screen = area (v["screen"]);
            if (const auto label = v["write"].toString(); label.isNotEmpty())
                g.label = juce::Colour::fromString ("ff" + label);
            g.isPedal = v["pedal"];
            gear[g.name] = g;
        }
    }
    ~Store() override { clearSingletonInstance(); }
    JUCE_DECLARE_SINGLETON_INLINE (Store, false)

    const juce::Image& picture (const juce::String& name)
    {
        auto& i = pictures[name];
        if (! i.isValid())
            i = load (name);
        return i;
    }

    /** One of the pictures on a sheet, `size` pixels wide. */
    juce::Image frame (const juce::String& name, int index, int across, int down, int size)
    {
        if (sheets.size() > 16) // the sizes that were passed while zooming
            sheets.clear();
        auto& sheet = sheets[{ name, size }];
        if (! sheet.isValid())
            sheet = resized (picture (name), size * across, size * down);
        // A copy: with some renderers, drawing a part of an image hands over all of it
        return sheet.getClippedImage ({ index % across * size, index / across * size, size, size }).createCopy();
    }

    // On Windows, decoding makes native images, and JUCE drops the graphics device (0.1 s to set up) with the last of them
    const juce::Image keepsDevice { juce::Image::ARGB, 1, 1, true };
    std::map<juce::String, Gear> gear;
    std::map<juce::String, juce::Image> pictures;
    std::map<std::pair<juce::String, int>, juce::Image> sheets;
    int frames = 1, columns = 1;
    float sweep = 1;
};

/** Draws one frame, which is `width` points wide, around a place. */
void paintFrame (juce::Graphics& g, const juce::String& name, int index, int across, int down, juce::Point<float> centre, float width, float turn, bool hover)
{
    const auto density = juce::jlimit (0.5f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const auto size = juce::jmax (8, juce::roundToInt (width * density));
    const auto image = Store::getInstance()->frame (name, index, across, down, size);
    const auto half = (float) size / 2;
    const auto place = juce::AffineTransform::translation (-half, -half).rotated (turn).scaled (width / (float) size).translated (centre);
    g.setOpacity (1);
    g.drawImageTransformed (image, place);
    if (hover)
    {
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.fillEllipse (juce::Rectangle<float> (width * 0.6f, width * 0.6f).withCentre (centre));
    }
}
} // namespace

const Gear* gearFor (const Block& b)
{
    if (b.lane != Lane::main)
        return nullptr;
    const auto name = [&b]() -> juce::String
    {
        switch (b.type)
        {
            case BlockType::compressor: return "compressor";
            case BlockType::wah:        return "wah";
            case BlockType::fuzz:       return "fuzz";
            case BlockType::overdrive:  return "overdrive";
            case BlockType::distortion: return "distortion";
            case BlockType::sustainer:  return "sustainer";
            case BlockType::phaser:     return "phaser";
            case BlockType::chorus:     return "chorus";
            case BlockType::tremolo:    return "tremolo";
            case BlockType::delay:      return "delay";
            case BlockType::reverb:     return "reverb";
            case BlockType::amp:        return "amp-" + juce::String (juce::roundToInt (b.param ("model")->get()));
            case BlockType::cabinet:    return "cabinet-" + juce::String (juce::roundToInt (b.param ("model")->get()));
            case BlockType::studioCompressor: return "studioCompressor";
            case BlockType::highGain:         return "highGain";
            case BlockType::flanger:          return "flanger";
            case BlockType::digitalDelay:     return "digitalDelay";
            case BlockType::trebleBoost:      return "trebleBoost";
            case BlockType::transparentDrive: return "transparentDrive";
            case BlockType::goldDrive:        return "goldDrive";
            case BlockType::bluesDrive:       return "bluesDrive";
            case BlockType::orangeDistortion: return "orangeDistortion";
            case BlockType::opAmpFuzz:        return "opAmpFuzz";
            case BlockType::cleanBoost:       return "cleanBoost";
            case BlockType::graphicEq:        return "graphicEq";
            case BlockType::acoustic:         return "acoustic";
            case BlockType::vibrato:          return "vibrato";
            case BlockType::octaver:          return "octaver";
            case BlockType::pitch:            return "pitch";
            case BlockType::volume:           return "volume";
            case BlockType::noiseReducer:     return "noiseReducer";
            case BlockType::gate:       return "gate";
            case BlockType::nam:        return "nam";
            case BlockType::eq:         return "eq";
            case BlockType::ir:         return "ir";
            case BlockType::plugin: case BlockType::mix: break;
        }
        return {};
    }();
    if (name.isEmpty())
        return nullptr;
    auto& all = Store::getInstance()->gear;
    const auto found = all.find (name);
    return found != all.end() ? &found->second : nullptr;
}

juce::Image gearFace (const Gear& g, float scale)
{
    return resized (Store::getInstance()->picture (g.name), juce::roundToInt ((float) g.width * scale), juce::roundToInt ((float) g.height * scale));
}

void paintGearKnob (juce::Graphics& g, const juce::String& kind, juce::Point<float> centre, float radius, float angle, bool hover)
{
    auto& store = *Store::getInstance();
    const auto a = angle - juce::MathConstants<float>::twoPi; // JUCE counts from the turn before
    const auto step = 2 * store.sweep / (float) (store.frames - 1);
    const auto index = juce::jlimit (0, store.frames - 1, juce::roundToInt ((a + store.sweep) / step));
    // The nearest picture, turned by the few degrees that are left: the light on it stays where it was
    paintFrame (g, kind, index, store.columns, store.frames / store.columns, centre, radius * 3, a - ((float) index * step - store.sweep), hover);
}

void paintGearToggle (juce::Graphics& g, juce::Point<float> centre, float radius, bool on, bool hover)
{
    paintFrame (g, "toggle", on ? 1 : 0, 2, 1, centre, radius * 80 / 17, 0, hover); // its nut has a radius of 17 on a picture of 80
}

void paintGearLight (juce::Graphics& g, juce::Point<float> c, float radius, juce::Colour colour)
{
    const auto disc = [c] (float r) { return juce::Rectangle<float> (r * 2, r * 2).withCentre (c); };
    g.setGradientFill ({ colour.withAlpha (0.60f), c.x, c.y, colour.withAlpha (0.0f), c.x, c.y - radius * 3.4f, true });
    g.fillEllipse (disc (radius * 3.4f));
    g.setGradientFill ({ colour.brighter (1.4f), c.x - radius * 0.2f, c.y - radius * 0.3f, colour, c.x, c.y + radius, true });
    g.fillEllipse (disc (radius));
    g.setColour (juce::Colours::white.withAlpha (0.75f));
    g.fillEllipse (juce::Rectangle<float> (radius * 0.55f, radius * 0.4f).withCentre (c.translated (-radius * 0.25f, -radius * 0.4f)));
}
} // namespace style
