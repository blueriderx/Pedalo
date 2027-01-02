#pragma once
#include <array>
#include <functional>
#include "Scales.h"

/** A backing track elsewhere: a video, a stream or a file, and what its title says. Nothing is played or downloaded here. */
struct JamTrack
{
    /** id: YouTube's for a video there, else the link itself, and "file:///…" for a file on this computer. Checked by shape, and never with a space. */
    juce::String id, name, keyText;
    std::vector<int> styles;        // into JamTracks::styles()
    std::optional<music::Key> key;  // nothing if it isn't stated
    int bpm = 0, channel = 0;       // bpm 0: not stated

    enum class Kind { youtube, vimeo, soundcloud, stream, file };
    Kind kind() const { return kindOf (id); }
    static Kind kindOf (const juce::String& id);
    juce::String url() const; // for a browser; empty for a file
    juce::File file() const;
    juce::String place() const; // whose it is, if no channel says so: "soundcloud.com"
    juce::String keyName() const; // "A minor"
};

/** The player's own list, the newest first, and what goes with it. The app brings no tracks of its own. */
class JamTracks
{
public:
    /** state: where the tracks, stars, recent ones and the choices on the page are kept; may be no file (tests). */
    explicit JamTracks (juce::File state);

    struct Style { const char *id, *korean, *english; int parents[2]; };
    static const std::vector<Style>& styles();

    std::vector<JamTrack> tracks;
    juce::StringArray channels;
    const JamTrack* find (const juce::String& id) const;

    enum class View { all, favourites, recent };
    enum Facet { style, key, tempo, channel, numFacets };
    struct Filter
    {
        View view = View::all;
        juce::String search;
        std::array<int, numFacets> chosen { -1, -1, -1, -1 }; // -1: any
    };
    /** Indices into tracks. Every word searched for has to be in the name, styles, key or channel, in any order. */
    std::vector<int> matching (const Filter&, int exceptFacet = -1) const;
    struct Option { int value; juce::String label; int count; };
    /** What can be chosen, with how many tracks it would leave, given the other filters. */
    std::vector<Option> options (const Filter&, Facet) const;

    bool isFavourite (const juce::String& id) const { return favourites.contains (id); }
    void toggleFavourite (const juce::String& id);
    void noteRecent (const juce::String& id);

    // ---- Changes by the player. These move tracks around: look up what you hold again, by id.
    struct Details
    {
        juce::String id, name, channel, key; // key: "Am", "Bb", "D dorian", or nothing
        int bpm = 0;
        std::vector<int> styles;
    };
    /** False if it isn't a video id, has no name, or is in the list already. */
    bool add (const Details&);
    bool change (const Details&);
    void remove (const juce::String& id);
    /** What a track would be known by: of a link, or the path of a file of sound or video that is there; empty if it is neither. */
    static juce::String idIn (const juce::String& text);
    static juce::String idOf (const juce::File&);
    static bool isMedia (const juce::File&); // by its name
    static const char* mediaTypes; // for a file chooser
    /** A title for a file or a link that has none of its own. */
    static juce::String nameFrom (const juce::String& id);
    /** Where to ask for the title of a video or a track; empty if the place has no such service. */
    static juce::URL titleService (const juce::String& id);
    /** The video that a link, or a text with one in it, leads to; empty if none. */
    static juce::String videoIdIn (const juce::String& text);
    /** Key, tempo and styles, as far as the title of a video states them. */
    static Details readTitle (const juce::String& title);

    // The choices on the page
    int volume = 100, scale = music::minorPentatonic, root = 9, instrument = 0, tuning = 0;
    void save() const;

    static bool isVideoId (const juce::String&);
    static bool isId (const juce::String&); // any of the kinds

private:
    std::vector<int> valuesOf (const JamTrack&, int facet) const;
    juce::String haystackOf (const JamTrack&) const;
    bool put (const Details&); // without saving
    std::vector<juce::String> haystacks; // what is searched, in lower case
    juce::StringArray favourites, recent; // newest first
    const juce::File file;
};
