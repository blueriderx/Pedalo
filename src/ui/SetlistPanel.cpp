#include "SetlistPanel.h"

using namespace style;

struct SetlistPanel::Row : juce::Component
{
    Row (SetlistPanel& p, int i) : owner (p), number (i)
    {
        const auto& song = p.shown()->songs[(size_t) i];
        const auto what = juce::String (i + 1) + ". ";
        title.setText (song.title, false);
        title.setTitle (what + tr (u8"곡 이름", u8"Song title"));
        title.setFont (font (15));
        title.setJustification (juce::Justification::centredLeft);
        title.onTextChange = [this] { owner.shown()->songs[(size_t) number].title = title.getText(); owner.changed (false); };
        preset.setTitle (what + tr (u8"프리셋", u8"Preset"));
        const auto file = Setlists::fileFor (song, p.root);
        for (int k = 0; k < p.presets.size(); ++k)
        {
            preset.addItem (p.presets[k].getFileNameWithoutExtension(), k + 1);
            if (p.presets[k] == file)
                preset.setSelectedId (k + 1, juce::dontSendNotification);
        }
        preset.setTextWhenNothingSelected (song.preset.isEmpty() ? tr (u8"프리셋 선택", u8"Choose a preset") : tr (u8"없는 프리셋: ", u8"Missing: ") + file.getFileNameWithoutExtension());
        preset.onChange = [this] { owner.shown()->songs[(size_t) number].preset = Setlists::pathFor (owner.presets[preset.getSelectedId() - 1], owner.root); owner.changed (false); };
        scene.setTitle (what + tr (u8"장면", u8"Scene"));
        scene.addItem (tr (u8"장면 그대로", u8"Any scene"), 1);
        for (int k = 0; k < 4; ++k)
            scene.addItem (tr (u8"장면 %1", u8"Scene %1").replace ("%1", juce::String (k + 1)), k + 2);
        scene.setSelectedId (song.scene + 2, juce::dontSendNotification);
        scene.onChange = [this] { owner.shown()->songs[(size_t) number].scene = scene.getSelectedId() - 2; owner.changed (false); };
        // Each rebuilds the rows, and with them the button that was pressed
        const auto later = [this] (std::function<void (std::vector<Song>&, size_t)> edit)
        {
            return [this, edit]
            {
                juce::MessageManager::callAsync ([o = SafePointer<SetlistPanel> (&owner), edit, i = (size_t) number]
                {
                    if (o == nullptr || o->shown() == nullptr || i >= o->shown()->songs.size())
                        return;
                    edit (o->shown()->songs, i);
                    o->changed (true);
                });
            };
        };
        up.onClick = later ([] (auto& s, size_t k) { if (k > 0) std::swap (s[k], s[k - 1]); });
        down.onClick = later ([] (auto& s, size_t k) { if (k + 1 < s.size()) std::swap (s[k], s[k + 1]); });
        remove.onClick = later ([] (auto& s, size_t k) { s.erase (s.begin() + (std::ptrdiff_t) k); });
        up.setTitle (what + tr (u8"위로", u8"Move up"));
        down.setTitle (what + tr (u8"아래로", u8"Move down"));
        remove.setTitle (what + tr (u8"빼기", u8"Remove"));
        up.setEnabled (i > 0);
        down.setEnabled (i + 1 < (int) p.shown()->songs.size());
        for (auto* c : std::initializer_list<juce::Component*> { &title, &preset, &scene, &up, &down, &remove })
            addAndMakeVisible (c);
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (dim);
        g.setFont (font (15));
        g.drawText (juce::String (number + 1), getLocalBounds().removeFromLeft (26), juce::Justification::centredLeft);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (0, 4);
        r.removeFromLeft (28);
        for (auto* b : { &remove, &down, &up })
        {
            b->setBounds (r.removeFromRight (30).withHeight (32));
            r.removeFromRight (4);
        }
        if (getHeight() > 50) // two lines on a phone
        {
            title.setBounds (r.removeFromTop (32));
            r = getLocalBounds().withTrimmedLeft (28).withTrimmedTop (40).reduced (0, 2);
            scene.setBounds (r.removeFromRight (r.getWidth() * 2 / 5).withTrimmedLeft (6));
            preset.setBounds (r);
            return;
        }
        scene.setBounds (r.removeFromRight (juce::jmin (120, r.getWidth() / 4)));
        r.removeFromRight (6);
        preset.setBounds (r.removeFromRight (r.getWidth() / 2));
        r.removeFromRight (6);
        title.setBounds (r);
    }

    SetlistPanel& owner;
    const int number;
    juce::TextEditor title;
    juce::ComboBox preset, scene;
    juce::TextButton up { juce::String (u8"↑") }, down { juce::String (u8"↓") }, remove { juce::String (u8"✕") };
};

SetlistPanel::SetlistPanel (Setlists& l, juce::File r, juce::Array<juce::File> p, std::function<std::pair<juce::File, int>()> h)
    : lists (l), root (std::move (r)), presets (std::move (p)), here (std::move (h)), index (juce::jmax (0, l.active))
{
    newList.setButtonText (tr (u8"새 목록", u8"New list"));
    deleteList.setButtonText (tr (u8"목록 삭제", u8"Delete list"));
    addButton.setButtonText (tr (u8"지금 프리셋을 곡으로 추가", u8"Add the present preset as a song"));
    play.setButtonText (tr (u8"이 순서로 연주: 이전/다음과 MIDI가 곡을 따라갑니다", u8"Play this list: previous, next and MIDI step through its songs"));
    play.setColour (juce::ToggleButton::tickColourId, accent);
    listBox.setTitle (tr (u8"곡 순서", u8"Setlist"));
    name.setTitle (tr (u8"목록 이름", u8"Name of the list"));
    name.setFont (font (15));
    name.setJustification (juce::Justification::centredLeft);
    listBox.onChange = [this] { index = listBox.getSelectedId() - 1; rebuild(); };
    newList.onClick = [this] { addList(); };
    deleteList.onClick = [this]
    {
        if (shown() == nullptr)
            return;
        lists.lists.erase (lists.lists.begin() + index);
        if (lists.active == index)
            lists.active = lists.position = -1;
        else if (lists.active > index)
            --lists.active;
        index = juce::jmax (0, index - 1);
        changed (true);
    };
    addButton.onClick = [this] { addSong(); };
    play.onClick = [this]
    {
        lists.active = play.getToggleState() ? index : -1;
        lists.position = -1;
        changed (false);
        if (lists.current() != nullptr && ! lists.current()->songs.empty() && onPlay != nullptr)
            onPlay (0);
    };
    name.onTextChange = [this]
    {
        if (auto* s = shown())
        {
            s->name = name.getText();
            listBox.changeItemText (index + 1, s->name);
            changed (false);
        }
    };
    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (true, false);
    for (auto* c : std::initializer_list<juce::Component*> { &listBox, &newList, &deleteList, &name, &play, &viewport, &addButton })
        addAndMakeVisible (c);
    setSize (680, 520);
    rebuild();
}

SetlistPanel::~SetlistPanel() = default;

void SetlistPanel::addList()
{
    lists.lists.push_back ({ tr (u8"곡 순서 ", u8"Setlist ") + juce::String (lists.lists.size() + 1), {} });
    index = (int) lists.lists.size() - 1;
    changed (true);
}

void SetlistPanel::addSong()
{
    if (shown() == nullptr)
        addList();
    const auto [preset, scene] = here();
    shown()->songs.push_back ({ preset == juce::File() ? tr (u8"새 곡", u8"New song") : preset.getFileNameWithoutExtension(), preset == juce::File() ? juce::String() : Setlists::pathFor (preset, root), scene });
    changed (true);
    viewport.setViewPosition (0, content.getHeight());
}

void SetlistPanel::changed (bool structure)
{
    if (structure)
    {
        if (lists.active == index)
            lists.position = -1;
        rebuild();
    }
    if (onChange != nullptr)
        onChange();
}

void SetlistPanel::rebuild()
{
    listBox.clear (juce::dontSendNotification);
    for (size_t i = 0; i < lists.lists.size(); ++i)
        listBox.addItem (lists.lists[i].name.isEmpty() ? "-" : lists.lists[i].name, (int) i + 1);
    listBox.setTextWhenNoChoicesAvailable (tr (u8"아직 목록이 없습니다", u8"No lists yet"));
    listBox.setTextWhenNothingSelected (listBox.getTextWhenNoChoicesAvailable());
    const auto* s = shown();
    listBox.setSelectedId (s != nullptr ? index + 1 : 0, juce::dontSendNotification);
    for (auto* c : std::initializer_list<juce::Component*> { &deleteList, &name, &play })
        c->setEnabled (s != nullptr);
    name.setText (s != nullptr ? s->name : juce::String(), false);
    play.setToggleState (s != nullptr && lists.active == index, juce::dontSendNotification);
    rows.clear();
    if (s != nullptr)
        for (int i = 0; i < (int) s->songs.size(); ++i)
            content.addAndMakeVisible (rows.add (new Row (*this, i)));
    resized();
}

void SetlistPanel::paint (juce::Graphics& g) { g.fillAll (panel); }

void SetlistPanel::resized()
{
    auto r = getLocalBounds().reduced (16, 14);
    auto row = r.removeFromTop (32);
    if (r.getWidth() < 480) // the two fields below the buttons, or their text has no room
    {
        newList.setBounds (row.removeFromLeft (row.getWidth() / 2).withTrimmedRight (3));
        deleteList.setBounds (row.withTrimmedLeft (3));
        r.removeFromTop (6);
        row = r.removeFromTop (32);
    }
    else
    {
        deleteList.setBounds (row.removeFromRight (100));
        row.removeFromRight (6);
        newList.setBounds (row.removeFromRight (100));
        row.removeFromRight (8);
    }
    listBox.setBounds (row.removeFromLeft (row.getWidth() / 2).withTrimmedRight (6));
    name.setBounds (row);
    r.removeFromTop (8);
    play.setBounds (r.removeFromTop (30));
    r.removeFromTop (6);
    addButton.setBounds (r.removeFromBottom (34));
    r.removeFromBottom (8);
    viewport.setBounds (r);
    const auto rowHeight = r.getWidth() < 480 ? 78 : 40;
    const auto width = r.getWidth() - viewport.getScrollBarThickness() - 2;
    for (int i = 0; i < rows.size(); ++i)
        rows[i]->setBounds (0, i * rowHeight, width, rowHeight);
    content.setSize (width, rows.size() * rowHeight);
}
