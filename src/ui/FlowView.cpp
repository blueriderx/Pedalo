#include "FlowView.h"

using namespace style;

namespace
{
constexpr int nodeWidth = 92, tallNode = 54, wire = 36, margin = 14, endWidth = 58;
}

//==============================================================================
/** One block. A click chooses it, a double click or its lamp turns it on and off, and it can be dragged to another place. */
struct FlowView::Node : juce::Button
{
    struct Lamp : juce::Button
    {
        Lamp() : Button ("Lamp") { setTitle (tr (u8"켜기/끄기", u8"On/off")); }
        void paintButton (juce::Graphics& g, bool over, bool) override
        {
            const auto r = getLocalBounds().toFloat().withSizeKeepingCentre (10, 10);
            g.setColour (getToggleState() ? colour : juce::Colours::black.withAlpha (0.6f));
            g.fillEllipse (r);
            g.setColour (over || hasKeyboardFocus (true) ? style::text : getToggleState() ? colour.brighter (0.4f) : dim);
            g.drawEllipse (r, 1.2f);
        }
        juce::Colour colour;
    };

    Node (FlowView& v, BlockPtr b) : Button ("Block"), view (v), block (std::move (b))
    {
        lamp.colour = colourFor (block->type);
        lamp.onClick = [this] { toggle(); };
        addAndMakeVisible (lamp);
        sync();
    }

    void sync()
    {
        const auto on = ! block->bypassed && ! block->faulted;
        lamp.setToggleState (on, juce::dontSendNotification);
        setTitle (block->displayName() + (on ? juce::String() : tr (u8", 꺼짐", u8", off")));
        setTooltip (BlockCard::basis (block->type, block->param ("model") != nullptr ? juce::roundToInt (block->param ("model")->get()) : 0));
        repaint();
    }
    void toggle() { view.session.setBypassed (block->uid, ! block->bypassed); }
    void clicked() override { view.select (block->uid); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        scrolling = false;
        if (e.mods.isPopupMenu())
        {
            view.select (block->uid);
            if (auto* p = view.panel())
                p->showMenu();
            return;
        }
        Button::mouseDown (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
            return;
        if (block->type == BlockType::mix || scrolling || (! dragging && e.getDistanceFromDragStart() < 6))
            return Button::mouseDrag (e);
        if (e.source.isTouch() && ! dragging)
        {
            if (e.getLengthOfMousePress() < 350) // a quick finger scrolls
            {
                scrolling = true;
                return;
            }
            setViewportIgnoreDragFlag (true);
        }
        dragging = true;
        setAlpha (0.6f);
        view.drag (*this, e, false);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        setViewportIgnoreDragFlag (false);
        if (std::exchange (dragging, false))
        {
            setAlpha (1);
            setState (buttonNormal);
            view.drag (*this, e, true);
            return;
        }
        if (! e.mods.isPopupMenu() && ! scrolling)
            Button::mouseUp (e);
    }
    void mouseDoubleClick (const juce::MouseEvent&) override { toggle(); }

    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const auto on = lamp.getToggleState(), isChosen = view.chosen == block->uid;
        const auto colour = colourFor (block->type);
        const auto r = getLocalBounds().toFloat().reduced (2);
        juce::Path shape;
        shape.addRoundedRectangle (r, 6);
        g.setGradientFill (juce::ColourGradient (on ? raised.interpolatedWith (colour, 0.30f) : raised, 0, r.getY(), on ? raised.interpolatedWith (colour, 0.06f) : style::panel, 0, r.getBottom(), false));
        g.fillPath (shape);
        {
            juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (shape);
            g.setColour (on ? colour : outline.brighter (0.2f));
            g.fillRect (r.withHeight (4));
        }
        g.setColour (isChosen ? accent : hasKeyboardFocus (true) ? style::text : over ? dim : outline);
        g.strokePath (shape, juce::PathStrokeType (isChosen ? 2.5f : 1.0f));
        auto words = getLocalBounds().reduced (7, 4).withTrimmedTop (12);
        g.setColour (block->error.isNotEmpty() || block->faulted ? danger : on ? style::text : dim);
        g.setFont (font (13, on));
        g.drawFittedText (block->displayName(), words, juce::Justification::centred, 2, 0.75f);
    }
    void resized() override { lamp.setBounds (getWidth() - 25, 3, 22, 20); }

    FlowView& view;
    const BlockPtr block;
    Lamp lamp;
    bool dragging = false, scrolling = false;
};

/** Adds a block at this place of the line. */
struct FlowView::Plus : juce::Button
{
    Plus (FlowView& v, Spot s, const juce::String& after) : Button ("+"), spot (s)
    {
        setTitle (after.isEmpty() ? tr (u8"맨 앞에 블록 추가", u8"Add a block in front") : tr (u8"%1 뒤에 블록 추가", u8"Add a block after %1").replace ("%1", after));
        setTooltip (getTitle());
        onClick = [this, &v] { if (v.onAdd != nullptr) v.onAdd (spot, getScreenBounds()); };
    }
    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const auto r = getLocalBounds().toFloat().withSizeKeepingCentre (17, 17);
        const auto lit = over || hasKeyboardFocus (true);
        g.setColour (lit ? accent : background);
        g.fillEllipse (r);
        g.setColour (lit ? accent : dim);
        g.drawEllipse (r, 1.2f);
        g.setColour (lit ? background : style::text);
        g.drawLine (r.getCentreX() - 4, r.getCentreY(), r.getCentreX() + 4, r.getCentreY(), 1.5f);
        g.drawLine (r.getCentreX(), r.getCentreY() - 4, r.getCentreX(), r.getCentreY() + 4, 1.5f);
    }
    const Spot spot;
};

struct FlowView::Map : juce::Component
{
    void paint (juce::Graphics& g) override
    {
        for (auto& [path, on] : wires)
        {
            g.setColour (on ? text.withAlpha (0.75f) : outline.brighter (0.15f));
            g.strokePath (path, juce::PathStrokeType (on ? 2.0f : 1.5f, juce::PathStrokeType::curved));
        }
        g.setFont (font (12.5f, true));
        for (auto& [area, name] : ends)
        {
            g.setColour (raised);
            g.fillRoundedRectangle (area.toFloat().reduced (2), 6);
            g.setColour (outline);
            g.drawRoundedRectangle (area.toFloat().reduced (2), 6, 1);
            g.setColour (text);
            g.drawFittedText (name, area.reduced (5), juce::Justification::centred, 2);
        }
        g.setColour (colourFor (BlockType::mix));
        for (auto& [area, name] : letters)
            g.drawText (name, area, juce::Justification::centred);
        if (! mark.isEmpty())
        {
            g.setColour (accent);
            g.fillRoundedRectangle (mark.toFloat(), 2);
        }
    }
    std::vector<std::pair<juce::Path, bool>> wires; // and whether sound goes through
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> ends, letters;
    juce::Rectangle<int> mark; // where a dragged block would go
    int nodeHeight = tallNode, rowGap = 22; // less in a low window
    int rowA = 0, rowB = 0, split = 0, joined = 0; // joined: where the mixer begins; 0 with one path
};

//==============================================================================
FlowView::FlowView (Session& s, BlockCard::Listener& l) : session (s), listener (l), map (std::make_unique<Map>())
{
    viewport.setViewedComponent (map.get(), false);
    addAndMakeVisible (viewport);
    sync();
}

FlowView::~FlowView() = default;

void FlowView::sync()
{
    const auto& chain = session.blocks();
    const auto isSame = nodes.size() == chain.size() && std::equal (nodes.begin(), nodes.end(), chain.begin(), [] (auto& n, auto& b) { return n->block == b; });
    if (isSame)
        for (auto& n : nodes)
            n->sync();
    else
    {
        // A block that was just added is the one to turn the knobs of; one that went leaves its place to the next
        int place = 0, added = 0, uid = 0;
        for (size_t i = 0; i < nodes.size(); ++i)
            if (nodes[i]->block->uid == chosen)
                place = (int) i;
        for (auto& b : chain)
            if (std::none_of (nodes.begin(), nodes.end(), [&b] (auto& n) { return n->block->uid == b->uid; }))
            {
                ++added;
                uid = b->uid;
            }
        const auto first = nodes.empty();
        nodes.clear();
        for (auto& b : chain)
        {
            nodes.push_back (std::make_unique<Node> (*this, b));
            map->addAndMakeVisible (*nodes.back());
        }
        if (added == 1 && ! first)
            chosen = uid;
        else if (session.find (chosen) == nullptr)
            chosen = chain.empty() ? 0 : chain[(size_t) juce::jlimit (0, (int) chain.size() - 1, place)]->uid;
    }
    layoutMap(); // a block may have changed lanes without changing places
    select (chosen);
}

void FlowView::select (int uid)
{
    const auto block = session.find (uid);
    chosen = block != nullptr ? uid : 0;
    if (block == nullptr)
        card.reset();
    else if (card == nullptr || card->block != block)
    {
        card = std::make_unique<BlockCard> (session, block, listener, true);
        addAndMakeVisible (*card);
        resized();
    }
    else
        card->sync();
    for (auto& n : nodes)
        n->repaint();
    repaint();
}

/** Scrolls to the chosen block, with the + at both of its sides. */
void FlowView::reveal()
{
    for (auto& n : nodes)
        if (n->block->uid == chosen && viewport.getWidth() > 0)
        {
            const auto wanted = n->getBounds().expanded (wire, 6);
            auto at = viewport.getViewPosition();
            at.x = juce::jlimit (juce::jmin (wanted.getX(), wanted.getRight() - viewport.getViewWidth()), wanted.getX(), at.x);
            at.y = juce::jlimit (juce::jmin (wanted.getY(), wanted.getBottom() - viewport.getViewHeight()), wanted.getY(), at.y);
            viewport.setViewPosition (at);
        }
}

void FlowView::refresh()
{
    if (card != nullptr)
        card->refresh();
}

bool FlowView::keyPressed (const juce::KeyPress& k)
{
    const auto by = k == juce::KeyPress::leftKey ? -1 : k == juce::KeyPress::rightKey ? 1 : 0;
    for (int i = 0; by != 0 && i < (int) nodes.size(); ++i)
        if (nodes[(size_t) i]->block->uid == chosen && juce::isPositiveAndBelow (i + by, (int) nodes.size()))
        {
            select (nodes[(size_t) (i + by)]->block->uid);
            return true;
        }
    return false;
}

void FlowView::setHeader (int height)
{
    header = height;
    resized();
    repaint();
}

void FlowView::resized()
{
    auto r = getLocalBounds().withTrimmedTop (header);
    const auto split = session.mixer() != nullptr;
    const auto most = juce::jmin (270, r.getHeight() - tallNode - 24);
    const auto wanted = juce::jmin (most, r.getHeight() - ((split ? 2 : 1) * (tallNode + 22) + 34));
    const auto height = card == nullptr ? 0 : juce::jmax (juce::jmin (most, getWidth() < 560 ? 200 : 156), wanted);
    if (card != nullptr)
    {
        card->setBounds (r.removeFromBottom (height));
        r.removeFromBottom (8);
    }
    viewport.setBounds (r);
    layoutMap();
    reveal();
}

void FlowView::layoutMap()
{
    auto& m = *map;
    m.wires.clear();
    m.ends.clear();
    m.letters.clear();
    pluses.clear();
    const auto split = session.mixer() != nullptr;
    const auto bar = viewport.getScrollBarThickness();
    const auto room = viewport.getHeight() - bar - 12;
    m.rowGap = split && room < 2 * tallNode + 22 ? 10 : 22;
    m.nodeHeight = split ? juce::jlimit (40, tallNode, (room - m.rowGap) / 2) : juce::jlimit (40, tallNode, room);
    const auto nodeHeight = m.nodeHeight;
    const auto rowGap = m.rowGap;
    const auto rows = split ? 2 * nodeHeight + rowGap : nodeHeight;
    const auto height = juce::jmax (rows + 2 * 6, viewport.getHeight() - bar);
    const auto top = (height - rows) / 2;
    m.rowA = top;
    m.rowB = top + nodeHeight + rowGap;
    const auto middle = split ? top + (rows - nodeHeight) / 2 : top; // the shared path
    const auto cable = [&m] (float x1, float y1, float x2, float y2, bool on)
    {
        juce::Path p;
        p.startNewSubPath (x1, y1);
        if (juce::approximatelyEqual (y1, y2))
            p.lineTo (x2, y2);
        else
            p.cubicTo ((x1 + x2) / 2, y1, (x1 + x2) / 2, y2, x2, y2);
        m.wires.emplace_back (std::move (p), on);
    };
    const auto plus = [&] (int centreX, int rowY, Spot spot, const juce::String& after)
    {
        pluses.push_back (std::make_unique<Plus> (*this, spot, after));
        m.addAndMakeVisible (*pluses.back());
        pluses.back()->setBounds (juce::Rectangle<int> (30, 34).withCentre ({ centreX, rowY + nodeHeight / 2 }));
    };
    const auto centre = [nodeHeight] (int rowY) { return (float) rowY + (float) nodeHeight / 2; };

    int x = margin;
    m.ends.emplace_back (juce::Rectangle<int> (x, middle, endWidth, nodeHeight), tr (u8"입력", u8"In"));
    x += endWidth;
    m.split = m.joined = 0;
    int last = -1; // the block before, by index
    juce::String name;
    const auto next = [&] (int i, int rowY, Lane lane, int& at, int& before, juce::String& called, bool on)
    {
        cable ((float) at, centre (rowY), (float) (at + wire), centre (rowY), on);
        plus (at + wire / 2, rowY, { before + 1, lane }, called);
        at += wire;
        nodes[(size_t) i]->setBounds (at, rowY, nodeWidth, nodeHeight);
        at += nodeWidth;
        before = i;
        called = nodes[(size_t) i]->block->displayName();
    };
    for (int i = 0; i < (int) nodes.size(); ++i)
    {
        const auto& b = *nodes[(size_t) i]->block;
        if (b.lane != Lane::main)
            continue; // together with the mixer
        if (b.type != BlockType::mix)
        {
            next (i, middle, Lane::main, x, last, name, true);
            continue;
        }
        // The path forks, and the mixer joins it again
        cable ((float) x, centre (middle), (float) (x + wire), centre (middle), true);
        plus (x + wire / 2, middle, { last + 1, Lane::main }, name);
        x += wire;
        m.split = x;
        const auto off = b.bypassed || b.faulted;
        std::array<int, 2> ends {};
        for (auto lane : { Lane::a, Lane::b })
        {
            const auto isA = lane == Lane::a;
            const auto y = isA ? m.rowA : m.rowB;
            auto at = x + 26, before = -1;
            const auto on = isA || ! off; // switched off, only A is heard
            cable ((float) x, centre (middle), (float) at, centre (y), on);
            m.letters.emplace_back (juce::Rectangle<int> (x - 2, isA ? y + 2 : y + nodeHeight - 18, 20, 16), isA ? "A" : "B");
            juce::String called;
            for (int k = 0; k < (int) nodes.size(); ++k)
                if (nodes[(size_t) k]->block->lane == lane)
                    next (k, y, lane, at, before, called, on);
            cable ((float) at, centre (y), (float) (at + wire), centre (y), on);
            plus (at + wire / 2, y, { before < 0 ? last + 1 : before + 1, lane }, called);
            ends[isA ? 0 : 1] = at + wire;
        }
        const auto back = juce::jmax (ends[0], ends[1]);
        for (auto lane : { 0, 1 })
        {
            const auto y = lane == 0 ? m.rowA : m.rowB;
            const auto lit = lane == 0 || ! off;
            cable ((float) ends[(size_t) lane], centre (y), (float) back, centre (y), lit);
            cable ((float) back, centre (y), (float) (back + 26), centre (middle), lit);
        }
        x = back + 26;
        m.joined = x;
        nodes[(size_t) i]->setBounds (x, middle, nodeWidth, nodeHeight);
        x += nodeWidth;
        last = i;
        name = b.displayName();
    }
    cable ((float) x, centre (middle), (float) (x + wire), centre (middle), true);
    plus (x + wire / 2, middle, { last + 1, Lane::main }, name);
    x += wire;
    m.ends.emplace_back (juce::Rectangle<int> (x, middle, endWidth, nodeHeight), tr (u8"출력", u8"Out"));
    x += endWidth + margin;
    m.setSize (juce::jmax (x, viewport.getWidth()), height);
    m.repaint();
}

//==============================================================================
FlowView::Spot FlowView::spotOn (juce::Point<int> p, int ignoredUid) const
{
    const auto split = map->joined > 0;
    const auto after = split && p.x >= map->joined + nodeWidth / 2;
    const auto lane = ! split || after || p.x < map->split ? Lane::main : p.y < (map->rowA + map->rowB + map->nodeHeight) / 2 ? Lane::a : Lane::b;
    int index = 0, i = 0;
    for (auto& n : nodes)
    {
        if (n->block->uid == ignoredUid)
            continue;
        ++i;
        if (n->block->lane == lane && (n->block->type == BlockType::mix ? after : p.x > n->getBounds().getCentreX()))
            index = i;
    }
    return { index, lane };
}

FlowView::Spot FlowView::spotAt (juce::Point<int> p) const { return spotOn (map->getLocalPoint (this, p), 0); }

BlockPtr FlowView::blockAt (juce::Point<int> p) const
{
    if (card != nullptr && card->getBounds().contains (p))
        return card->block;
    for (auto& n : nodes)
        if (n->getBounds().contains (map->getLocalPoint (this, p)))
            return n->block;
    return nullptr;
}

void FlowView::drag (Node& n, const juce::MouseEvent& e, bool finished)
{
    const auto spot = spotOn (e.getEventRelativeTo (map.get()).getPosition(), n.block->uid);
    if (finished)
    {
        map->mark = {};
        map->repaint();
        session.move (n.block->uid, spot.index, spot.lane); // the nodes are rebuilt later, asynchronously
        return;
    }
    // Just after the one before it in the same lane, or else in front of the first
    int x = spot.lane == Lane::main ? margin + endWidth : map->split + 26, i = 0;
    auto y = spot.lane == Lane::b ? map->rowB : spot.lane == Lane::a ? map->rowA : map->joined > 0 ? (map->rowA + map->rowB) / 2 : map->rowA;
    for (auto& other : nodes)
        if (other->block != n.block && i++ < spot.index && other->block->lane == spot.lane)
            x = other->getRight();
    map->mark = { x + wire / 2 - 2, y - 3, 4, map->nodeHeight + 6 };
    map->repaint();
    const auto at = e.getEventRelativeTo (&viewport).getPosition();
    viewport.autoScroll (at.x, at.y, 40, 12);
}

void FlowView::paint (juce::Graphics& g)
{
    const auto r = viewport.getBounds().withTop (0).toFloat();
    g.setColour (background.withAlpha (0.7f));
    g.fillRoundedRectangle (r, 8);
    g.setColour (outline.withAlpha (0.35f));
    for (float y = r.getY() + (float) header + 10; y < r.getBottom() - 4; y += 16)
        for (float x = r.getX() + 10; x < r.getRight() - 4; x += 16)
            g.fillRect (x, y, 1.0f, 1.0f);
}
