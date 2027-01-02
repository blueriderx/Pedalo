#pragma once
#include "BlockCard.h"

/** The chain as a diagram: a small box for each block, joined by lines, and below it the chosen one with large knobs. */
class FlowView : public juce::Component
{
public:
    FlowView (Session&, BlockCard::Listener&);
    ~FlowView() override;

    struct Spot { int index; Lane lane; };
    std::function<void (Spot, juce::Rectangle<int> onScreen)> onAdd; // a + between two blocks

    /** Room that is kept free at the top of the diagram, for the buttons that add blocks. */
    void setHeader (int height);

    void sync();    // after the chain or the state of a block changed
    void refresh(); // a few times a second
    void select (int uid);
    int selected() const { return chosen; }
    BlockCard* panel() const { return card.get(); } // null while the chain is empty

    /** Where something dropped at p (in this component) goes, and the block it hits, if any. */
    Spot spotAt (juce::Point<int> p) const;
    BlockPtr blockAt (juce::Point<int> p) const;

    void resized() override;
    void paint (juce::Graphics&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    struct Node;
    struct Plus;
    struct Map;

    Spot spotOn (juce::Point<int> onMap, int ignoredUid) const;
    void drag (Node&, const juce::MouseEvent&, bool finished);
    void layoutMap();
    void reveal();

    Session& session;
    BlockCard::Listener& listener;
    juce::Viewport viewport;
    std::unique_ptr<Map> map;
    std::vector<std::unique_ptr<Node>> nodes; // in the order of the chain
    std::vector<std::unique_ptr<Plus>> pluses;
    std::unique_ptr<BlockCard> card;
    int chosen = 0, header = 0;
};
