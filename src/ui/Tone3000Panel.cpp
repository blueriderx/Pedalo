#include "Tone3000Panel.h"

using namespace style;

/** A row of the list. */
struct Tone3000Panel::Picture : juce::Component
{
    explicit Picture (Tone3000Panel& p) : owner (p) { setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics& g) override
    {
        if (! juce::isPositiveAndBelow (row, (int) owner.tones.size()))
            return;
        const auto& t = owner.tones[(size_t) row];
        auto r = getLocalBounds().reduced (2, 3);
        g.setColour (selected ? raised.brighter (0.12f) : raised.withAlpha (0.5f));
        g.fillRoundedRectangle (r.toFloat(), 6);
        if (selected)
        {
            g.setColour (accent);
            g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 6, 1.2f);
        }
        r.reduce (6, 5);
        drawPicture (g, owner.picture (t.image), r.removeFromLeft (r.getHeight() * 5 / 4), 4);
        r.removeFromLeft (10);
        g.setColour (text);
        g.setFont (font (14.5f, true));
        g.drawText (t.title, r.removeFromTop (r.getHeight() / 2), juce::Justification::centredLeft);
        if (const auto* face = owner.picture (t.avatar); face != nullptr)
        {
            drawPicture (g, face, r.removeFromLeft (r.getHeight()).reduced (2), 10);
            r.removeFromLeft (5);
        }
        g.setColour (dim);
        g.setFont (font (12.5f));
        g.drawText (t.creator + juce::String (u8" · ") + t.gearName() + juce::String (u8" · ") + t.format.toUpperCase(), r, juce::Justification::centredLeft);
    }
    static void drawPicture (juce::Graphics& g, const juce::Image* image, juce::Rectangle<int> r, float corner)
    {
        juce::Graphics::ScopedSaveState state (g);
        juce::Path shape;
        shape.addRoundedRectangle (r.toFloat(), corner);
        g.reduceClipRegion (shape);
        g.setColour (background);
        g.fillRect (r);
        if (image != nullptr)
            g.drawImage (*image, r.toFloat(), juce::RectanglePlacement::centred | juce::RectanglePlacement::fillDestination);
    }
    Tone3000Panel& owner;
    int row = -1;
    bool selected = false;
};

Tone3000Panel::Tone3000Panel (Tone3000& t, bool isForBlock) : source (t), forBlock (isForBlock)
{
    key.setTitle (tr (u8"TONE3000 공개 키", u8"TONE3000 publishable key"));
    key.setTextToShowWhenEmpty (juce::String (u8"t3k_pub_…"), dim);
    key.setFont (font (15));
    key.setIndents (8, 6);
    key.onReturnKey = [this] { saveKey.onClick(); };
    saveKey.setButtonText (tr (u8"저장", u8"Save"));
    saveKey.onClick = [this]
    {
        if (const auto wrong = source.setKey (key.getText()); wrong.isNotEmpty())
        {
            status.setInk (danger);
            return status.setText (wrong);
        }
        editing = false;
        status.setText ({});
        list.reset();
        tones.clear();
        chosen.reset();
        sync();
    };
    getKey.setButtonText (tr (u8"키 만들기 (tone3000.com)", u8"Get a key (tone3000.com)"));
    getKey.onClick = [] { juce::URL ("https://www.tone3000.com/settings").launchInDefaultBrowser(); };
    cancelKey.setButtonText (tr (u8"취소", u8"Cancel"));
    cancelKey.onClick = [this] { editing = false; status.setText ({}); sync(); };
    browse.onClick = [this]
    {
        status.setInk (dim);
        status.setText ({});
        source.isWaiting() ? source.stopWaiting() : source.browse();
    };
    browse.setColour (juce::TextButton::buttonColourId, accent);
    browse.setColour (juce::TextButton::textColourOffId, background);
    account.onClick = [this]
    {
        juce::PopupMenu m;
        const auto safe = juce::Component::SafePointer<Tone3000Panel> (this);
        m.addItem (tr (u8"키 바꾸기…", u8"Change the key…"), [safe] { if (safe != nullptr) { safe->editing = true; safe->key.setText (safe->source.key(), false); safe->sync(); } });
        m.addItem (tr (u8"로그아웃", u8"Sign out"), source.isSignedIn(), false, [safe] { if (safe != nullptr) safe->source.signOut(); });
        m.addItem (tr (u8"tone3000.com 열기", u8"Open tone3000.com"), [] { juce::URL ("https://www.tone3000.com").launchInDefaultBrowser(); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (account).withDeletionCheck (*this));
    };
    const juce::String names[] { tr (u8"인기", u8"Trending"), tr (u8"최신", u8"Latest"), tr (u8"즐겨찾기", u8"Favorites"), tr (u8"받은 톤", u8"Downloaded"), tr (u8"내 톤", u8"Created") };
    for (int i = 0; i < 5; ++i)
    {
        auto* b = tabs.add (new juce::TextButton (names[i]));
        b->onClick = [this, i] { show ((Tone3000::List) i); };
        b->setColour (juce::TextButton::buttonOnColourId, accent);
        b->setColour (juce::TextButton::textColourOnId, background);
        addChildComponent (b);
    }
    rows.setRowHeight (58);
    rows.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    rows.setTitle (tr (u8"톤", u8"Tones"));
    model.setTitle (tr (u8"모델", u8"Model"));
    load.onClick = [this]
    {
        if (chosen && juce::isPositiveAndBelow (model.getSelectedItemIndex(), (int) models.size()))
        {
            loading = true;
            status.setInk (dim);
            status.setText (tr (u8"받는 중…", u8"Downloading…"));
            source.download (*chosen, models[(size_t) model.getSelectedItemIndex()]);
            sync();
        }
    };
    page.setButtonText (tr (u8"페이지", u8"Page"));
    page.onClick = [this] { if (chosen && chosen->url.isNotEmpty()) juce::URL (chosen->url).launchInDefaultBrowser(); };
    about.setMultiLine (true);
    about.setReadOnly (true);
    about.setCaretVisible (false);
    about.setFont (font (13.5f));
    about.setTitle (tr (u8"제작자의 설명", u8"The creator's description"));
    about.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
    about.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &key, &saveKey, &getKey, &cancelKey, &browse, &account, &rows, &model, &load, &page, &about, &intro, &status, &title, &facts })
        addChildComponent (c);
    status.setVisible (true);
    intro.justification = juce::Justification::topLeft;
    facts.justification = title.justification = juce::Justification::topLeft;

    const auto safe = juce::Component::SafePointer<Tone3000Panel> (this);
    source.onChange = [safe] { if (safe != nullptr) safe->sync(); };
    source.onError = [safe] (const juce::String& why)
    {
        if (safe == nullptr)
            return;
        safe->loading = false;
        safe->status.setInk (danger);
        safe->status.setText (why);
        safe->sync();
    };
    source.onPicked = [safe] (const Tone3000::Tone& tone)
    {
        if (safe == nullptr)
            return;
        if (auto* window = safe->getTopLevelComponent())
            window->toFront (true);
        if (! tone.isUsable())
        {
            safe->status.setInk (danger);
            return safe->status.setText (tr (u8"Pedalo는 NAM과 IR만 쓸 수 있습니다. 고른 톤은 %1 형식입니다.", u8"Pedalo plays NAM captures and IRs. This tone is in the format %1.").replace ("%1", tone.format));
        }
        safe->rows.deselectAllRows();
        safe->choose (tone);
    };
    source.onList = [safe] (Tone3000::List which, const std::vector<Tone3000::Tone>& all)
    {
        if (safe == nullptr || safe->list != which)
            return;
        safe->loading = false;
        safe->tones = all;
        safe->rows.updateContent();
        safe->rows.deselectAllRows();
        safe->status.setInk (dim);
        safe->status.setText (all.empty() ? tr (u8"이 목록에는 아직 톤이 없습니다.", u8"There are no tones in this list yet.") : juce::String());
        safe->sync();
    };
    source.onModels = [safe] (juce::int64 tone, const std::vector<Tone3000::Model>& all)
    {
        if (safe == nullptr || ! safe->chosen || safe->chosen->id != tone)
            return;
        safe->loading = false;
        safe->models = all;
        safe->model.clear (juce::dontSendNotification);
        for (auto& m : all)
            safe->model.addItem (m.name.isNotEmpty() ? m.name : juce::String (m.id), safe->model.getNumItems() + 1);
        safe->model.setSelectedItemIndex (0, juce::dontSendNotification);
        safe->status.setText (all.empty() ? tr (u8"이 톤에는 Pedalo가 쓸 수 있는 파일이 없습니다.", u8"This tone has no file that Pedalo can use.") : juce::String());
        safe->sync();
    };
    source.onFile = [safe] (const Tone3000::Tone& tone, const juce::File& file)
    {
        if (safe == nullptr)
            return;
        safe->loading = false;
        safe->status.setInk (dim);
        safe->status.setText (tr (u8"‘%1’을 불러왔습니다.", u8"Loaded ‘%1’.").replace ("%1", tone.title));
        safe->sync();
        if (safe->onFile != nullptr)
            safe->onFile (file);
    };
    source.onPicture = [safe] (const juce::String& url, const juce::MemoryBlock& data)
    {
        if (safe == nullptr)
            return;
        // Small enough for the largest place it is shown in
        auto full = juce::ImageFileFormat::loadFrom (data.getData(), data.getSize());
        if (full.isValid() && full.getWidth() > 640)
            full = full.rescaled (640, juce::jmax (1, full.getHeight() * 640 / full.getWidth()), juce::Graphics::highResamplingQuality);
        safe->images[url] = full;
        safe->resized();
        safe->repaint();
        safe->rows.updateContent();
        safe->rows.repaint();
    };
    setForBlock (isForBlock);
    setSize (880, 580);
    sync();
}

Tone3000Panel::~Tone3000Panel()
{
    rows.setModel (nullptr);
    source.stopWaiting();
}

void Tone3000Panel::setForBlock (bool b)
{
    forBlock = b;
    load.setButtonText (b ? tr (u8"이 블록에 넣기", u8"Put into this block") : tr (u8"체인에 추가", u8"Add to the chain"));
}

const juce::Image* Tone3000Panel::picture (const juce::String& url)
{
    if (url.isEmpty())
        return nullptr;
    const auto [at, isNew] = images.try_emplace (url);
    if (isNew)
        source.loadPicture (url);
    return at->second.isValid() ? &at->second : nullptr;
}

void Tone3000Panel::show (Tone3000::List which)
{
    list = which;
    tones.clear();
    rows.updateContent();
    loading = true;
    status.setInk (dim);
    status.setText (tr (u8"불러오는 중…", u8"Loading…"));
    source.load (which);
    sync();
}

void Tone3000Panel::choose (const Tone3000::Tone& tone)
{
    chosen = tone;
    models.clear();
    model.clear (juce::dontSendNotification);
    title.setText (tone.title);
    facts.setText (tone.creator + "\n" + tone.gearName() + juce::String (u8" · ") + tone.format.toUpperCase() + juce::String (u8" · ") + tr (u8"라이선스 ", u8"Licence ") + tone.licence.toUpperCase());
    about.setText (tone.description, false);
    status.setInk (dim);
    if (source.isSignedIn())
    {
        loading = true;
        status.setText (tr (u8"불러오는 중…", u8"Loading…"));
        source.loadModels (tone);
    }
    else
        status.setText (tr (u8"받으려면 먼저 로그인하세요: ‘TONE3000 둘러보기’", u8"To download, sign in first: ‘Browse TONE3000’"));
    sync();
}

void Tone3000Panel::selectedRowsChanged (int row)
{
    if (juce::isPositiveAndBelow (row, (int) tones.size()))
        choose (Tone3000::Tone (tones[(size_t) row]));
    rows.updateContent();
}

void Tone3000Panel::listBoxItemDoubleClicked (int, const juce::MouseEvent&)
{
    if (load.isEnabled())
        load.onClick();
}

juce::Component* Tone3000Panel::refreshComponentForRow (int row, bool isSelected, juce::Component* old)
{
    auto* p = dynamic_cast<Picture*> (old);
    if (p == nullptr)
    {
        delete old;
        p = new Picture (*this);
    }
    if (! juce::isPositiveAndBelow (row, (int) tones.size()))
    {
        delete p;
        return nullptr;
    }
    p->row = row;
    p->selected = isSelected;
    p->repaint();
    return p;
}

void Tone3000Panel::sync()
{
    const auto hasKey = source.key().isNotEmpty(), setup = ! hasKey || editing, signedIn = source.isSignedIn();
    if (! setup && ! list)
        return show (signedIn ? Tone3000::List::favorited : Tone3000::List::trending); // comes back here
    for (auto* c : std::initializer_list<juce::Component*> { &key, &saveKey, &getKey, &intro })
        c->setVisible (setup);
    cancelKey.setVisible (setup && hasKey);
    for (auto* c : std::initializer_list<juce::Component*> { &browse, &account, &rows })
        c->setVisible (! setup);
    for (int i = 0; i < tabs.size(); ++i)
    {
        tabs[i]->setVisible (! setup);
        tabs[i]->setEnabled (i < 2 || signedIn);
        tabs[i]->setToggleState (list && (int) *list == i, juce::dontSendNotification);
    }
    for (auto* c : std::initializer_list<juce::Component*> { &title, &facts, &about, &model, &load, &page })
        c->setVisible (! setup && chosen.has_value());
    intro.setText (tr (u8"TONE3000은 전 세계 연주자가 만든 NAM 캡처와 IR을 모은 곳입니다.\n\n1. ‘키 만들기’를 눌러 tone3000.com에 로그인하고, 설정의 API Keys에서 키를 만듭니다.\n2. t3k_pub_ 로 시작하는 공개 키(Publishable Key)를 아래에 붙여 넣습니다.\n3. 다음 화면에서 ‘TONE3000 둘러보기’를 누르면 브라우저에서 톤을 듣고 고를 수 있습니다.\n\nt3k_cs_ 로 시작하는 비밀 키는 넣지 마세요.",
                       u8"TONE3000 is a library of NAM captures and IRs made by players around the world.\n\n1. Press ‘Get a key’, sign in to tone3000.com, and make a key under API Keys in the settings.\n2. Paste the publishable key, which starts with t3k_pub_, below.\n3. On the next page, ‘Browse TONE3000’ lets you listen to tones in the browser and choose one.\n\nDon't enter the secret key, which starts with t3k_cs_."));
    browse.setButtonText (source.isWaiting() ? tr (u8"기다리는 중 (취소)", u8"Waiting (cancel)") : tr (u8"TONE3000 둘러보기", u8"Browse TONE3000"));
    account.setButtonText (signedIn && source.user().isNotEmpty() ? "@" + source.user() : tr (u8"계정", u8"Account"));
    if (source.isWaiting())
    {
        status.setInk (dim);
        status.setText (tr (u8"브라우저에서 톤을 고르면 여기로 돌아옵니다.", u8"Choose a tone in the browser, and it comes here."));
    }
    load.setEnabled (! loading && ! models.empty());
    model.setEnabled (models.size() > 1);
    page.setEnabled (chosen && chosen->url.isNotEmpty());
    resized();
    repaint();
}

void Tone3000Panel::paint (juce::Graphics& g)
{
    g.fillAll (panel);
    auto top = getLocalBounds().reduced (16, 0).withHeight (56);
    g.setColour (text);
    g.setFont (font (22, true));
    g.drawText ("TONE3000", top, juce::Justification::centredLeft);
    g.setColour (dim);
    g.setFont (font (12.5f));
    g.drawText ("Powered by TONE3000", getLocalBounds().reduced (16, 0).removeFromBottom (30), juce::Justification::centredRight);
    if (card.isEmpty())
        return;
    parts::paintCard (g, card);
    if (chosen && ! image.isEmpty())
        Picture::drawPicture (g, picture (chosen->image), image, 6);
    else if (! chosen)
    {
        g.setFont (font (14));
        g.drawFittedText (tr (u8"왼쪽에서 톤을 고르거나\n‘TONE3000 둘러보기’로 전체 목록에서 찾으세요.", u8"Choose a tone at the left, or find one\nin the whole catalogue with ‘Browse TONE3000’."), card.reduced (20), juce::Justification::centred, 3);
    }
}

void Tone3000Panel::resized()
{
    auto r = getLocalBounds().reduced (16, 0);
    auto top = r.removeFromTop (56).withSizeKeepingCentre (r.getWidth(), 34);
    status.setBounds (r.removeFromBottom (30).withTrimmedRight (150).withTrimmedTop (6));
    card = {};
    if (key.isVisible())
    {
        r = r.withWidth (juce::jmin (640, r.getWidth()));
        intro.setBounds (r.removeFromTop (juce::jmin (r.getHeight() - 90, intro.heightFor (r.getWidth()) + 10)));
        r.removeFromTop (10);
        key.setBounds (r.removeFromTop (34));
        r.removeFromTop (10);
        auto row = r.removeFromTop (34);
        saveKey.setBounds (row.removeFromLeft (90));
        row.removeFromLeft (8);
        getKey.setBounds (row.removeFromLeft (210));
        row.removeFromLeft (8);
        cancelKey.setBounds (row.removeFromLeft (80));
        return;
    }
    browse.setBounds (top.removeFromRight (170));
    top.removeFromRight (8);
    account.setBounds (top.removeFromRight (juce::jmin (150, top.getWidth() / 3)));
    auto left = r.removeFromLeft (juce::jmax (300, r.getWidth() * 46 / 100));
    r.removeFromLeft (12);
    auto row = left.removeFromTop (32);
    // Each as wide as its word, and the rest shared
    const auto wordWidth = [this] (const juce::TextButton& b) { return juce::GlyphArrangement::getStringWidthInt (getLookAndFeel().getTextButtonFont (const_cast<juce::TextButton&> (b), 32), b.getButtonText()); };
    auto spare = row.getWidth();
    for (auto* b : tabs)
        spare -= wordWidth (*b);
    for (auto* b : tabs)
        b->setBounds (row.removeFromLeft (wordWidth (*b) + spare / tabs.size()).reduced (2, 0));
    left.removeFromTop (8);
    rows.setBounds (left);
    card = r;
    auto c = card.reduced (14, 12);
    auto buttons = c.removeFromBottom (34);
    page.setBounds (buttons.removeFromRight (80));
    buttons.removeFromRight (8);
    load.setBounds (buttons);
    c.removeFromBottom (8);
    model.setBounds (c.removeFromBottom (34));
    c.removeFromBottom (8);
    image = {};
    if (chosen && picture (chosen->image) != nullptr)
    {
        image = c.removeFromTop (juce::jmin (c.getHeight() * 45 / 100, c.getWidth() * 9 / 16));
        c.removeFromTop (8);
    }
    title.setBounds (c.removeFromTop (juce::jmin (44, title.heightFor (c.getWidth()) + 2)));
    facts.setBounds (c.removeFromTop (38));
    about.setBounds (c);
}
