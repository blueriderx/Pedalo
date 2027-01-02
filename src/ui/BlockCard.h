#pragma once
#include "session/Session.h"
#include "Style.h"

/** One block of the chain, drawn as a pedal-like card. */
class BlockCard : public juce::Component,
                  public juce::TooltipClient
{
public:
    struct Listener
    {
        virtual ~Listener() = default;
        virtual void cardDragged (BlockCard&, const juce::MouseEvent&, bool finished) = 0;
        virtual void openEditor (int uid) = 0;
        virtual void choosePlugin (BlockCard&) {} // another one, for this place
        virtual void chooseKnobs (int /*uid*/) {} // those of a plug-in, for its card
        virtual void browseTones (BlockCard&) {} // TONE3000, for this block
        virtual bool canBrowseTones() const { return false; }
        virtual void showKnobMenu (BlockCard&, const juce::String& /*id*/, juce::Component& /*knob*/) {}
    };

    /** `asPanel`: not a pedal but a flat plate with large knobs, for the view of the signal flow. It takes the size it is given. */
    BlockCard (Session&, BlockPtr, Listener&, bool asPanel = false);
    void showMenu();

    juce::String details() const; // the lines under the title
    static juce::String basis (BlockType, int model = 0); // the well-known pedal, amp or speaker behind it, if there is one
    static int widthFor (const Block&);
    static int heightFor (const Block&); // what its contents need; cards are never stretched beyond it
    void sync();    // after the block's state changed without the block being replaced
    void refresh(); // called a few times a second, for live indicators

    /** The painted case, and where on it is written in which colour. */
    juce::Image face (float scale) const;
    const style::Skin& skin() const { return style::skinFor (*block); }
    juce::Rectangle<int> textArea() const { return detailArea; }
    const style::Gear* picture() const { return gear; } // nullptr when the card is painted
    juce::Rectangle<int> panelArea() const; // around the knobs and buttons

    juce::String getTooltip() override;
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    const BlockPtr block;

private:
    void chooseFile();
    void showFiles();
    void change();
    bool canChange() const { return block->type == BlockType::plugin || isFileBlock(); } // by a click on the case
    juce::String title() const;
    void paintCurve (juce::Graphics&, juce::Rectangle<float>) const;
    void chooseModel (int index);
    void showModels();
    void layoutMixer (juce::Rectangle<int>);
    void layoutGear();
    void layoutPanel();
    void paintPanel (juce::Graphics&);
    void showGear();
    void paintGear (juce::Graphics&);
    juce::String gearText() const;
    void showRemoveButton();
    juce::Point<float> onCard (juce::Point<float> p) const { return p * gearScale + gearOrigin; } // from places on the picture
    juce::Rectangle<int> onCard (juce::Rectangle<float> r) const { return (r * gearScale + gearOrigin).toNearestInt(); }
    bool isCompact() const { return block->lane != Lane::main; } // lower: there are two rows
    bool isFileBlock() const { return block->type == BlockType::nam || block->type == BlockType::ir; }
    bool isModelBlock() const { return block->type == BlockType::amp || block->type == BlockType::cabinet; } // the same row, for what is built in
    bool hasReading() const // on its second line: the gain, or the time in effect
    {
        return block->type == BlockType::compressor || block->type == BlockType::studioCompressor || block->type == BlockType::delay || block->type == BlockType::digitalDelay
               || block->type == BlockType::noiseReducer;
    }
    bool hasCurve() const { return block->type == BlockType::eq || isCabinet (block->type); }

    Session& session;
    Listener& listener;
    const juce::Colour colour;
    const bool flat; // the plate

    style::PowerButton power;
    juce::TextButton removeButton { juce::String (u8"✕") }, previous { juce::String (u8"◀") }, next { juce::String (u8"▶") }, main, more;
    juce::OwnedArray<style::Knob> knobs;
    juce::OwnedArray<juce::TextButton> toggles;
    std::unique_ptr<juce::FileChooser> chooser;
    void makeKnob (const juce::String& id, std::unique_ptr<style::Knob>);
    void makePluginKnobs (PluginBlock&);
    void refreshKnobs(); // what turned without them: MIDI, scenes, the plug-in's own window
    std::vector<PluginBlock::Shown> shownKnobs;
    int knobTicks = 0;
    std::map<juce::String, float> seen; // where each parameter stood last time
    juce::String shownLive; // details() as last drawn, for the blocks whose text changes while playing
    juce::Rectangle<int> curveArea, detailArea, titleArea;
    const style::Gear* gear = nullptr; // the picture it is shown as
    float gearScale = 1;               // smaller than 1 only in a window too low for it
    juce::Point<float> gearOrigin;
    juce::Image faceImage; // face() as last drawn
    float faceScale = 0;
    const style::Skin* faceSkin = nullptr;
    bool dragging = false, scrolling = false, gateOpen = false; // scrolling: this touch was left to the viewport
};

#if JUCE_ANDROID
/** A copy, in the app's folder, of a document picked on Android (a content:// URL); none if it can't be read. */
juce::File importCopy (const juce::URL&);
#endif
