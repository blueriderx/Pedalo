#include "PracticeParts.h"
#if JUCE_WINDOWS && PEDALO_VIDEO
 #define WIN32_LEAN_AND_MEAN
 #define NOMINMAX
 #include <windows.h>
#endif

// Backing tracks on YouTube. The video plays in YouTube's own player, in a web view; nothing is downloaded or taken out of it, and
// nothing is asked of YouTube before a track is chosen. Phones open YouTube instead: JUCE's web view needs Java code of its own there.

using namespace style;
using namespace parts;

namespace
{
#if JUCE_IOS || JUCE_ANDROID
constexpr bool isPhone = true;
#else
constexpr bool isPhone = false;
#endif

/** Hues around the circle of fifths: keys that share most notes look alike. */
juce::Colour keyColour (const music::Key& k) { return juce::Colour::fromHSV ((float) ((k.parent() * 7) % 12) / 12.0f, 0.50f, 0.62f, 1.0f); }

juce::String shortKey (const JamTrack& t)
{
    if (! t.key)
        return juce::String (u8"–");
    const auto space = t.keyText.indexOfChar (' ');
    return space < 0 ? t.keyText : t.keyText.substring (0, space + 4);
}

juce::String stylesOf (const JamTrack& t)
{
    juce::StringArray names;
    for (auto s : t.styles)
        names.add (language::korean() ? juce::String::fromUTF8 (JamTracks::styles()[(size_t) s].korean) : juce::String (JamTracks::styles()[(size_t) s].english));
    return names.joinIntoString (", ");
}

#if PEDALO_VIDEO
/** The browser only plays by itself after a click on its page. Here the click was on the list, which it can't know. */
void allowAutoplay()
{
   #if JUCE_WINDOWS
    static const auto once = []
    {
        const auto* name = L"WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS";
        const auto old = juce::SystemStats::getEnvironmentVariable ("WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS", {});
        return SetEnvironmentVariableW (name, (old + " --autoplay-policy=no-user-gesture-required").trim().toWideCharPointer());
    }();
    juce::ignoreUnused (once);
   #endif
}

/** YouTube's embedded player on a page of our own, which passes on the volume and hears about errors. */
class Video : public juce::WebBrowserComponent
{
public:
    Video (const juce::File& folder, const juce::String& videoId, int percent) : WebBrowserComponent (options (folder, this)), id (videoId), volume (percent)
    {
        goToURL (getResourceProviderRoot());
    }

    static bool isSupported (const juce::File& folder) { return areOptionsSupported (options (folder, nullptr)); }

    void setVolume (int percent)
    {
        volume = percent;
        evaluateJavascript ("window.setVolume && setVolume(" + juce::String (percent) + ")");
    }
    void pause() { evaluateJavascript ("window.command && command('pauseVideo')"); }
    std::function<void (int code)> onError;

    bool pageAboutToLoad (const juce::String& url) override { return url.startsWith (getResourceProviderRoot()) || url == "about:blank"; }
    void newWindowAttemptingToLoad (const juce::String& url) override
    {
        if (url.startsWith ("https://"))
            juce::URL (url).launchInDefaultBrowser();
    }

private:
    static Options options (const juce::File& folder, Video* v)
    {
       #if JUCE_WINDOWS
        constexpr auto backend = Options::Backend::webview2;
       #else
        constexpr auto backend = Options::Backend::defaultBackend;
       #endif
        return Options().withKeepPageLoadedWhenBrowserIsHidden()
                        .withBackend (backend)
                        .withWinWebView2Options (Options::WinWebView2().withUserDataFolder (folder).withStatusBarDisabled().withBackgroundColour (juce::Colours::black))
                        .withResourceProvider ([v] (const juce::String& path) { return v != nullptr ? v->serve (path) : std::nullopt; });
    }

    std::optional<Resource> serve (const juce::String& path)
    {
        const auto give = [] (const juce::String& s, const char* type)
        {
            const auto* data = reinterpret_cast<const std::byte*> (s.toRawUTF8());
            return Resource { { data, data + s.getNumBytesAsUTF8() }, type };
        };
        if (path.startsWith ("/error/"))
        {
            juce::MessageManager::callAsync ([safe = SafePointer<Video> (this), code = path.substring (7).getIntValue()] { if (safe != nullptr && safe->onError != nullptr) safe->onError (code); });
            return give ({}, "text/plain");
        }
        if (path != "/")
            return std::nullopt;
        // The player wants to know which page it is on (error 153 without a Referer), and speaks by messages.
        const auto origin = getResourceProviderRoot().trimCharactersAtEnd ("/");
        return give (juce::String (R"(<!DOCTYPE html><html><head><meta charset="utf-8"><meta name="referrer" content="strict-origin-when-cross-origin">
<style>html,body{margin:0;height:100%;background:#000;overflow:hidden}iframe{border:0;width:100%;height:100%;display:block}</style></head><body>
<iframe id="p" allow="autoplay; encrypted-media; picture-in-picture; fullscreen" allowfullscreen referrerpolicy="strict-origin-when-cross-origin"
 src="https://www.youtube-nocookie.com/embed/@ID?enablejsapi=1&autoplay=1&playsinline=1&rel=0&origin=@ORIGIN"></iframe>
<script>
const host='https://www.youtube-nocookie.com',p=document.getElementById('p');let volume=@VOLUME;
function send(m){p.contentWindow.postMessage(JSON.stringify(m),host)}
function command(f,a){send({event:'command',func:f,args:a||[]})}
function setVolume(v){volume=v;command('setVolume',[v]);if(v>0)command('unMute')}
p.onload=()=>send({event:'listening',id:1});
addEventListener('message',e=>{if(e.origin!==host)return;let m;try{m=JSON.parse(e.data)}catch(x){return}
 if(m.event==='onReady'||m.event==='initialDelivery')setVolume(volume);
 if(m.event==='onError')fetch('/error/'+(parseInt(m.info&&m.info.errorCode||m.info)||0))});
</script></body></html>)").replace ("@ID", id).replace ("@ORIGIN", origin).replace ("@VOLUME", juce::String (volume)), "text/html");
    }

    const juce::String id; // checked by JamTracks
    int volume;
};
#else
struct Video : juce::Component // never made
{
    Video (const juce::File&, const juce::String&, int) {}
    static bool isSupported (const juce::File&) { return false; }
    void setVolume (int) {}
    void pause() {}
    std::function<void (int)> onError;
};
#endif

/** Frets 0 to 24 with the notes of the scale; the highest string is on top, as in tablature. */
struct FretBoard : juce::Component
{
    explicit FretBoard (JamTracks& j) : jam (j) { setInterceptsMouseClicks (false, false); }
    static constexpr int frets = 24;

    const std::vector<int>& strings() const { return music::instruments()[(size_t) jam.instrument].tunings[(size_t) jam.tuning].strings; }

    void paint (juce::Graphics& g) override
    {
        const auto& scale = music::scales()[(size_t) jam.scale];
        const auto flats = music::usesFlats (jam.root, jam.scale);
        const auto& open = strings();
        auto r = getLocalBounds().toFloat();
        const auto numbers = r.removeFromTop (18);
        const auto names = r.removeFromLeft (40);
        const auto column = r.getWidth() / (float) (frets + 1), row = juce::jmin (34.0f, r.getHeight() / (float) open.size());
        const auto board = r.withHeight (row * (float) open.size());
        const auto x = [&] (int fret) { return board.getX() + ((float) fret + 0.5f) * column; };
        const auto small = font (juce::jmin (13.0f, column * 0.62f));

        g.setColour (raised.darker (0.25f));
        g.fillRoundedRectangle (board.withTrimmedLeft (column), 4);
        for (auto dot : { 3, 5, 7, 9, 12, 15, 17, 19, 21, 24 })
        {
            g.setColour (outline.withAlpha (0.35f));
            g.fillRect (board.withX (x (dot) - column / 2).withWidth (column));
        }
        g.setFont (small);
        for (int f = 0; f <= frets; ++f)
        {
            g.setColour (f % 12 == 0 || f == 3 || f == 5 || f == 7 || f == 9 || f == 15 || f == 17 || f == 19 || f == 21 ? text : dim);
            g.drawText (juce::String (f), juce::Rectangle<float> (x (f) - column, numbers.getY(), 2 * column, numbers.getHeight()), juce::Justification::centred);
            if (f > 0)
            {
                g.setColour (f == 1 ? accent : outline); // the nut
                g.fillRect (x (f) - column / 2 - (f == 1 ? 1.5f : 0.5f), board.getY(), f == 1 ? 3.0f : 1.0f, board.getHeight());
            }
        }
        const auto size = juce::jmin (column, row) - 2;
        for (size_t s = 0; s < open.size(); ++s)
        {
            const auto y = board.getY() + ((float) s + 0.5f) * row;
            g.setColour (dim.withAlpha (0.7f));
            g.fillRect (board.getX() + column / 2, y - 0.5f - 0.15f * (float) s, board.getWidth() - column / 2, 1.0f + 0.3f * (float) s);
            const auto pill = juce::Rectangle<float> (30, juce::jmin (20.0f, row - 2)).withCentre ({ names.getX() + 16, y });
            g.setColour (raised);
            g.fillRoundedRectangle (pill, pill.getHeight() / 2);
            g.setColour (text);
            g.setFont (font (juce::jmin (13.0f, pill.getHeight() * 0.8f), true));
            g.drawText (music::noteName (open[s], flats), pill, juce::Justification::centred);
            g.setFont (small);
            for (int f = 0; f <= frets; ++f)
            {
                const auto above = ((open[s] + f - jam.root) % 12 + 12) % 12;
                if (std::find (scale.steps.begin(), scale.steps.end(), above) == scale.steps.end())
                    continue;
                const auto circle = juce::Rectangle<float> (size, size).withCentre ({ x (f), y });
                g.setColour (above == 0 ? accent : text);
                g.fillEllipse (circle);
                if (size < 12)
                    continue; // too small to read
                g.setColour (background);
                g.drawText (music::noteName (open[s] + f, flats), circle.expanded (3, 0), juce::Justification::centred);
            }
        }
    }
    JamTracks& jam;
};

/** What the player card shows of the track: title, channel and a few words in pills. */
struct TrackInfo : juce::Component
{
    TrackInfo() { setInterceptsMouseClicks (false, false); }
    void show (const juce::String& t, const juce::String& by, juce::StringArray p)
    {
        title = t;
        channel = by;
        pills = std::move (p);
        setTitle (t);
        repaint();
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds();
        const auto large = getWidth() >= 260 && getHeight() >= 110;
        g.setColour (text);
        g.setFont (font (large ? 20.0f : 15.0f, true));
        const auto lines = juce::jlimit (1, 3, (getHeight() - 50) / (large ? 25 : 19));
        juce::AttributedString a;
        a.append (title, g.getCurrentFont(), text);
        juce::TextLayout layout;
        layout.createLayout (a, (float) r.getWidth());
        const auto needed = juce::jmin (lines, juce::jmax (1, layout.getNumLines())) * (large ? 27 : 20);
        g.drawFittedText (title, r.removeFromTop (needed), juce::Justification::topLeft, lines, 0.9f);
        g.setColour (dim);
        g.setFont (font (14));
        g.drawText (channel, r.removeFromTop (20), juce::Justification::centredLeft);
        r.removeFromTop (6);
        auto x = r.getX(), y = r.getY();
        g.setFont (font (13));
        for (auto& p : pills)
        {
            const auto w = juce::jmin (r.getWidth(), juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), p) + 22);
            if (x + w > r.getRight() && x > r.getX())
            {
                x = r.getX();
                y += 28;
            }
            if (y + 24 > r.getBottom())
                break;
            const auto box = juce::Rectangle<int> (x, y, w, 24);
            g.setColour (raised);
            g.fillRoundedRectangle (box.toFloat(), 12);
            g.setColour (text);
            g.drawFittedText (p, box.reduced (8, 0), juce::Justification::centred, 1, 0.8f);
            x += w + 6;
        }
    }
    juce::String title, channel;
    juce::StringArray pills;
};

/** Takes the place of the list while a track is added or changed. It stays open while the player fetches a link from a browser. */
struct TrackEditor : juce::Component
{
    TrackEditor()
    {
        const auto editor = [this] (juce::TextEditor& e, const juce::String& title, const juce::String& empty)
        {
            e.setTitle (title);
            e.setTextToShowWhenEmpty (empty, dim);
            e.setFont (font (15));
            e.setIndents (8, 6);
            e.onReturnKey = [this] { save(); };
            e.onEscapeKey = [this] { if (onClose != nullptr) onClose ({}); };
            addAndMakeVisible (e);
        };
        editor (link, tr (u8"YouTube 주소", u8"YouTube link"), "https://www.youtube.com/watch?v=…");
        editor (name, tr (u8"제목", u8"Title"), {});
        editor (channel, tr (u8"채널", u8"Channel"), {});
        editor (bpm, "BPM", {});
        bpm.setInputRestrictions (3, "0123456789");
        link.onTextChange = [this] { linkChanged(); };
        root.addItem (tr (u8"모름", u8"Unknown"), 1);
        for (auto* n : { "C", "C#", "Db", "D", "D#", "Eb", "E", "F", "F#", "Gb", "G", "G#", "Ab", "A", "A#", "Bb", "B" })
            root.addItem (n, root.getNumItems() + 1);
        for (auto* m : music::modeNames)
            mode.addItem (m, mode.getNumItems() + 1);
        for (auto* b : { &styleA, &styleB })
        {
            b->addItem (tr (u8"없음", u8"None"), 1);
            for (auto& s : JamTracks::styles())
                b->addItem (language::korean() ? juce::String::fromUTF8 (s.korean) : juce::String (s.english), b->getNumItems() + 1);
        }
        root.setTitle (tr (u8"키", u8"Key"));
        mode.setTitle (tr (u8"장조·단조", u8"Mode"));
        styleA.setTitle (tr (u8"스타일", u8"Style"));
        styleB.setTitle (tr (u8"스타일 2", u8"Style 2"));
        for (auto* c : { &root, &mode, &styleA, &styleB })
            addAndMakeVisible (c);
        root.onChange = [this] { mode.setEnabled (root.getSelectedId() > 1); };
        ok.setButtonText (tr (u8"저장", u8"Save"));
        cancel.setButtonText (tr (u8"취소", u8"Cancel"));
        ok.onClick = [this] { save(); };
        cancel.onClick = [this] { if (onClose != nullptr) onClose ({}); };
        remove.onClick = [this]
        {
            if (! std::exchange (sure, true))
                return remove.setButtonText (tr (u8"정말 삭제", u8"Really delete"));
            if (onRemove != nullptr)
                onRemove (id);
        };
        remove.setColour (juce::TextButton::textColourOffId, danger);
        for (auto* b : { &ok, &cancel, &remove })
            addAndMakeVisible (b);
        addAndMakeVisible (note);
    }

    ~TrackEditor() override { ++asked; }

    /** Empty details: a new one. */
    void open (const JamTracks::Details& d)
    {
        id = d.id;
        isNew = d.id.isEmpty();
        sure = false;
        ++asked;
        link.setText (isNew ? juce::String() : "https://www.youtube.com/watch?v=" + d.id, false);
        link.setReadOnly (! isNew);
        fill (d);
        remove.setButtonText (tr (u8"삭제", u8"Delete"));
        remove.setVisible (! isNew);
        others.assign (d.styles.begin() + (std::ptrdiff_t) juce::jmin ((size_t) 2, d.styles.size()), d.styles.end());
        note.setText (isNew ? tr (u8"주소를 붙여 넣으면 제목과 채널을 YouTube에서 가져옵니다.", u8"Paste a link, and the title and the channel are fetched from YouTube.") : juce::String());
        resized();
        repaint();
        if (isNew)
            if (const auto copied = juce::SystemClipboard::getTextFromClipboard(); copied.contains ("youtu") && JamTracks::videoIdIn (copied).isNotEmpty() && getPeer() != nullptr)
                link.setText (copied.trim(), true); // it is most likely why this was opened
        if (isShowing())
            (isNew ? link : name).grabKeyboardFocus();
    }

    void fill (const JamTracks::Details& d)
    {
        name.setText (d.name, false);
        channel.setText (d.channel, false);
        bpm.setText (d.bpm > 0 ? juce::String (d.bpm) : juce::String(), false);
        auto at = 0;
        for (int i = 1; i < root.getNumItems(); ++i) // "C#" before "C"
            if (d.key.startsWith (root.getItemText (i)) && root.getItemText (i).length() > (at > 0 ? root.getItemText (at).length() : 0))
                at = i;
        root.setSelectedItemIndex (at, juce::dontSendNotification);
        const auto k = music::parseKey (d.key);
        mode.setSelectedItemIndex (k ? (int) k->mode : 0, juce::dontSendNotification);
        mode.setEnabled (at > 0);
        styleA.setSelectedId (! d.styles.empty() ? d.styles[0] + 2 : 1, juce::dontSendNotification);
        styleB.setSelectedId (d.styles.size() > 1 ? d.styles[1] + 2 : 1, juce::dontSendNotification);
    }

    void linkChanged()
    {
        const auto found = JamTracks::videoIdIn (link.getText());
        if (! isNew || found == id)
            return;
        id = found;
        ++asked;
        if (found.isEmpty() || getPeer() == nullptr) // tests stay off the net
            return;
        // YouTube's own service for those who embed a video: its title and channel, without a key or an account
        juce::Thread::launch ([safe = SafePointer<TrackEditor> (this), found, ask = asked]() mutable
        {
            const auto url = juce::URL ("https://www.youtube.com/oembed").withParameter ("url", "https://www.youtube.com/watch?v=" + found).withParameter ("format", "json");
            juce::String text;
            if (const auto in = url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress).withConnectionTimeoutMs (6000)))
            {
                juce::MemoryBlock data;
                in->readIntoMemoryBlock (data, 100000);
                text = data.toString();
            }
            juce::MessageManager::callAsync ([safe, ask, text] { if (safe != nullptr && safe->asked == ask) safe->heard (text); });
        });
    }

    void heard (const juce::String& json)
    {
        const auto answer = juce::JSON::parse (json);
        const auto title = answer["title"].toString();
        if (title.isEmpty())
            return note.setText (tr (u8"제목을 가져오지 못했습니다. 직접 적어 주세요.", u8"The title couldn't be fetched. Please type it."));
        if (name.isEmpty())
        {
            auto d = JamTracks::readTitle (title);
            d.channel = answer["author_name"].toString();
            fill (d);
        }
        note.setText (tr (u8"키와 BPM은 제목에서 읽은 값입니다. 맞는지 확인하세요.", u8"Key and BPM are read from the title. Please check them."));
    }

    void save()
    {
        JamTracks::Details d { id.isNotEmpty() ? id : JamTracks::videoIdIn (link.getText()), name.getText().trim(), channel.getText().trim(), {}, bpm.getText().getIntValue(), {} };
        if (d.id.isEmpty())
            return note.setText (tr (u8"YouTube 영상 주소가 아닙니다.", u8"This isn't the link of a YouTube video."));
        if (d.name.isEmpty())
            return note.setText (tr (u8"제목을 적어 주세요.", u8"Please type a title."));
        if (root.getSelectedId() > 1)
        {
            const auto m = mode.getSelectedItemIndex();
            d.key = root.getText() + (m == (int) music::Mode::major ? juce::String() : m == (int) music::Mode::minor ? juce::String ("m") : " " + mode.getText());
        }
        for (auto* b : { &styleA, &styleB })
            if (b->getSelectedId() > 1)
                d.styles.push_back (b->getSelectedId() - 2);
        d.styles.insert (d.styles.end(), others.begin(), others.end());
        if (onClose != nullptr)
            onClose (d);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (panel);
        g.setColour (text);
        g.setFont (font (17, true));
        g.drawText (isNew ? tr (u8"잼트랙 추가", u8"Add a jam track") : tr (u8"잼트랙 고치기", u8"Change this jam track"), getLocalBounds().removeFromTop (34), juce::Justification::centredLeft);
        g.setColour (dim);
        g.setFont (font (13));
        for (auto& [area, words] : captions)
            g.drawText (words, area, juce::Justification::centredLeft);
    }

    void resized() override
    {
        captions.clear();
        auto r = getLocalBounds();
        r.removeFromTop (36);
        auto buttons = r.removeFromBottom (34);
        const auto third = juce::jmin (80, (buttons.getWidth() - 12) / 3);
        ok.setBounds (buttons.removeFromLeft (third));
        buttons.removeFromLeft (6);
        cancel.setBounds (buttons.removeFromLeft (third));
        buttons.removeFromLeft (6);
        remove.setBounds (buttons);
        r.removeFromBottom (4);
        const auto line = juce::jlimit (30, 42, (r.getHeight() - 36) / 6); // two lines for the note
        const auto left = 74;
        const auto row = [&] (const juce::String& words, std::initializer_list<std::pair<juce::Component*, int>> parts) // parts of the width
        {
            auto a = r.removeFromTop (line).withTrimmedBottom (4);
            captions.emplace_back (a.removeFromLeft (left), words);
            int all = 0;
            for (auto& p : parts)
                all += p.second;
            const auto width = a.getWidth() - 6 * ((int) parts.size() - 1);
            for (auto& [c, share] : parts)
            {
                c->setBounds (a.removeFromLeft (width * share / all));
                a.removeFromLeft (6);
            }
        };
        row (tr (u8"주소", u8"Link"), { { &link, 1 } });
        row (name.getTitle(), { { &name, 1 } });
        row (channel.getTitle(), { { &channel, 1 } });
        row (root.getTitle(), { { &root, 1 }, { &mode, 1 } });
        row ("BPM", { { &bpm, 1 } });
        row (styleA.getTitle(), { { &styleA, 1 }, { &styleB, 1 } });
        note.setBounds (r);
    }

    std::function<void (std::optional<JamTracks::Details>)> onClose;
    std::function<void (const juce::String& id)> onRemove;
    juce::TextEditor link, name, channel, bpm;
    juce::ComboBox root, mode, styleA, styleB;
    juce::TextButton ok, cancel, remove;
    Note note { 13.0f };
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> captions;
    juce::String id;
    bool isNew = true, sure = false;
    std::vector<int> others; // styles beyond the two that are shown
    int asked = 0; // answers to older questions are dropped
};

struct JamPage : PracticePanel::Page, private juce::ListBoxModel
{
    explicit JamPage (PracticeHost& h) : Page (h), jam (h.jam()), board (jam)
    {
        search.setTitle (tr (u8"잼트랙 찾기", u8"Search the jam tracks"));
        search.setTextToShowWhenEmpty (tr (u8"찾기: 제목, 채널, 키", u8"Search: title, channel, key"), dim);
        search.setFont (font (15));
        search.setIndents (8, 6);
        search.onTextChange = [this] { filter.search = search.getText(); update(); };
        search.onEscapeKey = [this] { search.clear(); filter.search.clear(); update(); };
        stars.setButtonText (juce::String (u8"★"));
        stars.setTitle (tr (u8"즐겨찾기만 보기", u8"Show favourites only"));
        recent.setButtonText (tr (u8"최근", u8"Recent"));
        recent.setTitle (tr (u8"최근에 연 트랙만 보기", u8"Show the tracks opened lately"));
        add.setButtonText (tr (u8"+ 추가", u8"+ Add"));
        add.setTitle (tr (u8"YouTube 주소로 잼트랙 추가", u8"Add a jam track by its YouTube link"));
        add.setTooltip (add.getTitle());
        add.onClick = [this] { openEditor ({}); };
        edit.setButtonText (tr (u8"고치기", u8"Edit"));
        edit.onClick = [this] { if (current != nullptr) editCurrent(); };
        editor.onClose = [this] (std::optional<JamTracks::Details> d) { closeEditor (d); };
        editor.onRemove = [this] (const juce::String& id)
        {
            if (current != nullptr && current->id == id)
            {
                close();
                current = nullptr;
            }
            const auto kept = current != nullptr ? current->id : juce::String();
            jam.remove (id);
            current = jam.find (kept);
            closeEditor ({});
            showTrack();
        };
        for (auto [b, view] : { std::pair { &stars, JamTracks::View::favourites }, { &recent, JamTracks::View::recent } })
        {
            b->setTooltip (b->getTitle());
            b->onClick = [this, view = view] { filter.view = filter.view == view ? JamTracks::View::all : view; update(); };
        }
        for (int f = 0; f < JamTracks::numFacets; ++f)
        {
            auto& box = facets[(size_t) f];
            box.setTitle (anyOf (f));
            box.onChange = [this, f]
            {
                const auto i = facets[(size_t) f].getSelectedId() - 2;
                filter.chosen[(size_t) f] = juce::isPositiveAndBelow (i, (int) choices[(size_t) f].size()) ? choices[(size_t) f][(size_t) i] : -1;
                update();
            };
            addAndMakeVisible (box);
        }
        list.setModel (this);
        list.setRowHeight (48);
        list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        list.setTitle (tr (u8"잼트랙 목록", u8"Jam tracks"));
        count.justification = juce::Justification::centredLeft;
        placeholder.justification = juce::Justification::centred;

        openOutside.setButtonText (tr (u8"YouTube에서 열기", u8"Open on YouTube"));
        openOutside.onClick = [this] { if (current != nullptr) juce::URL (current->url()).launchInDefaultBrowser(); };
        player.onClick = [this] { video != nullptr ? close() : play(); };
        volume.setRange (0, 100, 1);
        volume.setTextValueSuffix (" %");
        volume.setTextBoxStyle (juce::Slider::TextBoxRight, false, 60, 26);
        volume.setValue (jam.volume, juce::dontSendNotification);
        volume.setColour (juce::Slider::thumbColourId, accent);
        volume.setColour (juce::Slider::trackColourId, accent.withAlpha (0.55f));
        volume.setColour (juce::Slider::backgroundColourId, raised);
        volume.setTitle (tr (u8"영상 볼륨", u8"Video volume"));
        volume.setViewportIgnoreDragFlag (true);
        volume.onValueChange = [this] { jam.volume = (int) volume.getValue(); volumeChanged = true; if (video != nullptr) video->setVolume (jam.volume); };
        volumeName.setText (volume.getTitle());
        volumeName.justification = juce::Justification::centredLeft;

        for (int i = 0; i < (int) music::scales().size(); ++i)
            scale.addItem (music::scales()[(size_t) i].name, i + 1);
        for (int i = 0; i < (int) music::instruments().size(); ++i)
            instrument.addItem (language::korean() ? juce::String::fromUTF8 (music::instruments()[(size_t) i].korean) : juce::String (music::instruments()[(size_t) i].english), i + 1);
        scale.setTitle (tr (u8"스케일", u8"Scale"));
        root.setTitle (tr (u8"근음", u8"Root"));
        instrument.setTitle (tr (u8"악기", u8"Instrument"));
        tuning.setTitle (tr (u8"튜닝", u8"Tuning"));
        scale.onChange = [this] { jam.scale = scale.getSelectedId() - 1; showScale (true); };
        root.onChange = [this] { jam.root = root.getSelectedId() - 1; showScale (true); };
        instrument.onChange = [this] { jam.instrument = instrument.getSelectedId() - 1; jam.tuning = 0; showScale (true); };
        tuning.onChange = [this] { jam.tuning = tuning.getSelectedId() - 1; showScale (true); };
        legend.justification = juce::Justification::centredRight;
        show (search, stars, recent, add, edit, list, count, placeholder, info, player, openOutside, volume, volumeName, scale, root, instrument, tuning, legend, board);
        addChildComponent (editor);
        showScale (false);
        update();
        showTrack();
    }

    ~JamPage() override
    {
        if (volumeChanged)
            jam.save();
    }

    static juce::String anyOf (int facet)
    {
        switch (facet)
        {
            case JamTracks::style: return tr (u8"모든 스타일", u8"All styles");
            case JamTracks::key:   return tr (u8"모든 키", u8"All keys");
            case JamTracks::tempo: return tr (u8"모든 템포", u8"All tempos");
            default:               return tr (u8"모든 채널", u8"All channels");
        }
    }

    void openEditor (const JamTracks::Details& d)
    {
        editor.setVisible (true);
        editor.toFront (false);
        editor.open (d);
    }

    void editCurrent() { openEditor ({ current->id, current->name, jam.channels[current->channel], current->keyText, current->bpm, current->styles }); }

    /** Saves what was typed, if anything. */
    void closeEditor (const std::optional<JamTracks::Details>& d)
    {
        if (d)
        {
            const auto kept = current != nullptr ? current->id : juce::String();
            const auto isNew = editor.isNew;
            const auto saved = isNew ? jam.add (*d) : jam.change (*d);
            current = jam.find (kept); // the list has moved
            if (! saved) // go to it
                host.say (tr (u8"이미 목록에 있는 트랙입니다.", u8"This track is in the list already."), false);
            if (isNew || ! saved)
            {
                filter = {};
                search.clear();
                if (const auto* t = jam.find (d->id))
                    choose (*t);
            }
            else if (current != nullptr && current->id == d->id && current->key) // its key may be another now
            {
                jam.root = current->key->root;
                jam.scale = music::suggested (*current->key);
                showScale (true);
            }
            showTrack();
        }
        editor.setVisible (false);
        update();
    }

    /** The list and the boxes for the filter as it is now. */
    void update()
    {
        found = jam.matching (filter);
        for (int f = 0; f < JamTracks::numFacets; ++f)
        {
            auto& box = facets[(size_t) f];
            box.clear (juce::dontSendNotification);
            box.addItem (anyOf (f), 1);
            auto& values = choices[(size_t) f];
            values.clear();
            for (auto& o : jam.options (filter, (JamTracks::Facet) f))
            {
                values.push_back (o.value);
                box.addItem (o.label + "  (" + juce::String (o.count) + ")", (int) values.size() + 1);
                if (o.value == filter.chosen[(size_t) f])
                    box.setSelectedId ((int) values.size() + 1, juce::dontSendNotification);
            }
            if (filter.chosen[(size_t) f] < 0)
                box.setSelectedId (1, juce::dontSendNotification);
        }
        stars.setToggleState (filter.view == JamTracks::View::favourites, juce::dontSendNotification);
        recent.setToggleState (filter.view == JamTracks::View::recent, juce::dontSendNotification);
        count.setText (found.empty() && filter.view == JamTracks::View::favourites && jam.matching ({ JamTracks::View::favourites }).empty()
                           ? tr (u8"트랙 오른쪽의 ☆를 누르면 여기에 모입니다", u8"Press the ☆ of a track to collect it here")
                           : tr (u8"%1곡", u8"%1 tracks").replace ("%1", juce::String (found.size())));
        list.updateContent();
        selectCurrent();
        list.repaint();
    }

    void selectCurrent()
    {
        const auto at = std::find_if (found.begin(), found.end(), [this] (int i) { return &jam.tracks[(size_t) i] == current; });
        const juce::ScopedValueSetter<bool> quiet (selecting, true);
        if (at != found.end())
            list.selectRow ((int) (at - found.begin()), true);
        else
            list.deselectAllRows();
    }

    // ---- The list
    int getNumRows() override { return (int) found.size(); }
    const JamTrack* trackAt (int row) const { return juce::isPositiveAndBelow (row, (int) found.size()) ? &jam.tracks[(size_t) found[(size_t) row]] : nullptr; }
    juce::String getNameForRow (int row) override { const auto* t = trackAt (row); return t != nullptr ? t->name : juce::String(); }
    juce::String getTooltipForRow (int row) override { return getNameForRow (row); }

    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        const auto* t = trackAt (row);
        if (t == nullptr)
            return;
        auto r = juce::Rectangle<int> (w, h).reduced (0, 2);
        g.setColour (selected ? raised.brighter (0.08f) : background.withAlpha (0.45f));
        g.fillRoundedRectangle (r.toFloat(), 6);
        if (t == current)
        {
            g.setColour (accent);
            g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 6, 1);
        }
        const auto tile = r.removeFromLeft (52).reduced (5, 7);
        g.setColour (t->key ? keyColour (*t->key) : raised);
        g.fillRoundedRectangle (tile.toFloat(), 5);
        g.setColour (t->key ? juce::Colours::white : dim);
        g.setFont (font (14, true));
        g.drawFittedText (shortKey (*t), tile, juce::Justification::centred, 1, 0.6f);
        const auto isStarred = jam.isFavourite (t->id);
        g.setColour (isStarred ? accent : dim);
        g.setFont (font (18));
        g.drawText (isStarred ? juce::String (u8"★") : juce::String (u8"☆"), r.removeFromRight (34), juce::Justification::centred);
        g.setFont (font (12.5f));
        g.setColour (dim);
        g.drawText (t->bpm > 0 ? juce::String (t->bpm) : juce::String(), r.removeFromRight (34).withHeight (r.getHeight() / 2), juce::Justification::centredRight);
        r.removeFromLeft (4);
        juce::StringArray about { stylesOf (*t), jam.channels[t->channel] };
        about.removeEmptyStrings();
        g.drawText (about.joinIntoString (juce::String (u8" · ")), r.removeFromBottom (r.getHeight() / 2), juce::Justification::topLeft);
        g.setColour (text);
        g.setFont (font (14.5f));
        g.drawText (t->name, r, juce::Justification::centredLeft);
    }
    void listBoxItemClicked (int row, const juce::MouseEvent& e) override
    {
        const auto* t = trackAt (row);
        if (t == nullptr)
            return;
        if (e.mods.isPopupMenu())
            return showRowMenu (*t);
        if (e.x > list.getVisibleRowWidth() - 38)
        {
            jam.toggleFavourite (t->id);
            if (filter.view == JamTracks::View::favourites)
                update();
            list.repaint();
            return;
        }
        choose (*t);
        play();
    }
    void showRowMenu (const JamTrack& t)
    {
        juce::PopupMenu m;
        // By id: the list may have moved by the time something is chosen
        const auto with = [safe = juce::Component::SafePointer<JamPage> (this), id = t.id] (auto f) { return [safe, id, f] { if (safe != nullptr) if (const auto* x = safe->jam.find (id)) f (*safe, *x); }; };
        m.addItem (tr (u8"재생", u8"Play"), ! isPhone, false, with ([] (JamPage& p, const JamTrack& x) { p.choose (x); p.play(); }));
        m.addItem (tr (u8"YouTube에서 열기", u8"Open on YouTube"), with ([] (JamPage&, const JamTrack& x) { juce::URL (x.url()).launchInDefaultBrowser(); }));
        m.addItem (jam.isFavourite (t.id) ? tr (u8"즐겨찾기에서 빼기", u8"Remove from favourites") : tr (u8"즐겨찾기에 넣기", u8"Add to favourites"), with ([] (JamPage& p, const JamTrack& x) { p.jam.toggleFavourite (x.id); p.update(); }));
        m.addSeparator();
        m.addItem (tr (u8"고치거나 삭제…", u8"Edit or delete…"), with ([] (JamPage& p, const JamTrack& x) { p.choose (x); p.editCurrent(); }));
        m.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (*this));
    }

    void selectedRowsChanged (int row) override
    {
        if (const auto* t = trackAt (row); t != nullptr && ! selecting)
            choose (*t);
    }
    void returnKeyPressed (int row) override
    {
        if (const auto* t = trackAt (row))
        {
            choose (*t);
            play();
        }
    }

    // ---- The player
    void choose (const JamTrack& t)
    {
        if (&t == current)
            return;
        close();
        current = &t;
        problem = {};
        if (t.key)
        {
            jam.root = t.key->root;
            jam.scale = music::suggested (*t.key);
            showScale (false);
        }
        showTrack();
        list.repaint();
    }

    void play()
    {
        if (current == nullptr || video != nullptr)
            return;
        jam.noteRecent (current->id);
        if (isPhone)
            return; // the button leads to YouTube
        if (getPeer() == nullptr) // drawn off screen
            return;
        if (! Video::isSupported (host.webFolder()))
        {
            problem = tr (u8"영상 화면을 띄울 수 없습니다. Windows는 ‘Microsoft Edge WebView2 Runtime’이 필요합니다. ‘YouTube에서 열기’는 그대로 쓸 수 있습니다.",
                          u8"The video can't be shown here. Windows needs the ‘Microsoft Edge WebView2 Runtime’ for it. ‘Open on YouTube’ still works.");
            return showTrack();
        }
        problem = {};
       #if PEDALO_VIDEO
        allowAutoplay();
       #endif
        video = std::make_unique<Video> (host.webFolder(), current->id, jam.volume);
        video->onError = [this] (int)
        {
            close();
            problem = tr (u8"이 영상은 앱 안에서 재생할 수 없습니다. ‘YouTube에서 열기’를 누르세요.", u8"This video can't be played inside the app. Press ‘Open on YouTube’.");
            showTrack();
        };
        addAndMakeVisible (*video);
        showTrack();
    }

    void close()
    {
        if (video == nullptr)
            return;
        video.reset();
        showTrack();
    }

    void showTrack()
    {
        juce::StringArray pills;
        if (current != nullptr)
        {
            pills.add (stylesOf (*current));
            if (current->key)
                pills.add (current->keyName());
            if (current->bpm > 0)
                pills.add (juce::String (current->bpm) + " BPM");
            pills.removeEmptyStrings();
        }
        info.show (current != nullptr ? current->name : juce::String(), current != nullptr ? jam.channels[current->channel] : juce::String(), pills);
        placeholder.setText (problem.isNotEmpty() ? problem
                             : jam.tracks.empty() ? tr (u8"아직 추가한 잼트랙이 없습니다. ‘+ 추가’를 누르고 YouTube 주소를 붙여 넣으세요.", u8"No jam tracks yet. Press ‘+ Add’ and paste a YouTube link.")
                             : current == nullptr ? (isPhone ? tr (u8"목록에서 트랙을 고르세요", u8"Choose a track from the list") : tr (u8"왼쪽에서 트랙을 고르면 여기에서 재생합니다", u8"Choose a track on the left to play it here"))
                             : isPhone ? juce::String() : tr (u8"재생을 누르세요", u8"Press Play"));
        player.setButtonText (video != nullptr ? tr (u8"플레이어 닫기", u8"Close player") : tr (u8"재생", u8"Play"));
        const auto any = current != nullptr;
        for (auto* c : std::initializer_list<juce::Component*> { &info, &openOutside })
            c->setVisible (any);
        player.setVisible (any && ! isPhone);
        edit.setVisible (any);
        if (relayout != nullptr)
            relayout();
        else
            resized();
    }

    // ---- The scale
    void showScale (bool save)
    {
        if (save)
            jam.save();
        const auto flats = music::usesFlats (jam.root, jam.scale);
        root.clear (juce::dontSendNotification);
        for (int n = 0; n < 12; ++n)
            root.addItem (music::noteName (n, flats), n + 1);
        tuning.clear (juce::dontSendNotification);
        const auto& tunings = music::instruments()[(size_t) jam.instrument].tunings;
        for (int i = 0; i < (int) tunings.size(); ++i)
            tuning.addItem (language::korean() ? juce::String::fromUTF8 (tunings[(size_t) i].korean) : juce::String (tunings[(size_t) i].english), i + 1);
        scale.setSelectedId (jam.scale + 1, juce::dontSendNotification);
        root.setSelectedId (jam.root + 1, juce::dontSendNotification);
        instrument.setSelectedId (jam.instrument + 1, juce::dontSendNotification);
        tuning.setSelectedId (jam.tuning + 1, juce::dontSendNotification);
        juce::StringArray notes;
        for (auto s : music::scales()[(size_t) jam.scale].steps)
            notes.add (music::noteName (jam.root + s, flats));
        legend.setText (notes[0] + " " + music::scales()[(size_t) jam.scale].name + ":  " + notes.joinIntoString ("  "));
        board.repaint();
    }

    int layout (int width) override
    {
        const auto stacked = width < 760;
        const auto height = stacked ? 0 : juce::jmax (330, viewHeight);
        juce::Rectangle<int> page (14, 12, width - 28, juce::jmax (0, height - 24));
        auto left = stacked ? page.withHeight (430) : page.removeFromLeft (width >= 1100 ? 400 : width >= 940 ? 330 : 262);
        page.removeFromLeft (14);

        auto row = left.removeFromTop (32);
        editor.setBounds (left.withTop (row.getY()));
        add.setBounds (row.removeFromRight (74));
        row.removeFromRight (6);
        search.setBounds (row);
        for (int i = 0; i < 2; ++i)
        {
            left.removeFromTop (6);
            row = left.removeFromTop (32);
            facets[(size_t) (2 * i)].setBounds (row.removeFromLeft (row.getWidth() / 2 - 3));
            row.removeFromLeft (6);
            facets[(size_t) (2 * i + 1)].setBounds (row);
        }
        row = left.removeFromTop (38).withTrimmedTop (6).withTrimmedBottom (4);
        for (auto [b, w] : { std::pair { &recent, 58 }, { &stars, 32 } })
        {
            b->setBounds (row.removeFromRight (w));
            row.removeFromRight (4);
        }
        count.setBounds (row);
        list.setBounds (left);

        const auto strings = (int) board.strings().size();
        if (stacked)
        {
            auto y = left.getBottom() + 12;
            const auto w = width - 28;
            const auto hasVideo = video != nullptr;
            const auto videoHeight = isPhone ? 0 : juce::jmax (200, w * 9 / 16);
            card = { 14, y, w, (current != nullptr ? 16 + videoHeight + 150 : juce::jmax (80, videoHeight)) };
            auto c = card.reduced (12, 10);
            const auto screen = current != nullptr ? c.removeFromTop (videoHeight) : c;
            placeVideo (screen, hasVideo);
            c.removeFromTop (6);
            auto buttons = c.removeFromBottom (36);
            placeButtons (buttons);
            info.setBounds (c);
            volume.setVisible (false);
            volumeName.setVisible (false);
            y = card.getBottom() + 12;
            scaleCard = { 14, y, w, 2 * 38 + 22 + 24 + 30 + 18 + strings * 24 };
        }
        else
        {
            const auto smallest = 20 + 34 + 24 + 18 + strings * 17;
            const auto wanted = 20 + 34 + 30 + 18 + strings * 30;
            // YouTube wants its player to be at least 200 high
            auto videoHeight = juce::jmax (200, juce::jmin (page.getHeight() - wanted - 32, (page.getWidth() * 6 / 10) * 9 / 16));
            if (videoHeight + 32 + smallest > page.getHeight())
                videoHeight = juce::jmax (150, page.getHeight() - smallest - 32);
            card = page.removeFromTop (videoHeight + 20);
            page.removeFromTop (12);
            scaleCard = page;
            auto c = card.reduced (10);
            if (current == nullptr)
            {
                placeVideo (c, false);
                volume.setVisible (false);
                volumeName.setVisible (false);
            }
            else
            {
                const auto videoWidth = juce::jmin (c.getWidth() - 150, videoHeight * 16 / 9);
                placeVideo (c.removeFromLeft (videoWidth), video != nullptr);
                c.removeFromLeft (14);
                const auto roomy = c.getWidth() >= 250;
                if (roomy)
                    placeButtons (c.removeFromBottom (34));
                else
                {
                    openOutside.setBounds (c.removeFromBottom (32));
                    c.removeFromBottom (6);
                    player.setBounds (c.removeFromBottom (32));
                }
                c.removeFromBottom (8);
                volume.setVisible (roomy);
                volumeName.setVisible (roomy);
                if (roomy)
                {
                    auto v = c.removeFromBottom (30);
                    volumeName.setBounds (v.removeFromLeft (92));
                    volume.setBounds (v);
                    c.removeFromBottom (6);
                }
                info.setBounds (c);
            }
        }
        if (edit.isVisible()) // beside the way to play it
        {
            auto& beside = isPhone ? openOutside : player;
            auto b = beside.getBounds();
            edit.setBounds (b.removeFromRight (juce::jmin (74, b.getWidth() / 3)));
            beside.setBounds (b.withTrimmedRight (6));
        }

        auto s = scaleCard.reduced (10);
        const auto pair = [&s] (juce::Component& a, juce::Component& b, int first)
        {
            auto line = s.removeFromTop (34);
            a.setBounds (line.removeFromLeft (first));
            line.removeFromLeft (6);
            b.setBounds (line);
        };
        if (stacked)
        {
            pair (scale, root, s.getWidth() - 86);
            s.removeFromTop (4);
            pair (instrument, tuning, s.getWidth() / 2 - 3);
        }
        else
        {
            auto line = s.removeFromTop (34);
            const auto unit = juce::jmin (210, (line.getWidth() - 18 - 78) / 3);
            scale.setBounds (line.removeFromLeft (unit));
            line.removeFromLeft (6);
            root.setBounds (line.removeFromLeft (78));
            line.removeFromLeft (6);
            instrument.setBounds (line.removeFromLeft (unit));
            line.removeFromLeft (6);
            tuning.setBounds (line.removeFromLeft (unit));
        }
        legendArea = s.removeFromTop (juce::jmin (30, juce::jmax (22, s.getHeight() - 18 - strings * 17)));
        legend.justification = stacked ? juce::Justification::centredLeft : juce::Justification::centredRight;
        legend.setBounds (stacked ? s.removeFromTop (24) : legendArea.withTrimmedLeft (170).withSizeKeepingCentre (legendArea.getWidth() - 170, 20));
        board.setBounds (s);
        return stacked ? scaleCard.getBottom() + 12 : height;
    }

    void placeVideo (juce::Rectangle<int> area, bool hasVideo)
    {
        screenArea = area;
        placeholder.setVisible (! hasVideo);
        placeholder.setBounds (area.reduced (16).withSizeKeepingCentre (area.getWidth() - 32, juce::jmin (area.getHeight(), placeholder.heightFor (area.getWidth() - 32))));
        if (video != nullptr)
            video->setBounds (area);
    }
    void placeButtons (juce::Rectangle<int> r)
    {
        const auto half = juce::jmin (170, r.getWidth() / 2 - 4);
        if (! isPhone)
        {
            player.setBounds (r.removeFromLeft (half));
            r.removeFromLeft (8);
        }
        openOutside.setBounds (r.removeFromLeft (half));
    }

    void paint (juce::Graphics& g) override
    {
        paintCard (g, card);
        paintCard (g, scaleCard);
        if (current != nullptr)
        {
            g.setColour (accent);
            g.fillRoundedRectangle (card.toFloat().withHeight (3).reduced (10, 0), 1.5f);
            if (! isPhone)
            {
                g.setColour (juce::Colours::black);
                g.fillRoundedRectangle (screenArea.toFloat(), 4);
            }
        }
        auto r = legendArea;
        g.setFont (font (13));
        for (auto [c, name] : { std::pair { accent, tr (u8"근음", u8"Root") }, { text, tr (u8"스케일 음", u8"Scale note") } })
        {
            g.setColour (c);
            g.fillEllipse (r.removeFromLeft (16).toFloat().withSizeKeepingCentre (11, 11));
            r.removeFromLeft (4);
            g.setColour (dim);
            const auto w = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), name) + 12;
            g.drawText (name, r.removeFromLeft (w), juce::Justification::centredLeft);
        }
    }

    void refresh() override
    {
        // The tuner covers this page and turns the output off: the video stops for it too
        if (video != nullptr && ! isShowing() && ! std::exchange (hidden, true))
            video->pause();
        else if (isShowing())
            hidden = false;
    }

    JamTracks& jam;
    JamTracks::Filter filter;
    std::vector<int> found;
    std::array<std::vector<int>, JamTracks::numFacets> choices;
    const JamTrack* current = nullptr;
    juce::String problem;
    bool selecting = false, volumeChanged = false, hidden = false;

    juce::TextEditor search;
    juce::TextButton stars, recent, add, edit, player, openOutside;
    std::array<juce::ComboBox, JamTracks::numFacets> facets;
    juce::ListBox list;
    Note count { 13.0f }, placeholder { 14.5f }, volumeName { 14.0f }, legend { 13.5f, text };
    TrackInfo info;
    TrackEditor editor;
    juce::Slider volume { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::ComboBox scale, root, instrument, tuning;
    FretBoard board;
    std::unique_ptr<Video> video;
    juce::Rectangle<int> card, scaleCard, screenArea, legendArea;
};
}

std::unique_ptr<PracticePanel::Page> makeJamPage (PracticeHost& h) { return std::make_unique<JamPage> (h); }
