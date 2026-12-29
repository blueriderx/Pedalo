#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "engine/Block.h"

// What the built-in blocks look like: painted pedals, amps and cabinets. Everything is drawn here; there are no pictures
// and no maker's names or marks. Blocks that load a file or a plug-in keep the plain card.

namespace style
{
enum class KnobStyle { flat, fluted, skirted, pointer, capped };
enum class LampStyle { flat, stomp, jewel };

struct Skin
{
    enum class Material { enamel, brushed, tolex, tweed };
    enum class Motif { none, press, tread, rings, facets, stripes, band, swirl, waves, pulse, echoes, plate };

    Material material = Material::enamel;
    Motif motif = Motif::none;
    juce::Colour body, ink;        // the case, and what is written on it
    juce::Colour panel, panelInk;  // the plate that the knobs are on; the same as the case for pedals
    juce::Colour knob, mark, lamp; // the knob, the line on it, and the light
    KnobStyle knobStyle = KnobStyle::fluted;
    LampStyle lampStyle = LampStyle::stomp;
    juce::Colour grille;           // cabinets only
    int speakerRows = 0, speakersPerRow = 0;
    float speakerSize = 1;         // against the room there is

    juce::Colour faint() const { return ink.interpolatedWith (body, 0.08f); } // smaller print
    bool hasPanel() const { return panel != body; }
};

/** The look of a block with its present model, or nullptr for a plain card. */
const Skin* skinFor (const Block&);

/** The case with everything that doesn't change while playing. The areas are in the card's coordinates. */
juce::Image paintFace (const Skin&, juce::Rectangle<int> card, juce::Rectangle<int> motifArea, juce::Rectangle<int> panelArea, juce::Rectangle<int> grilleArea, float scale);

void paintKnob (juce::Graphics&, juce::Point<float> centre, float radius, float angle, KnobStyle, juce::Colour face, juce::Colour mark, bool hover);
void paintLamp (juce::Graphics&, juce::Rectangle<float>, LampStyle, juce::Colour, bool on, bool hover);
} // namespace style
