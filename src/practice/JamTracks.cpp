#include "JamTracks.h"
#include "Language.h"
#include <map>
#include <regex>
#include <unordered_map>

static const char* ko (const char8_t* t) { return reinterpret_cast<const char*> (t); }

juce::String JamTrack::keyName() const
{
    if (! key)
        return {};
    const auto root = keyText.substring (0, keyText.length() > 1 && (keyText[1] == '#' || keyText[1] == 'b') ? 2 : 1);
    return root + " " + juce::String (music::modeNames[(int) key->mode]);
}

static juce::String hostOf (const juce::String& link)
{
    auto host = link.fromFirstOccurrenceOf ("://", false, false).upToFirstOccurrenceOf ("/", false, false).upToFirstOccurrenceOf ("?", false, false).upToFirstOccurrenceOf ("#", false, false);
    host = host.fromLastOccurrenceOf ("@", false, false).upToFirstOccurrenceOf (":", false, false).toLowerCase();
    return host.startsWith ("www.") ? host.substring (4) : host;
}

JamTrack::Kind JamTrack::kindOf (const juce::String& id)
{
    if (JamTracks::isVideoId (id))
        return Kind::youtube;
    if (id.startsWith ("file:"))
        return Kind::file;
    const auto host = hostOf (id);
    static const std::regex vimeo (R"(^https?://(?:www\.|player\.)?vimeo\.com/(?:[^?#]*/)?[0-9]{5,12}(?:[/?#].*)?$)", std::regex::icase);
    if (host.endsWith ("vimeo.com") && std::regex_match (id.toStdString(), vimeo))
        return Kind::vimeo;
    return host == "soundcloud.com" || host == "m.soundcloud.com" || host == "on.soundcloud.com" ? Kind::soundcloud : Kind::stream;
}

juce::String JamTrack::url() const
{
    const auto k = kind();
    return k == Kind::youtube ? "https://www.youtube.com/watch?v=" + id : k == Kind::file ? juce::String() : id;
}

juce::File JamTrack::file() const { return kind() == Kind::file ? juce::URL (id).getLocalFile() : juce::File(); }

juce::String JamTrack::place() const
{
    const auto k = kind();
    return k == Kind::youtube ? "YouTube" : k == Kind::file ? tr (u8"내 파일", u8"My file") : hostOf (id);
}

const std::vector<JamTracks::Style>& JamTracks::styles()
{
    // A kind of another (the parents) is found under that as well
    static const std::vector<Style> all {
        { "blues", ko (u8"블루스"), "Blues", { -1, -1 } },            { "rock", ko (u8"록"), "Rock", { -1, -1 } },
        { "blues-rock", ko (u8"블루스 록"), "Blues rock", { 0, 1 } }, { "hard-rock", ko (u8"하드 록"), "Hard rock", { 1, -1 } },
        { "classic-rock", ko (u8"클래식 록"), "Classic rock", { 1, -1 } }, { "southern", ko (u8"서던"), "Southern", { -1, -1 } },
        { "metal", ko (u8"메탈"), "Metal", { -1, -1 } },              { "funk", ko (u8"펑크"), "Funk", { -1, -1 } },
        { "soul", ko (u8"소울"), "Soul", { -1, -1 } },                { "jazz", ko (u8"재즈"), "Jazz", { -1, -1 } },
        { "gypsy-jazz", ko (u8"집시 재즈"), "Gypsy jazz", { 9, -1 } }, { "bossa", ko (u8"보사노바"), "Bossa nova", { 9, 15 } },
        { "pop", ko (u8"팝"), "Pop", { -1, -1 } },                    { "indie", ko (u8"인디"), "Indie", { -1, -1 } },
        { "country", ko (u8"컨트리"), "Country", { -1, -1 } },        { "latin", ko (u8"라틴"), "Latin", { -1, -1 } },
        { "reggae", ko (u8"레게"), "Reggae", { -1, -1 } },            { "acoustic", ko (u8"어쿠스틱"), "Acoustic", { -1, -1 } },
        { "synthwave", ko (u8"신스웨이브"), "Synthwave", { -1, -1 } }, { "psychedelic", ko (u8"사이키델릭"), "Psychedelic", { -1, -1 } },
        { "cinematic", ko (u8"시네마틱"), "Cinematic", { -1, -1 } },  { "atmospheric", ko (u8"분위기"), "Atmospheric", { -1, -1 } },
        { "ballad", ko (u8"발라드"), "Ballad", { -1, -1 } },          { "groove", ko (u8"그루브"), "Groove", { -1, -1 } },
        { "chill", ko (u8"잔잔한"), "Chill", { -1, -1 } } };
    return all;
}

bool JamTracks::isVideoId (const juce::String& id)
{
    return id.length() == 11 && id.containsOnly ("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-");
}

JamTracks::JamTracks (juce::File state) : file (std::move (state))
{
    if (const auto xml = juce::parseXML (file); xml != nullptr && xml->hasTagName ("JAMTRACKS"))
    {
        const auto ids = [&xml] (const char* name, int most)
        {
            juce::StringArray good;
            for (auto& id : juce::StringArray::fromTokens (xml->getStringAttribute (name), " ", {}))
                if (isId (id) && good.size() < most)
                    good.addIfNotAlreadyThere (id);
            return good;
        };
        for (auto* x : xml->getChildWithTagNameIterator ("TRACK"))
        {
            Details d { x->getStringAttribute ("id"), x->getStringAttribute ("name"), x->getStringAttribute ("channel"), x->getStringAttribute ("key"), x->getIntAttribute ("bpm"), {} };
            for (auto& name : juce::StringArray::fromTokens (x->getStringAttribute ("styles"), " ", {}))
                for (int i = 0; i < (int) styles().size(); ++i)
                    if (name == styles()[(size_t) i].id)
                        d.styles.push_back (i);
            put (d);
        }
        favourites = ids ("favourites", 5000);
        recent = ids ("recent", 30);
        volume = juce::jlimit (0, 100, xml->getIntAttribute ("volume", volume));
        scale = juce::jlimit (0, (int) music::scales().size() - 1, xml->getIntAttribute ("scale", scale));
        root = juce::jlimit (0, 11, xml->getIntAttribute ("root", root));
        instrument = juce::jlimit (0, (int) music::instruments().size() - 1, xml->getIntAttribute ("instrument", instrument));
        tuning = juce::jlimit (0, (int) music::instruments()[(size_t) instrument].tunings.size() - 1, xml->getIntAttribute ("tuning", tuning));
    }
}

void JamTracks::save() const
{
    if (file == juce::File())
        return;
    juce::XmlElement xml ("JAMTRACKS");
    xml.setAttribute ("favourites", favourites.joinIntoString (" "));
    xml.setAttribute ("recent", recent.joinIntoString (" "));
    xml.setAttribute ("volume", volume);
    xml.setAttribute ("scale", scale);
    xml.setAttribute ("root", root);
    xml.setAttribute ("instrument", instrument);
    xml.setAttribute ("tuning", tuning);
    for (auto t = tracks.rbegin(); t != tracks.rend(); ++t) // the oldest first, as each goes to the front
    {
        auto* x = xml.createNewChildElement ("TRACK");
        x->setAttribute ("id", t->id);
        x->setAttribute ("name", t->name);
        x->setAttribute ("channel", channels[t->channel]);
        x->setAttribute ("key", t->keyText);
        x->setAttribute ("bpm", t->bpm);
        juce::StringArray names;
        for (auto i : t->styles)
            names.add (styles()[(size_t) i].id);
        x->setAttribute ("styles", names.joinIntoString (" "));
    }
    xml.writeTo (file);
}

juce::String JamTracks::haystackOf (const JamTrack& t) const
{
    juce::String hay (t.name + " " + t.keyText + " " + t.keyName() + " " + channels[t.channel]);
    for (auto s : t.styles)
        hay << " " << juce::String::fromUTF8 (styles()[(size_t) s].korean) << " " << styles()[(size_t) s].english;
    return hay.toLowerCase();
}

bool JamTracks::put (const Details& d)
{
    const auto old = std::find_if (tracks.begin(), tracks.end(), [&d] (auto& t) { return t.id == d.id; });
    const auto name = d.name.trim().substring (0, 200);
    if (! isId (d.id) || name.isEmpty())
        return false;
    JamTrack t;
    t.id = d.id;
    t.name = name;
    if (const auto k = music::parseKey (d.key))
    {
        t.key = k;
        t.keyText = d.key;
    }
    t.bpm = juce::jlimit (0, 400, d.bpm);
    for (auto s : d.styles)
        if (juce::isPositiveAndBelow (s, (int) styles().size()) && std::find (t.styles.begin(), t.styles.end(), s) == t.styles.end())
            t.styles.push_back (s);
    const auto by = d.channel.trim().substring (0, 100);
    t.channel = channels.indexOf (by);
    if (t.channel < 0)
    {
        t.channel = channels.size();
        channels.add (by);
    }
    const auto hay = haystackOf (t);
    if (old != tracks.end())
    {
        haystacks[(size_t) (old - tracks.begin())] = hay;
        *old = std::move (t);
    }
    else // the newest in front, where it is seen
    {
        haystacks.insert (haystacks.begin(), hay);
        tracks.insert (tracks.begin(), std::move (t));
    }
    return true;
}

bool JamTracks::add (const Details& d)
{
    if (find (d.id) != nullptr || ! put (d))
        return false;
    save();
    return true;
}

bool JamTracks::change (const Details& d)
{
    if (find (d.id) == nullptr || ! put (d))
        return false;
    save();
    return true;
}

void JamTracks::remove (const juce::String& id)
{
    const auto t = std::find_if (tracks.begin(), tracks.end(), [&id] (auto& x) { return x.id == id; });
    if (t == tracks.end())
        return;
    haystacks.erase (haystacks.begin() + (t - tracks.begin()));
    tracks.erase (t);
    favourites.removeString (id);
    recent.removeString (id);
    save();
}

bool JamTracks::isId (const juce::String& id)
{
    if (isVideoId (id))
        return true;
    if (id.length() > 2000 || id.containsAnyOf (" \"<>\\^`{|}") || std::any_of (id.begin(), id.end(), [] (auto c) { return c < 33 || c == 127; }))
        return false;
    return id.startsWith ("file:///") ? isMedia (juce::URL (id).getLocalFile())
                                      : (id.startsWith ("https://") || id.startsWith ("http://")) && hostOf (id).isNotEmpty();
}

const char* JamTracks::mediaTypes = "*.mp3;*.m4a;*.aac;*.wav;*.flac;*.ogg;*.opus;*.mp4;*.m4v;*.webm;*.mov";

bool JamTracks::isMedia (const juce::File& f) { return f.hasFileExtension (juce::String (mediaTypes).removeCharacters ("*.")); }

juce::String JamTracks::idOf (const juce::File& f) { return juce::URL (f).toString (false); }

juce::String JamTracks::idIn (const juce::String& text)
{
    if (const auto video = videoIdIn (text); video.isNotEmpty())
        return video;
    const auto t = text.trim().unquoted(); // as Explorer copies a path
    if (juce::File::isAbsolutePath (t) && ! t.containsAnyOf ("\r\n"))
    {
        const juce::File f (t);
        return f.existsAsFile() && isMedia (f) ? idOf (f) : juce::String();
    }
    const auto scheme = t.upToFirstOccurrenceOf ("://", true, false).toLowerCase();
    const auto link = scheme + t.substring (scheme.length());
    const auto host = hostOf (link);
    if ((scheme != "https://" && scheme != "http://") || ! isId (link) || host == "youtu.be" || host == "youtube.com" || host.endsWith (".youtube.com")) // YouTube, but no video
        return {};
    return link;
}

juce::String JamTracks::nameFrom (const juce::String& id)
{
    const auto k = JamTrack::kindOf (id);
    if (k == JamTrack::Kind::file)
        return juce::URL (id).getLocalFile().getFileNameWithoutExtension();
    if (k != JamTrack::Kind::stream)
        return {};
    const auto path = id.fromFirstOccurrenceOf ("://", false, false).upToFirstOccurrenceOf ("?", false, false).upToFirstOccurrenceOf ("#", false, false).trimCharactersAtEnd ("/");
    if (! path.containsChar ('/'))
        return hostOf (id);
    const auto last = juce::URL::removeEscapeChars (path.fromLastOccurrenceOf ("/", false, false).replace ("+", "%2B"));
    const auto dot = last.lastIndexOfChar ('.');
    return (dot > 0 && last.length() - dot <= 5 ? last.substring (0, dot) : last).replaceCharacter ('_', ' ').trim();
}

juce::URL JamTracks::titleService (const juce::String& id)
{
    JamTrack t;
    t.id = id;
    const auto ask = [&t] (const char* service) { return juce::URL (service).withParameter ("url", t.url()).withParameter ("format", "json"); };
    switch (t.kind())
    {
        case JamTrack::Kind::youtube:    return ask ("https://www.youtube.com/oembed");
        case JamTrack::Kind::vimeo:      return ask ("https://vimeo.com/api/oembed.json");
        case JamTrack::Kind::soundcloud: return ask ("https://soundcloud.com/oembed");
        default:                         return {};
    }
}

juce::String JamTracks::videoIdIn (const juce::String& text)
{
    const auto t = text.trim();
    if (isVideoId (t))
        return t;
    static const std::regex link (R"((?:^|[\s/.])(?:youtu\.be/|(?:youtube|youtube-nocookie)\.com/(?:(?:embed|shorts|live|v)/|(?:watch)?\?(?:[^\s#]*&)?v=))([A-Za-z0-9_-]{11})(?![A-Za-z0-9_-]))");
    std::smatch m;
    const auto s = t.substring (0, 2000).toStdString();
    return std::regex_search (s, m, link) ? juce::String (m[1].str()) : juce::String();
}

JamTracks::Details JamTracks::readTitle (const juce::String& title)
{
    Details d;
    d.name = title.trim();
    const auto s = title.substring (0, 300).toStdString();
    std::smatch m;
    static const std::regex tempo (R"((?:^|[^0-9])([0-9]{2,3})\s*bpm)", std::regex::icase);
    if (std::regex_search (s, m, tempo))
        d.bpm = juce::String (m[1].str()).getIntValue();
    // A letter alone may be a word, and so may "a minor": it needs its mode, or "key of" in front. Sharps and flats are also written out.
    static const std::regex key (R"((?:^|[^A-Za-z#])([A-G])(#|b|[ -]?sharp|[ -]?flat)?(m(?![A-Za-z])|[ -]*(?:minor|min|major|maj|dorian|phrygian|lydian|mixolydian|locrian)(?![A-Za-z])))", std::regex::icase);
    static const std::regex keyOf (R"(key\s+of\s+([A-G])(#|b)?(?![A-Za-z#]))", std::regex::icase);
    const auto accidental = [] (const juce::String& a) { return a.containsIgnoreCase ("sharp") || a == "#" ? "#" : a.isNotEmpty() ? "b" : ""; };
    if (std::regex_search (s, m, key) && (m[1].str()[0] < 'a' || (m[3].length() > 2 && m[1].str() != "a")))
    {
        const auto root = juce::String (m[1].str()).toUpperCase() + accidental (m[2].str());
        const auto mode = juce::String (m[3].str()).trimCharactersAtStart (" -");
        const auto lower = mode.toLowerCase();
        d.key = mode == "M" || lower.startsWith ("maj") ? root : lower == "m" || lower.startsWith ("min") ? root + "m" : root + " " + lower;
    }
    else if (std::regex_search (s, m, keyOf))
        d.key = juce::String (m[1].str()).toUpperCase() + accidental (m[2].str());
    if (! music::parseKey (d.key))
        d.key = {};
    // The more particular kinds say it all: "blues rock" isn't also listed as blues and as rock
    const auto words = " " + title.toLowerCase().replaceCharacters ("-_/|()[],.:", "           ") + " ";
    for (int i = 0; i < (int) styles().size(); ++i)
        if (words.contains (" " + juce::String (styles()[(size_t) i].english).toLowerCase() + " ") || title.contains (juce::String::fromUTF8 (styles()[(size_t) i].korean)))
            d.styles.push_back (i);
    const auto all = d.styles;
    for (auto i : all)
        for (auto p : styles()[(size_t) i].parents)
            d.styles.erase (std::remove (d.styles.begin(), d.styles.end(), p), d.styles.end());
    if (d.styles.size() > 2)
        d.styles.resize (2);
    return d;
}

const JamTrack* JamTracks::find (const juce::String& id) const
{
    const auto t = std::find_if (tracks.begin(), tracks.end(), [&id] (auto& x) { return x.id == id; });
    return t != tracks.end() ? &*t : nullptr;
}

void JamTracks::toggleFavourite (const juce::String& id)
{
    if (favourites.contains (id))
        favourites.removeString (id);
    else
        favourites.insert (0, id);
    save();
}

void JamTracks::noteRecent (const juce::String& id)
{
    recent.removeString (id);
    recent.insert (0, id);
    recent.removeRange (30, recent.size());
    save();
}

std::vector<int> JamTracks::valuesOf (const JamTrack& t, int facet) const
{
    switch (facet)
    {
        case style:
        {
            auto all = t.styles;
            for (auto s : t.styles)
                for (auto p : styles()[(size_t) s].parents)
                    if (p >= 0 && std::find (all.begin(), all.end(), p) == all.end())
                        all.push_back (p);
            return all;
        }
        case key:     return t.key ? std::vector<int> { t.key->id() } : std::vector<int>();
        case tempo:   return t.bpm > 0 ? std::vector<int> { t.bpm < 80 ? 0 : t.bpm < 120 ? 1 : 2 } : std::vector<int>();
        case channel: return { t.channel };
        default:      return {};
    }
}

std::vector<int> JamTracks::matching (const Filter& f, int except) const
{
    auto words = juce::StringArray::fromTokens (f.search.toLowerCase(), " ", {});
    words.removeEmptyStrings();
    const auto fits = [&] (int i)
    {
        const auto& t = tracks[(size_t) i];
        for (int facet = 0; facet < numFacets; ++facet)
            if (const auto wanted = f.chosen[(size_t) facet]; wanted >= 0 && facet != except)
                if (const auto v = valuesOf (t, facet); std::find (v.begin(), v.end(), wanted) == v.end())
                    return false;
        return std::all_of (words.begin(), words.end(), [&] (auto& w)
        {
            const auto& hay = haystacks[(size_t) i];
            if (w.length() > 2)
                return hay.contains (w);
            // "bb" is a key, and not meant to find "Robben": short words count at the start of a word
            for (int at = hay.indexOf (w); at >= 0; at = hay.indexOf (at + 1, w))
                if (at == 0 || ! juce::CharacterFunctions::isLetterOrDigit (hay[at - 1]))
                    return true;
            return false;
        });
    };
    std::vector<int> found;
    if (f.view == View::all)
    {
        for (int i = 0; i < (int) tracks.size(); ++i)
            if (fits (i))
                found.push_back (i);
    }
    else
        for (auto& id : f.view == View::favourites ? favourites : recent)
            if (const auto* t = find (id); t != nullptr && fits ((int) (t - tracks.data())))
                found.push_back ((int) (t - tracks.data()));
    return found;
}

std::vector<JamTracks::Option> JamTracks::options (const Filter& f, Facet facet) const
{
    std::map<int, int> counts;
    for (auto i : matching (f, facet))
        for (auto v : valuesOf (tracks[(size_t) i], facet))
            ++counts[v];
    if (const auto now = f.chosen[(size_t) facet]; now >= 0)
        counts.try_emplace (now, 0);
    std::vector<Option> result;
    for (auto [value, count] : counts)
    {
        juce::String label;
        if (facet == style)
            label = language::korean() ? juce::String::fromUTF8 (styles()[(size_t) value].korean) : juce::String (styles()[(size_t) value].english);
        else if (facet == key)
        {
            const auto root = value / 8;
            const auto sharp = music::noteName (root, false), flat = music::noteName (root, true);
            label = (sharp == flat ? sharp : sharp + "/" + flat) + " " + music::modeNames[value % 8];
        }
        else if (facet == tempo)
            label = value == 0 ? tr (u8"느림 (80 미만)", u8"Slow (under 80)") : value == 1 ? tr (u8"보통 (80~119)", u8"Medium (80-119)") : tr (u8"빠름 (120 이상)", u8"Fast (120 and up)");
        else
            label = channels[value].isNotEmpty() ? channels[value] : tr (u8"채널 없음", u8"No channel");
        result.push_back ({ value, label, count });
    }
    if (facet == channel) // those with the most first
        std::stable_sort (result.begin(), result.end(), [] (auto& a, auto& b) { return a.count > b.count; });
    return result;
}
