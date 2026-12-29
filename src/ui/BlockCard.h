#pragma once
#include "session/Session.h"
#include "Style.h"

/** One block of the chain, drawn as a pedal-like card. */
class BlockCard : public juce::Component
{
public:
    struct Listener
    {
        virtual ~Listener() = default;
        virtual void cardDragged (BlockCard&, const juce::MouseEvent&, bool finished) = 0;
        virtual void openEditor (int uid) = 0;
    };

    BlockCard (Session&, BlockPtr, Listener&);

    juce::String details() const; // the lines under the title
    static int widthFor (const Block&);
    static int heightFor (const Block&); // what its contents need; cards are never stretched beyond it
    void sync();    // after the block's state changed without the block being replaced
    void refresh(); // called a few times a second, for live indicators

    /** The painted case of a built-in block, and where on it is written in which colour. */
    juce::Image face (float scale) const;
    const style::Skin* skin() const { return style::skinFor (*block); }
    juce::Rectangle<int> textArea() const { return detailArea; }
    juce::Rectangle<int> panelArea() const; // around the knobs

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    const BlockPtr block;

private:
    void chooseFile();
    void showMenu();
    juce::String title() const;
    void paintCurve (juce::Graphics&, juce::Rectangle<float>) const;
    void chooseModel (int index);
    void showModels();
    void layoutMixer (juce::Rectangle<int>);
    bool isCompact() const { return block->lane != Lane::main; } // lower: there are two rows
    bool isFileBlock() const { return block->type == BlockType::nam || block->type == BlockType::ir; }
    bool isModelBlock() const { return block->type == BlockType::amp || block->type == BlockType::cabinet; } // the same row, for what is built in
    bool hasCurve() const { return block->type == BlockType::eq || isCabinet (block->type); }

    Session& session;
    Listener& listener;
    const juce::Colour colour;

    style::PowerButton power;
    juce::TextButton removeButton { juce::String (u8"✕") }, previous { juce::String (u8"◀") }, next { juce::String (u8"▶") }, main;
    juce::OwnedArray<style::Knob> knobs;
    juce::OwnedArray<juce::TextButton> toggles;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String shownLive; // details() as last drawn, for the blocks whose text changes while playing
    juce::Rectangle<int> curveArea, detailArea;
    juce::Image faceImage; // face() as last drawn
    float faceScale = 0;
    const style::Skin* faceSkin = nullptr;
    bool dragging = false, scrolling = false, gateOpen = false; // scrolling: this touch was left to the viewport
};
