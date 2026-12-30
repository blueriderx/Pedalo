#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "engine/Block.h"

// What the blocks look like when they are painted: files, plug-ins and tools, and everything that is in a lane. The built-in
// pedals, amps and cabinets on the shared path are pictures instead (Gear.h). There are no maker's names or marks.

namespace style
{
enum class KnobStyle { fluted, skirted, pointer, capped };
enum class LampStyle { stomp, jewel };

struct Skin
{
    enum class Material { enamel, brushed, tolex, tweed };
    enum class Motif { none, press, tread, rings, facets, stripes, band, swirl, waves, pulse, echoes, plate, lanes };

    Material material = Material::enamel;
    Motif motif = Motif::none;
    juce::Colour body, ink;        // the case, and what is written on it
    juce::Colour panel, panelInk;  // the plate that the knobs are on; the same as the case for pedals
    juce::Colour knob, mark, lamp; // the knob, the line on it, and the light
    KnobStyle knobStyle = KnobStyle::fluted;
    LampStyle lampStyle = LampStyle::stomp;
    juce::Colour screen;           // if there is one, the smaller print is on it, in this colour
    juce::Colour grille;           // cabinets only
    int speakerRows = 0, speakersPerRow = 0;
    float speakerSize = 1;         // against the room there is

    juce::Colour faint() const { return ink.interpolatedWith (body, 0.08f); } // smaller print
    juce::Colour detailInk() const { return hasScreen() ? screen : faint(); }
    bool hasScreen() const { return ! screen.isTransparent(); }
    bool hasPanel() const { return panel != body; }
};

/** The look of a block with its present model. */
const Skin& skinFor (const Block&);

/** The case with everything that doesn't change while playing. The areas are in the card's coordinates. */
juce::Image paintFace (const Skin&, juce::Rectangle<int> card, juce::Rectangle<int> detailArea, juce::Rectangle<int> panelArea, juce::Rectangle<int> grilleArea, float scale);

void paintKnob (juce::Graphics&, juce::Point<float> centre, float radius, float angle, KnobStyle, juce::Colour face, juce::Colour mark, bool hover);
void paintLamp (juce::Graphics&, juce::Rectangle<float>, LampStyle, juce::Colour, bool on, bool hover);
} // namespace style
