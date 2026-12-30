#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "engine/Block.h"

// The rendered pictures of the built-in blocks. assets/gear/make_gear.py models and renders them, and
// writes down where on them the controls are. Message thread only.

namespace style
{
/** One picture. Places are in the points of a card at 100 %. */
struct Gear
{
    juce::String name;
    int width = 0, height = 0;
    juce::String knob;          // which kind of knob it has
    float knobRadius = 0;
    std::map<juce::String, juce::Point<float>> controls; // the centres of knobs and toggles, by parameter
    juce::Point<float> lamp, power;
    float lampRadius = 0, powerRadius = 0;
    juce::Rectangle<float> text, badge, grille, screen; // badge: the plate with the model's name, or the key under it; grille: where a curve goes; screen: for lines of text
    juce::Colour ink;           // what is printed on it, and the values under the knobs
    juce::Colour label;         // what the app writes on the badge; transparent when the name is in the picture
    bool isPedal = false;       // switched with the foot; the others have a small toggle
};

/** nullptr for the blocks that are painted by Skin.cpp: plug-ins, the mixer, and everything in a lane, where cards are low. */
const Gear* gearFor (const Block&);

/** The picture without its controls, at so many pixels per point. */
juce::Image gearFace (const Gear&, float scale);

/** `angle` as of JUCE's rotary sliders: clockwise from the top. */
void paintGearKnob (juce::Graphics&, const juce::String& kind, juce::Point<float> centre, float radius, float angle, bool hover);
void paintGearToggle (juce::Graphics&, juce::Point<float> centre, float radius, bool on, bool hover);
/** What a lamp adds to the picture, which has it switched off. */
void paintGearLight (juce::Graphics&, juce::Point<float> centre, float radius, juce::Colour);
} // namespace style
