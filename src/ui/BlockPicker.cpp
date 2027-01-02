#include "BlockPicker.h"
#include <numeric>

using namespace style;

namespace
{
constexpr int pictureHeight = 118, tileHeight = pictureHeight + 62, sideWidth = 168;
int lastGroup = 0; // comes up again next time

/** The card as it looks in the chain, made smaller. Kept, as the big ones take some milliseconds. */
juce::Image picture (Session& session, BlockCard::Listener& listener, BlockType type, int model)
{
    static std::map<std::tuple<int, int, bool>, juce::Image> drawn;
    auto& image = drawn[{ (int) type, model, language::korean() }];
    if (image.isNull())
    {
        auto block = session.makeBlock (type);
        if (model >= 0)
            block->param ("model")->set ((float) model);
        BlockCard card (session, block, listener);
        card.setSize (BlockCard::widthFor (*block), BlockCard::heightFor (*block));
        card.sync();
        const auto scale = juce::jmin (2.0f * pictureHeight / (float) card.getHeight(), 2.0f * 150 / (float) card.getWidth()); // twice, for dense screens
        image = card.createComponentSnapshot (card.getLocalBounds(), true, scale);
    }
    return image;
}
}

struct BlockPicker::Tile : juce::Button
{
    explicit Tile (const Entry& e) : Button (e.name), entry (e), basis (BlockCard::basis (e.type, juce::jmax (0, e.model)))
    {
        setTitle (e.name);
        setTooltip (basis);
        setEnabled (e.enabled);
    }
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (down ? raised.brighter (0.15f) : over ? raised : background.withAlpha (0.55f));
        g.fillRoundedRectangle (r, 8);
        g.setColour (over || hasKeyboardFocus (true) ? accent : outline.withAlpha (0.7f));
        g.drawRoundedRectangle (r, 8, 1);
        g.setOpacity (isEnabled() ? 1.0f : 0.35f);
        auto area = getLocalBounds().reduced (8);
        const auto place = area.removeFromTop (pictureHeight);
        if (image.isValid())
            g.drawImage (image, place.toFloat(), juce::RectanglePlacement::centred | juce::RectanglePlacement::onlyReduceInSize);
        g.setColour (style::text.withAlpha (isEnabled() ? 1.0f : 0.4f));
        g.setFont (font (14, true));
        area.removeFromTop (4);
        g.drawFittedText (entry.name, area.removeFromTop (basis.isEmpty() ? 36 : 20), juce::Justification::centred, basis.isEmpty() ? 2 : 1, 0.75f);
        g.setColour (dim);
        g.setFont (font (12));
        g.drawFittedText (basis, area, juce::Justification::centredTop, 1, 0.75f);
    }
    const Entry& entry;
    const juce::String basis; // the well-known one behind it
    juce::Image image;
};

BlockPicker::BlockPicker (Session& s, BlockCard::Listener& l, std::vector<Group> g) : session (s), listener (l), groups (std::move (g))
{
    setTitle (tr (u8"블록 추가", u8"Add block"));
    for (int i = 0; i < (int) groups.size(); ++i)
    {
        auto* b = tabs.add (new juce::TextButton (groups[(size_t) i].name));
        b->onClick = [this, i] { choose (i); };
        addAndMakeVisible (b);
        tabBox.addItem (groups[(size_t) i].name, i + 1);
    }
    tabBox.setTitle (tr (u8"종류", u8"Kind"));
    tabBox.onChange = [this] { choose (tabBox.getSelectedId() - 1); };
    addChildComponent (tabBox);
    viewport.setViewedComponent (&grid, false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);
    setWantsKeyboardFocus (true);
    choose (juce::isPositiveAndBelow (lastGroup, (int) groups.size()) && groups[(size_t) lastGroup].menu == nullptr ? lastGroup : 0);
}

BlockPicker::~BlockPicker() = default; // here, where a tile is known

juce::Point<int> BlockPicker::sizeFor (juce::Rectangle<int> r) const
{
    const juce::Point<int> most (juce::jmin (860, r.getWidth() - 40), juce::jmin (610, r.getHeight() - 130));
    if (groups.size() > 1)
        return most;
    const auto count = juce::jmax (1, tiles.size()), columns = juce::jmin (count <= 4 ? count : 4, juce::jmax (2, (most.x - 32) / 168));
    return { juce::jmin (most.x, columns * 190 + 32), juce::jmin (most.y, ((count + columns - 1) / columns) * (tileHeight + 8) + 24) };
}

//==============================================================================
BlockShelf::BlockShelf()
{
    viewport.setViewedComponent (&row, false);
    viewport.setScrollBarsShown (false, false, false, true);
    addAndMakeVisible (viewport);
}

void BlockShelf::setKinds (const juce::StringArray& names)
{
    buttons.clear();
    for (int i = 0; i < names.size(); ++i)
    {
        auto* b = buttons.add (new juce::TextButton (names[i]));
        b->setTooltip (tr (u8"블록 추가: ", u8"Add a block: ") + names[i]);
        b->onClick = [this, i, b] { if (onChoice != nullptr) onChoice (i, *b); };
        row.addAndMakeVisible (b);
    }
    resized();
}

static constexpr int shelfGap = 4, shelfPadding = 18; // with less, the names are drawn with dots

std::vector<int> BlockShelf::widths (int padding) const
{
    std::vector<int> all;
    for (auto* b : buttons)
        all.push_back (juce::GlyphArrangement::getStringWidthInt (font (15), b->getButtonText()) + padding);
    return all;
}

int BlockShelf::heightFor (int width, int rowHeight, bool oneRow) const
{
    const auto all = widths (shelfPadding);
    const auto fits = std::accumulate (all.begin(), all.end(), shelfGap * ((int) all.size() - 1)) <= width;
    return oneRow || fits ? rowHeight : 2 * rowHeight + shelfGap;
}

void BlockShelf::resized()
{
    viewport.setBounds (getLocalBounds());
    if (buttons.isEmpty())
        return;
    rows = getHeight() > height + shelfGap ? 2 : 1;
    const auto each = (getHeight() - (rows - 1) * shelfGap) / rows, count = buttons.size();
    const auto natural = widths (shelfPadding);
    // Where the second row begins: as soon as the first is full
    auto first = count;
    if (rows == 2)
        for (int i = 0, x = 0; i < count && first == count; x += natural[(size_t) i] + shelfGap, ++i)
            if (x + natural[(size_t) i] > getWidth())
                first = i;
    int right = 0;
    for (const auto& [from, to, y] : { std::tuple { 0, first, 0 }, std::tuple { first, count, each + shelfGap } })
    {
        if (from == to)
            continue;
        const auto used = std::accumulate (natural.begin() + from, natural.begin() + to, shelfGap * (to - from - 1));
        const auto spare = juce::jlimit (0, 28, (getWidth() - used) / (to - from)); // wider where there is room
        int x = 0;
        for (int i = from; i < to; ++i)
        {
            buttons[i]->setBounds (x, y, natural[(size_t) i] + spare, each);
            x += natural[(size_t) i] + spare + shelfGap;
        }
        right = juce::jmax (right, x - shelfGap);
    }
    row.setSize (juce::jmax (getWidth(), right), getHeight());
}

//==============================================================================

void BlockPicker::choose (int group)
{
    if (! juce::isPositiveAndBelow (group, (int) groups.size()))
        return;
    if (const auto& g = groups[(size_t) group]; g.menu != nullptr)
    {
        tabBox.setSelectedId (shown + 1, juce::dontSendNotification);
        g.menu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (isNarrow() ? (juce::Component*) &tabBox : tabs[group]).withDeletionCheck (*this),
                                [safe = juce::Component::SafePointer<BlockPicker> (this)] (int result) { if (result != 0 && safe != nullptr && safe->onDone != nullptr) safe->onDone(); });
        return;
    }
    shown = group;
    if (groups.size() > 1)
        lastGroup = group;
    for (int i = 0; i < tabs.size(); ++i)
        tabs[i]->setToggleState (i == group, juce::dontSendNotification);
    tabBox.setSelectedId (group + 1, juce::dontSendNotification);
    tiles.clear();
    for (auto& e : groups[(size_t) group].entries)
    {
        auto* t = tiles.add (new Tile (e));
        t->onClick = [this, t]
        {
            const auto add = t->entry.add, done = onDone; // this may be gone after either
            add();
            if (done != nullptr)
                done();
        };
        grid.addAndMakeVisible (t);
    }
    viewport.setViewPosition (0, 0);
    resized();
    startTimer (1);
}

void BlockPicker::timerCallback()
{
    for (auto* t : tiles)
        if (t->image.isNull())
        {
            t->image = picture (session, listener, t->entry.type, t->entry.model);
            t->repaint();
            return;
        }
    stopTimer();
}

void BlockPicker::paint (juce::Graphics& g) { g.fillAll (panel); }

bool BlockPicker::keyPressed (const juce::KeyPress& k)
{
    if (k != juce::KeyPress::upKey && k != juce::KeyPress::downKey)
        return false;
    const auto next = shown + (k == juce::KeyPress::upKey ? -1 : 1);
    if (juce::isPositiveAndBelow (next, (int) groups.size()) && groups[(size_t) next].menu == nullptr)
        choose (next);
    return true;
}

void BlockPicker::resized()
{
    auto r = getLocalBounds().reduced (10);
    const auto single = groups.size() < 2;
    tabBox.setVisible (isNarrow() && ! single);
    for (auto* t : tabs)
        t->setVisible (! isNarrow() && ! single);
    if (single) {}
    else if (isNarrow())
        tabBox.setBounds (r.removeFromTop (40));
    else
    {
        auto side = r.removeFromLeft (sideWidth);
        for (auto* t : tabs)
        {
            t->setBounds (side.removeFromTop (juce::jmin (40, r.getHeight() / juce::jmax (1, tabs.size()) - 6)));
            side.removeFromTop (6);
        }
    }
    if (! single)
        (void) (isNarrow() ? r.removeFromTop (8) : r.removeFromLeft (10));
    viewport.setBounds (r);
    const auto width = r.getWidth() - viewport.getScrollBarThickness() - 2;
    const auto columns = juce::jmax (2, width / 160), each = (width - (columns - 1) * 8) / columns;
    for (int i = 0; i < tiles.size(); ++i)
        tiles[i]->setBounds ((i % columns) * (each + 8), (i / columns) * (tileHeight + 8), each, tileHeight);
    grid.setSize (width, ((tiles.size() + columns - 1) / columns) * (tileHeight + 8));
}
