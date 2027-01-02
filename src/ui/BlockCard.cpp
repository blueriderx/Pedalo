#include "BlockCard.h"

using namespace style;

namespace
{
constexpr int knobRow = 100, smallestKnobRow = 64;

/** The fixed heights a card is made of. heightFor() adds them up, resized() hands them out. */
struct Parts
{
    int file = 0, detail = 0, curve = 0, columns = 0, rows = 0, toggles = 0;
};

Parts partsOf (const Block& b)
{
    const auto compact = b.lane != Lane::main;
    int knobs = 0, toggles = 0;
    for (auto& p : b.params)
        if (p->id != "model" && ! (b.type == BlockType::gate && p->id == "auto"))
            ++(p->toggle ? toggles : knobs);

    if (auto* p = dynamic_cast<const PluginBlock*> (&b))
        knobs += (int) p->shown.size();

    Parts s;
    switch (b.type)
    {
        case BlockType::gate:   s.file = 40; s.detail = 48; break; // the "file row" is the Auto button; lamp and two lines
        case BlockType::nam:    s.file = 40; s.detail = compact ? 48 : 80; break;
        case BlockType::eq:     s.curve = compact ? 90 : 110; break;
        case BlockType::amp:    s.file = 40; s.detail = 48; break;
        case BlockType::cabinet:
        case BlockType::ir:     s.file = 40; s.detail = compact ? 0 : 32; s.curve = compact ? 64 : 110; break; // in a lane the text is beside the curve
        case BlockType::plugin: s.file = 40; s.detail = 48; break; // the "file row" is the editor button
        case BlockType::mix:    s.detail = 32; break;
        case BlockType::compressor: case BlockType::wah: case BlockType::fuzz: case BlockType::overdrive: case BlockType::distortion:
        case BlockType::sustainer: case BlockType::phaser: case BlockType::chorus: case BlockType::tremolo: case BlockType::delay:
        case BlockType::studioCompressor: case BlockType::highGain: case BlockType::flanger: case BlockType::digitalDelay:
        case BlockType::trebleBoost: case BlockType::transparentDrive: case BlockType::goldDrive: case BlockType::bluesDrive: case BlockType::orangeDistortion:
        case BlockType::opAmpFuzz: case BlockType::cleanBoost: case BlockType::graphicEq: case BlockType::acoustic: case BlockType::vibrato:
        case BlockType::octaver: case BlockType::pitch: case BlockType::volume: case BlockType::noiseReducer:
        case BlockType::reverb: s.detail = 48; break;
    }
    if (compact) // everything in one row, a toggle takes a column
    {
        s.columns = knobs + (toggles > 0 ? 1 : 0);
        s.rows = s.columns > 0 ? 1 : 0;
    }
    else
    {
        s.columns = b.type == BlockType::gate ? 1 : b.type == BlockType::amp || b.type == BlockType::cabinet ? 4 : knobs == 4 ? 2 : juce::jmin (3, knobs);
        s.rows = s.columns > 0 ? (knobs + s.columns - 1) / s.columns : 0;
        s.toggles = toggles > 0 ? 36 : 0;
    }
    return s;
}
} // namespace

BlockCard::BlockCard (Session& s, BlockPtr b, Listener& l, bool asPanel)
    : block (std::move (b)), session (s), listener (l), colour (colourFor (block->type)), flat (asPanel)
{
    const auto uid = block->uid;

    power.onClick = [this, uid] { session.setBypassed (uid, ! block->bypassed); };
    addAndMakeVisible (power);

    removeButton.setTitle (tr (u8"블록 삭제", u8"Remove block"));
    removeButton.setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
    // What should become of the two lanes is the user's call.
    removeButton.onClick = [this, uid] { if (block->type == BlockType::mix) showMenu(); else session.remove (uid); };
    addAndMakeVisible (removeButton);
    if (flat)
    {
        power.setSwitch (colour);
        more.setButtonText (juce::String (u8"⋯"));
        more.setTitle (tr (u8"블록 메뉴: 이동, 갈래, 삭제", u8"Block menu: move, lane, remove"));
        more.setTooltip (more.getTitle());
        more.onClick = [this] { showMenu(); };
        addAndMakeVisible (more);
    }

    if (isFileBlock())
    {
        previous.setTitle (tr (u8"이전 파일", u8"Previous file"));
        next.setTitle (tr (u8"다음 파일", u8"Next file"));
        previous.onClick = [this, uid] { session.stepFile (uid, -1); };
        next.onClick = [this, uid] { session.stepFile (uid, 1); };
        addAndMakeVisible (previous);
        addAndMakeVisible (next);
        main.onClick = [this] { listener.canBrowseTones() ? showFiles() : chooseFile(); };
        addAndMakeVisible (main);
    }
    else if (auto* p = dynamic_cast<PluginBlock*> (block.get()))
    {
        main.setButtonText (tr (u8"편집 창 열기", u8"Open editor"));
        main.setEnabled (p->getInstance() != nullptr);
        main.onClick = [this, uid] { listener.openEditor (uid); };
        addAndMakeVisible (main);
        next.setButtonText (juce::String (u8"▼"));
        next.setTitle (tr (u8"다른 플러그인으로 바꾸기", u8"Change the plug-in"));
        next.setTooltip (next.getTitle());
        next.onClick = [this] { listener.choosePlugin (*this); };
        addAndMakeVisible (next);
    }

    else if (auto* gate = dynamic_cast<GateBlock*> (block.get()))
    {
        main.setButtonText (tr (u8"자동", u8"Auto"));
        main.setTooltip (tr (u8"연주를 쉬는 동안의 잡음을 재서 Threshold를 계속 맞춥니다. 직접 맞추려면 끄세요", u8"Measures the noise whenever you pause, and keeps the threshold just above it. Turn it off to set that yourself"));
        main.setColour (juce::TextButton::buttonOnColourId, accent);
        main.onClick = [this, gate] { gate->param ("auto")->set (gate->isAutomatic() ? 0.0f : 1.0f); refresh(); };
        addAndMakeVisible (main);
    }

    else if (isModelBlock())
    {
        previous.setTitle (tr (u8"이전 모델", u8"Previous model"));
        next.setTitle (tr (u8"다음 모델", u8"Next model"));
        const auto step = [this] (int by)
        {
            const auto count = block->param ("model")->choices.size();
            chooseModel ((juce::roundToInt (block->param ("model")->get()) + by + count) % count);
        };
        previous.onClick = [step] { step (-1); };
        next.onClick = [step] { step (1); };
        main.onClick = [this] { showModels(); };
        for (auto* c : { &previous, &next, &main })
            addAndMakeVisible (c);
    }

    for (auto& p : block->params)
    {
        if (p->id == "model" || (block->type == BlockType::gate && p->id == "auto")) // the button in the file row
            continue;
        if (p->toggle)
        {
            auto* t = toggles.add (new juce::TextButton (p->name));
            t->setComponentID (p->id);
            t->setClickingTogglesState (true);
            t->setToggleState (p->get() > 0.5f, juce::dontSendNotification);
            t->setColour (juce::TextButton::buttonOnColourId, colour);
            t->onClick = [this, t, param = p.get()] { param->set (t->getToggleState() ? 1.0f : 0.0f); repaint(); };
            addAndMakeVisible (t);
        }
        else
        {
            auto k = std::make_unique<Knob> (*p, colour);
            k->onChange = [this, param = p.get()] (float v)
            {
                param->set (v);
                if (hasCurve())
                    repaint (curveArea);
            };
            makeKnob (p->id, std::move (k));
        }
    }
    sync();
}

void BlockCard::makeKnob (const juce::String& id, std::unique_ptr<Knob> k)
{
    k->setComponentID (id);
    k->slider.onMenu = [this, id, knob = k.get()] { listener.showKnobMenu (*this, id, *knob); };
    addAndMakeVisible (*k);
    knobs.add (k.release());
}

void BlockCard::makePluginKnobs (PluginBlock& p)
{
    shownKnobs = p.shown;
    knobs.clear();
    seen.clear();
    for (auto& s : shownKnobs)
    {
        auto* parameter = p.parameter (s.id);
        const auto value = parameter != nullptr ? parameter->getValue() : 0.0f;
        auto k = std::make_unique<Knob> (s.name, 0.0f, 1.0f, parameter != nullptr ? parameter->getDefaultValue() : 0.0f, value, "", colour);
        const auto steps = parameter != nullptr ? parameter->getNumSteps() : 0;
        k->slider.setRange (0, 1, steps > 1 && steps <= 200 ? 1.0 / (steps - 1) : 0);
        k->slider.setTextValueSuffix ({});
        k->slider.setTooltip (s.name);
        // The plug-in knows what its values mean
        k->slider.textFromValueFunction = [&p, id = s.id] (double v) { auto* q = p.parameter (id); return q != nullptr ? (q->getText ((float) v, 24) + " " + q->getLabel()).trim() : juce::String ("-"); };
        k->slider.valueFromTextFunction = [&p, id = s.id] (const juce::String& t) { auto* q = p.parameter (id); return q != nullptr ? (double) q->getValueForText (t) : 0.0; };
        k->slider.setValue (value, juce::dontSendNotification);
        k->slider.updateText();
        k->setEnabled (parameter != nullptr);
        k->onChange = [&p, id = s.id] (float v) { p.turnKnob (id, v); };
        makeKnob (s.id, std::move (k));
    }
}

void BlockCard::refreshKnobs()
{
    auto* plugin = dynamic_cast<PluginBlock*> (block.get());
    if (plugin != nullptr && (knobs.isEmpty() || ++knobTicks % 5 != 0)) // some have thousands of parameters to look through
        return;
    for (auto* k : knobs)
    {
        const auto id = k->getComponentID();
        float now = 0;
        if (plugin != nullptr)
        {
            auto* p = plugin->parameter (id);
            if (p == nullptr)
                continue;
            now = p->getValue();
        }
        else
            now = block->param (id)->get();
        if (const auto it = seen.find (id); k->slider.isMouseButtonDown() || (it != seen.end() && juce::exactlyEqual (it->second, now)))
            continue;
        seen[id] = now;
        k->slider.setValue (now, juce::dontSendNotification);
        if (hasCurve())
            repaint (curveArea);
    }
    for (auto* t : toggles)
        if (const auto on = block->param (t->getComponentID())->get() > 0.5f; on != t->getToggleState())
        {
            t->setToggleState (on, juce::dontSendNotification);
            repaint();
        }
}

void BlockCard::sync()
{
    if (auto* p = dynamic_cast<PluginBlock*> (block.get()); p != nullptr && p->shown != shownKnobs)
        makePluginKnobs (*p);
    for (auto* k : knobs)
    {
        const auto it = block->knobMidi.find (k->getComponentID());
        k->setMapped (it != block->knobMidi.end() ? "MIDI: " + it->second.describe() : juce::String());
    }
    power.setToggleState (! block->bypassed && ! block->faulted, juce::dontSendNotification);
    if (isFileBlock())
    {
        previous.setEnabled (block->file != juce::File());
        next.setEnabled (block->file != juce::File());
        main.setButtonText (block->file == juce::File() ? juce::String (block->type == BlockType::nam ? tr (u8"NAM 파일 열기…", u8"Open NAM file…") : tr (u8"IR 파일 열기…", u8"Open IR file…"))
                                                        : block->file.getFileNameWithoutExtension());
        main.setTooltip (block->file.getFullPathName());
    }
    else if (isModelBlock())
        main.setButtonText (block->param ("model")->choices[juce::roundToInt (block->param ("model")->get())]);
    if (flat) // the colours of the window, not of a case
    {
        for (auto* t : toggles)
        {
            t->setColour (juce::TextButton::buttonOnColourId, colour);
            t->setColour (juce::TextButton::textColourOnId, background);
        }
        resized();
        repaint();
        return;
    }
    const auto& s = skin();
    power.setSkin (s);
    for (auto* k : knobs)
        k->setSkin (s);
    for (auto* t : toggles)
    {
        t->setColour (juce::TextButton::buttonOnColourId, s.panelInk);
        t->setColour (juce::TextButton::textColourOnId, s.panel);
    }
    removeButton.setColour (juce::TextButton::textColourOffId, s.ink);
    showGear();
    resized();
    repaint();
}

juce::Rectangle<int> BlockCard::panelArea() const
{
    juce::Rectangle<int> area;
    for (auto* k : knobs)
        area = area.getUnion (k->getBounds());
    if (! area.isEmpty())
        for (auto* t : toggles)
            area = area.getUnion (t->getBounds().expanded (3));
    return area.isEmpty() ? area : area.expanded (3, 2).getIntersection (getLocalBounds().reduced (4));
}

/** Takes the picture for the present model and lane, or goes back to a painted card. */
void BlockCard::showGear()
{
    gear = gearFor (*block);
    for (auto* k : knobs)
        k->setGear (gear);
    if (gear == nullptr)
        power.setGear (nullptr);
    for (auto* b : { &previous, &next, &main })
        if (gear != nullptr)
        {
            b->getProperties().set ("ghost", true);
            b->getProperties().set ("label", (juce::int64) gear->label.getARGB());
        }
        else
            b->getProperties().remove ("ghost");
    if (gear != nullptr)
        removeButton.setColour (juce::TextButton::textColourOffId, text);
    else
        for (auto* t : toggles)
            t->getProperties().remove ("toggle");
    removeButton.setColour (juce::TextButton::buttonColourId, gear != nullptr ? background.withAlpha (0.8f) : juce::Colours::transparentBlack);
    showRemoveButton();
}

/** On a picture it only appears under the mouse. A finger can't point, so touch screens always have it. */
void BlockCard::showRemoveButton()
{
   #if JUCE_IOS || JUCE_ANDROID
    const auto shown = true;
   #else
    const auto shown = gear == nullptr || isMouseOver (true) || removeButton.hasKeyboardFocus (true) || juce::Desktop::getInstance().getMainMouseSource().isTouch();
   #endif
    removeButton.setAlpha (shown ? 1.0f : 0.0f);
}

juce::Image BlockCard::face (float scale) const
{
    if (gear != nullptr)
    {
        juce::Image image (juce::Image::ARGB, juce::jmax (1, juce::roundToInt ((float) getWidth() * scale)), juce::jmax (1, juce::roundToInt ((float) getHeight() * scale)), true, juce::SoftwareImageType());
        juce::Graphics g (image);
        g.drawImageAt (gearFace (*gear, scale * gearScale), juce::roundToInt (gearOrigin.x * scale), juce::roundToInt (gearOrigin.y * scale));
        return image;
    }
    const auto grille = isCabinet (block->type) ? curveArea : juce::Rectangle<int>();
    return paintFace (skin(), getLocalBounds(), detailArea, panelArea(), grille, scale);
}

int BlockCard::heightFor (const Block& b)
{
    // Margins, header and the gap below it; the footswitch label goes underneath
    if (const auto* gear = gearFor (b))
        return gear->height + (b.midi ? 16 : 0);
    const auto frame = 56 + (b.midi ? 16 : 0);
    if (b.type == BlockType::mix)
        return frame + 32 + 3 * knobRow + 36;
    const auto s = partsOf (b);
    if (b.lane != Lane::main)
        return frame + s.file + juce::jmax (s.detail, s.curve) + (s.rows > 0 ? 6 + knobRow : 0);
    return frame + s.file + s.detail + s.curve + (s.detail > 0 && s.curve > 0 ? 6 : 0) + (s.rows > 0 ? 8 + s.rows * knobRow : 0) + s.toggles;
}

int BlockCard::widthFor (const Block& b)
{
    if (const auto* gear = gearFor (b))
        return gear->width;
    if (b.lane != Lane::main) // everything in one row, at least 74 px for each knob
        switch (b.type)
        {
            case BlockType::gate:       return 184;
            case BlockType::nam:        return 252;
            case BlockType::eq:         return 452;
            case BlockType::ir:         return 300;
            case BlockType::plugin:     return juce::jmax (200, 20 + 78 * partsOf (b).columns);
            case BlockType::mix:        return 196;
            case BlockType::amp:        return 540;
            case BlockType::cabinet:    return 340;
            case BlockType::compressor: return 210;
            case BlockType::wah:        return 250;
            case BlockType::fuzz:       return 200;
            case BlockType::overdrive:  return 250;
            case BlockType::distortion: return 250;
            case BlockType::sustainer:  return 250;
            case BlockType::phaser:     return 250;
            case BlockType::chorus:     return 250;
            case BlockType::tremolo:    return 320;
            case BlockType::delay:      return 320;
            case BlockType::reverb:     return 320;
            case BlockType::studioCompressor: return 470;
            case BlockType::highGain:   return 470;
            case BlockType::flanger:    return 320;
            case BlockType::digitalDelay: return 470;
            case BlockType::trebleBoost: case BlockType::transparentDrive: case BlockType::goldDrive: case BlockType::bluesDrive: case BlockType::orangeDistortion:
            case BlockType::opAmpFuzz: case BlockType::cleanBoost: case BlockType::graphicEq: case BlockType::acoustic: case BlockType::vibrato:
            case BlockType::octaver: case BlockType::pitch: case BlockType::volume: case BlockType::noiseReducer: return 20 + 78 * partsOf (b).columns;
        }
    switch (b.type)
    {
        case BlockType::gate:       return 152;
        case BlockType::nam:        return 250;
        case BlockType::eq:         return 268;
        case BlockType::ir:         return 268;
        case BlockType::plugin:     return partsOf (b).columns > 2 ? 254 : 200;
        case BlockType::mix:        return 196;
        default:                    return 200; // the others are pictures, which know their width
    }
}

juce::String BlockCard::basis (BlockType type, int model)
{
    // In the order of the models in Amps.cpp
    if (type == BlockType::amp)
        return juce::StringArray { "Fender Twin Reverb", "Fender Bassman 5F6-A", "Marshall JCM800 2203", "Fender Deluxe Reverb", "Marshall 1959 Super Lead", "Vox AC30", "Soldano SLO-100" }[model];
    if (type == BlockType::cabinet)
        return juce::StringArray { "Jensen C12N", "Celestion Blue", "Celestion G12M", "Celestion Vintage 30", "", "", "", "", "Mesa" }[model];
    switch (type)
    {
        case BlockType::compressor: return "MXR Dyna Comp";
        case BlockType::wah:        return "Cry Baby";
        case BlockType::overdrive:  return "Ibanez TS808";
        case BlockType::distortion: return "ProCo RAT";
        case BlockType::sustainer:  return "EHX Big Muff Pi";
        case BlockType::fuzz:       return "Fuzz Face";
        case BlockType::phaser:     return "MXR Phase 90";
        case BlockType::chorus:     return "Boss CE-2";
        case BlockType::delay:      return "Boss DM-2";
        case BlockType::trebleBoost:      return "Dallas Rangemaster";
        case BlockType::transparentDrive: return "Paul Cochrane Timmy";
        case BlockType::goldDrive:        return "Klon Centaur";
        case BlockType::bluesDrive:       return "Boss BD-2";
        case BlockType::orangeDistortion: return "Boss DS-1";
        case BlockType::opAmpFuzz:        return "EHX Big Muff Pi (IC)";
        default:                    return {}; // no particular product
    }
}

juce::String BlockCard::getTooltip()
{
    juce::StringArray lines;
    if (gear != nullptr || detailArea.getHeight() < 16) // otherwise it is on the case
        lines.add (details());
    auto* m = block->param ("model");
    const auto model = m != nullptr ? juce::roundToInt (m->get()) : 0;
    if (const auto name = basis (block->type, model); name.isNotEmpty())
        lines.add ((block->type != BlockType::cabinet ? tr (u8"%1의 회로를 바탕으로 만들었습니다", u8"Modelled on the circuit of the %1")
                    : model < 4 ? tr (u8"%1 스피커의 자료를 참고해 그린 응답입니다. 실측은 아닙니다", u8"A response drawn after the data sheet of the %1 speaker, not measured")
                                : tr (u8"Guitarix의 임펄스 응답입니다. 원본에 %1라고 적혀 있습니다", u8"An impulse response from Guitarix, which calls it %1")).replace ("%1", name));
    lines.removeEmptyStrings();
    return lines.joinIntoString ("\n");
}

juce::String BlockCard::title() const { return block->displayName(); }

juce::String BlockCard::details() const
{
    if (block->loading)
        return tr (u8"불러오는 중…", u8"Loading…");
    if (block->error.isNotEmpty())
        return block->error;

    juce::StringArray lines;
    if (auto* gate = dynamic_cast<GateBlock*> (block.get()))
    {
        if (gate->isAutomatic()) // otherwise the card says whether it is open
            lines.add (gate->knowsNoise() ? tr (u8"자동 ", u8"Auto ") + juce::String (gate->param ("threshold")->get(), 1) + " dB" : tr (u8"잡음을 재는 중", u8"Measuring noise"));
    }
    else if (auto* reducer = dynamic_cast<NoiseReducerBlock*> (block.get()))
    {
        const auto knows = reducer->knowsNoise.load();
        lines.add (knows ? tr (u8"잡음 ", u8"Noise ") + juce::String (juce::roundToInt (reducer->noiseDb.load())) + " dB" : tr (u8"2초쯤 연주를 쉬세요", u8"Stop playing for 2 s"));
        lines.add (knows ? juce::String (juce::jmin (0, juce::roundToInt (reducer->gainDb.load()))) + " dB" : tr (u8"잡음을 재는 중", u8"Measuring noise"));
    }
    else if (auto* n = dynamic_cast<NamBlock*> (block.get()))
    {
        if (auto* m = n->getModel())
        {
            const auto& i = m->info();
            for (auto& s : { i.name, i.gear, i.tone })
                if (! s.empty())
                    lines.add (juce::String::fromUTF8 (s.c_str()));
            lines.add (juce::String::fromUTF8 (i.architecture.c_str()) + juce::String (u8" · ") + juce::String (i.sampleRate / 1000.0, 1) + " kHz" + (m->isLight() ? juce::String (u8" · ") + "LIGHT" : juce::String()));
            if (i.hasLoudness)
                lines.add ("Loudness " + juce::String (i.loudness, 1) + " dB");
            if (m->latencySamples() > 0)
                lines.add (tr (u8"리샘플링 중 (+", u8"Resampling (+") + juce::String (m->latencySamples()) + " samples)");
        }
        else
            lines.add (tr (u8".nam 파일을 끌어다 놓아도 됩니다", u8"You can also drop a .nam file here"));
    }
    else if (auto* ir = dynamic_cast<IrBlock*> (block.get()))
    {
        if (ir->hasImpulse())
            lines.add (juce::String (ir->isStereo() ? "Stereo" : "Mono") + juce::String (u8" · ") + juce::String (ir->fileSampleRate() / 1000.0, 1) + juce::String (u8" kHz · ")
                       + juce::String (juce::roundToInt (ir->lengthMs())) + " ms" + (ir->wasTruncated() ? tr (u8" (잘림)", u8" (cut)") : juce::String()));
        else
            lines.add (tr (u8"WAV·AIFF·FLAC을 끌어다 놓아도 됩니다", u8"You can also drop a WAV, AIFF or FLAC file here"));
    }
    else if (auto* p = dynamic_cast<PluginBlock*> (block.get()))
    {
        lines.add (p->description.manufacturerName);
        lines.add (p->description.pluginFormatName + " " + p->description.version);
        if (p->latencySamples() > 0)
            lines.add (tr (u8"지연 ", u8"Latency ") + juce::String (p->latencySamples()) + " samples");
    }
    else if (auto* m = dynamic_cast<MixBlock*> (block.get()))
    {
        if (m->bypassed)
            return tr (u8"꺼짐: A만 들립니다", u8"Off: only A is heard");
        for (int lane = 0; lane < 2; ++lane)
            if (m->delayOf (lane) > 0)
                lines.add (tr (u8"%1을 %2 samples 늦춰 맞춤", u8"%1 held back %2 samples to line up").replace ("%1", lane == 0 ? "A" : "B").replace ("%2", juce::String (m->delayOf (lane))));
    }
    else if (auto* c = dynamic_cast<CompressorBlock*> (block.get()))
    {
        // Nothing is processed while it is off, so the last reading would be stale
        const auto gain = c->bypassed ? 0 : juce::roundToInt (c->gainDb.load());
        lines.add (tr (u8"OTA 피드백 컴프레서", u8"OTA feedback compressor"));
        lines.add (tr (u8"게인 ", u8"Gain ") + (gain > 0 ? "+" : "") + juce::String (gain) + " dB");
    }
    else if (auto* d = dynamic_cast<DelayBlock*> (block.get()))
    {
        lines.add (tr (u8"아날로그 방식 에코", u8"Analog-style echo"));
        lines.add (juce::String (juce::roundToInt (d->currentMs())) + " ms");
    }
    else if (auto* sc = dynamic_cast<StudioCompressorBlock*> (block.get()))
    {
        const auto gain = sc->bypassed ? 0 : juce::roundToInt (sc->gainDb.load());
        lines.add (tr (u8"스튜디오 컴프레서", u8"Studio compressor"));
        lines.add (tr (u8"게인 ", u8"Gain ") + juce::String (gain) + " dB");
    }
    else if (auto* dd = dynamic_cast<DigitalDelayBlock*> (block.get()))
    {
        lines.add (tr (u8"맑은 에코, 최대 2초", u8"Clean echo, up to 2 s"));
        lines.add (juce::String (juce::roundToInt (dd->currentMs())) + " ms");
    }
    else
        switch (block->type)
        {
            case BlockType::highGain:   lines.add (tr (u8"클리핑 3단과 3밴드 EQ", u8"Three clipping stages, three-band EQ")); lines.add (tr (u8"Tight는 앞단의 저음을 뺌", u8"Tight cuts the lows in front")); break;
            case BlockType::flanger:    lines.add (tr (u8"0.5~10 ms를 오가는 BBD", u8"Bucket brigade, 0.5 to 10 ms")); lines.add (tr (u8"Manual은 멈춘 자리", u8"Manual: where it stands still")); break;
            case BlockType::wah:        lines.add (tr (u8"인덕터 밴드패스", u8"Inductor band-pass")); lines.add (tr (u8"Auto는 치는 세기를 따라감", u8"Auto follows how hard you play")); break;
            case BlockType::fuzz:       lines.add (tr (u8"실리콘 트랜지스터 2개", u8"Two silicon transistors")); break;
            case BlockType::overdrive:  lines.add (tr (u8"OP앰프 피드백의 다이오드", u8"Diodes in the op-amp's feedback")); lines.add (tr (u8"소프트 클리핑", u8"Soft clipping")); break;
            case BlockType::distortion: lines.add (tr (u8"LM308 OP앰프, 접지 다이오드", u8"LM308 op-amp, diodes to ground")); lines.add (tr (u8"하드 클리핑", u8"Hard clipping")); break;
            case BlockType::sustainer:  lines.add (tr (u8"트랜지스터 4개", u8"Four transistors")); lines.add (tr (u8"클리핑 2단", u8"Two clipping stages")); break;
            case BlockType::phaser:     lines.add (tr (u8"올패스 4단", u8"Four all-pass stages")); break;
            case BlockType::chorus:     lines.add (tr (u8"1024단 BBD", u8"1024-stage bucket brigade")); break;
            case BlockType::tremolo:    lines.add (tr (u8"음량 변조", u8"Volume modulation")); break;
            case BlockType::amp:
                switch (juce::roundToInt (block->param ("model")->get()))
                {
                    case 0:  lines.add (tr (u8"60년대 미국식 콤보, 6L6 4개", u8"Sixties American combo, four 6L6")); break;
                    case 1:  lines.add (tr (u8"50년대 트위드, 6L6 2개", u8"Fifties tweed, two 6L6")); break;
                    case 2:  lines.add (tr (u8"80년대 영국식 헤드, 6550 4개", u8"Eighties British head, four 6550")); break;
                    case 3:  lines.add (tr (u8"60년대 미국식 소형 콤보, 6V6 2개", u8"Small sixties American combo, two 6V6")); break;
                    case 4:  lines.add (tr (u8"60년대 영국식 헤드, EL34 4개", u8"Sixties British head, four EL34")); break;
                    case 5:  lines.add (tr (u8"60년대 영국식 콤보, EL84 4개", u8"Sixties British combo, four EL84")); break;
                    default: lines.add (tr (u8"하이게인 헤드, 증폭 4단, 6L6 4개", u8"High-gain head, four stages, four 6L6")); break;
                }
                lines.add (tr (u8"뒤에 캐비닛이 필요합니다", u8"Needs a cabinet behind it"));
                break;
            case BlockType::cabinet:    lines.add (static_cast<CabinetBlock&> (*block).isDrawn() ? tr (u8"계산해 만든 응답, 지연 없음", u8"Computed response, no latency")
                                                                                                    : tr (u8"Guitarix 프로젝트의 IR, 지연 없음", u8"IR from the Guitarix project, no latency")); break;
            case BlockType::reverb:     lines.add (tr (u8"플레이트 (Dattorro 알고리즘)", u8"Plate, Dattorro algorithm")); break;
            case BlockType::trebleBoost:      lines.add (tr (u8"게르마늄 트랜지스터 1개", u8"One germanium transistor")); lines.add (tr (u8"고음을 골라 밀어 줌", u8"Pushes the treble")); break;
            case BlockType::transparentDrive: lines.add (tr (u8"OP앰프 피드백의 다이오드", u8"Diodes in the op-amp's feedback")); lines.add (tr (u8"Bass는 클리핑 앞에서 뺌", u8"Bass is cut before the clipping")); break;
            case BlockType::goldDrive:        lines.add (tr (u8"맑은 소리와 클리핑을 섞음", u8"Clean sound mixed with the clipping")); lines.add (tr (u8"게르마늄 다이오드", u8"Germanium diodes")); break;
            case BlockType::bluesDrive:       lines.add (tr (u8"증폭 2단", u8"Two gain stages")); lines.add (tr (u8"치는 세기를 따라감", u8"Follows how hard you play")); break;
            case BlockType::orangeDistortion: lines.add (tr (u8"트랜지스터와 OP앰프", u8"Transistor into op-amp")); lines.add (tr (u8"하드 클리핑", u8"Hard clipping")); break;
            case BlockType::opAmpFuzz:        lines.add (tr (u8"OP앰프 클리핑", u8"Op-amp clipping")); lines.add (tr (u8"중음이 빠지는 Tone", u8"Tone scoops the middle")); break;
            case BlockType::cleanBoost:       lines.add (tr (u8"찌그러짐 없이 최대 24 dB", u8"Up to 24 dB, without distortion")); break;
            case BlockType::graphicEq:        lines.add (tr (u8"7밴드, 밴드마다 ±12 dB", u8"Seven bands, ±12 dB each")); break;
            case BlockType::acoustic:         lines.add (tr (u8"통기타의 울림을 흉내 냄", u8"Imitates a wooden body")); break;
            case BlockType::vibrato:          lines.add (tr (u8"음높이를 흔듦", u8"Moves the pitch up and down")); break;
            case BlockType::octaver:          lines.add (tr (u8"한 옥타브 아래와 위", u8"An octave below and above")); lines.add (tr (u8"코드도 됨", u8"Works with chords")); break;
            case BlockType::pitch:            lines.add (tr (u8"페달을 밟은 만큼 음높이가 변함", u8"Bends the pitch as far as the pedal")); lines.add (tr (u8"노브를 우클릭해 익스프레션 페달 지정", u8"Right-click the knob to assign a pedal")); break;
            case BlockType::volume:           lines.add (tr (u8"연주 음량", u8"Playing volume")); lines.add (tr (u8"노브를 우클릭해 익스프레션 페달 지정", u8"Right-click the knob to assign a pedal")); break;
            case BlockType::gate: case BlockType::nam: case BlockType::eq: case BlockType::ir: case BlockType::plugin: case BlockType::mix:
            case BlockType::compressor: case BlockType::delay: case BlockType::studioCompressor: case BlockType::digitalDelay: case BlockType::noiseReducer: break; // above
        }
    return lines.joinIntoString ("\n");
}

/** The pictures have the names on them. What is left to say goes over them, when there is something. */
juce::String BlockCard::gearText() const
{
    if (block->type == BlockType::ir)
        return juce::StringArray::fromLines (details())[0];
    if (block->loading || block->error.isNotEmpty())
        return juce::StringArray::fromLines (details())[0];
    if (hasReading())
        return juce::StringArray::fromLines (details())[1];
    return {};
}

void BlockCard::refresh()
{
    refreshKnobs();
    if (gear != nullptr)
        showRemoveButton();
    if (auto* gate = dynamic_cast<GateBlock*> (block.get()))
    {
        if (const auto now = gate->open.load(); now != gateOpen)
        {
            gateOpen = now;
            repaint (detailArea);
        }
        main.setToggleState (gate->isAutomatic(), juce::dontSendNotification);
        for (auto* k : knobs)
            if (k->getComponentID() == "threshold")
                k->setEnabled (! gate->isAutomatic());
    }
    if (block->type == BlockType::gate || hasReading()) // its threshold; gain reduction; time, which follows the tempo
        if (auto now = details(); now != shownLive)
        {
            shownLive = std::move (now);
            repaint (detailArea);
        }
}

void BlockCard::paint (juce::Graphics& g)
{
    if (flat)
        return paintPanel (g);
    const auto active = ! block->bypassed && ! block->faulted;
    const auto& s = skin();
    // Kept as a picture: lamps and readings repaint a few times a second, and knobs whenever they turn
    if (const auto scale = juce::jlimit (0.5f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        faceImage.isNull() || faceSkin != &s || std::abs (faceScale - scale) > 0.001f)
    {
        faceImage = face (scale);
        faceSkin = &s;
        faceScale = scale;
    }
    g.drawImage (faceImage, getLocalBounds().toFloat());

    if (gear != nullptr)
        return paintGear (g);

    g.setColour (s.ink);
    g.setFont (font (16.0f, true));
    g.drawFittedText (title(), 42, 10, getWidth() - 76, 28, juce::Justification::centredLeft, 1, 0.8f);

    if (block->midi)
    {
        g.setColour (s.faint());
        g.setFont (font (12.5f));
        g.drawText (block->midi.describe(), getLocalBounds().reduced (10, 6).removeFromBottom (18), juce::Justification::centred);
    }

    if (auto* gate = dynamic_cast<GateBlock*> (block.get()); gate != nullptr)
    {
        auto area = detailArea.toFloat();
        const auto lamp = area.removeFromTop (16).withSizeKeepingCentre (10, 10);
        g.setColour (gateOpen && active ? good : background);
        g.fillEllipse (lamp);
        g.setColour (s.faint());
        g.setFont (font (12.5f));
        const auto lines = juce::StringArray::fromLines (details());
        for (auto& line : lines.isEmpty() ? juce::StringArray (gateOpen ? "OPEN" : "CLOSED") : lines)
            g.drawFittedText (line, area.removeFromTop (16).toNearestInt(), juce::Justification::centred, 1, 0.8f);
        return;
    }

    if (hasCurve())
        paintCurve (g, curveArea.toFloat());

    g.setColour (block->error.isNotEmpty() ? s.hasScreen() ? danger : s.ink : s.detailInk());
    g.setFont (font (13.0f));
    const auto maxLines = juce::jmax (1, detailArea.getHeight() / 16);
    auto lines = juce::StringArray::fromLines (details());
    if (lines.size() > 1 && lines.size() > maxLines) // a line break is always drawn, room or no room
        lines.removeRange (maxLines, lines.size());
    g.drawFittedText (lines.joinIntoString ("\n"), detailArea, juce::Justification::topLeft, maxLines, 0.85f);
}

void BlockCard::paintGear (juce::Graphics& g)
{
    if (! block->bypassed && ! block->faulted)
        paintGearLight (g, onCard (gear->lamp), gear->lampRadius * gearScale, skin().lamp);
    if (hasCurve())
        paintCurve (g, curveArea.toFloat());
    if (! gear->screen.isEmpty())
    {
        auto lines = juce::StringArray::fromLines (details());
        auto* gate = dynamic_cast<GateBlock*> (block.get());
        const auto says = gate != nullptr && lines.isEmpty(); // nothing to tell but whether it is open
        if (says)
            lines.add (gateOpen ? "OPEN" : "CLOSED");
        auto area = detailArea.reduced (6, 2);
        const auto height = juce::jmin (16, juce::jmax (12, area.getHeight() / juce::jmax (1, lines.size())));
        lines.removeRange (juce::jmax (1, area.getHeight() / height), lines.size());
        area = area.withSizeKeepingCentre (area.getWidth(), lines.size() * height);
        g.setFont (font (says ? 15.0f : (float) height - 3, says));
        g.setColour (block->error.isNotEmpty() ? danger : says && gateOpen ? good : skin().hasScreen() ? skin().screen : says ? dim : text);
        for (auto& line : lines)
            g.drawFittedText (line, area.removeFromTop (height), gate != nullptr ? juce::Justification::centred : juce::Justification::centredLeft, 1, 0.7f);
    }
    else if (const auto line = gearText(); line.isNotEmpty())
    {
        g.setFont (font (12.5f));
        const auto wanted = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), line) + 16;
        const auto r = detailArea.withSizeKeepingCentre (juce::jmin (detailArea.getWidth(), wanted), detailArea.getHeight());
        g.setColour (juce::Colours::black.withAlpha (0.62f));
        g.fillRoundedRectangle (r.toFloat(), 4);
        g.setColour (block->error.isNotEmpty() ? danger : text);
        g.drawFittedText (line, r.reduced (5, 0), juce::Justification::centred, 1, 0.7f);
    }
    if (block->midi)
    {
        g.setColour (dim);
        g.setFont (font (12.5f));
        g.drawText (block->midi.describe(), getLocalBounds().removeFromBottom (16), juce::Justification::centred);
    }
}

void BlockCard::paintOverChildren (juce::Graphics& g)
{
    if (flat)
        return;
    const auto r = getLocalBounds().toFloat().reduced (1.0f);
    if (block->bypassed || block->faulted) // switched off: in the shade
    {
        g.setColour (background.withAlpha (0.45f));
        if (gear != nullptr)
            g.drawImage (faceImage, getLocalBounds().toFloat(), juce::RectanglePlacement::stretchToFit, true); // in its own shape
        else
            g.fillRoundedRectangle (r, 9.0f);
    }
    if (dragging)
    {
        g.setColour (colour);
        g.drawRoundedRectangle (r, 9.0f, 2.0f);
    }
}

void BlockCard::paintCurve (juce::Graphics& g, juce::Rectangle<float> r) const
{
    if (r.getHeight() < 20) // no room in a low window
        return;
    // A cabinet has its grille there, darkened a little for the curve
    if (gear == nullptr)
    {
        g.setColour (isCabinet (block->type) ? background.withAlpha (0.35f) : background);
        g.fillRoundedRectangle (r, 5.0f);
    }
    r.reduce (4, 4);

    const auto xFor = [&r] (double f) { return r.getX() + r.getWidth() * (float) (std::log (f / 20.0) / std::log (1000.0)); };
    g.setFont (font (10.5f));
    for (auto [freq, label] : { std::pair { 100.0, "100" }, { 1000.0, "1k" }, { 10000.0, "10k" } })
    {
        g.setColour (isCabinet (block->type) ? text.withAlpha (0.18f) : raised);
        g.drawVerticalLine ((int) xFor (freq), r.getY(), r.getBottom());
        const auto labelY = gear != nullptr ? r.getY() + 1 : r.getBottom() - 14; // at the top of a grille the curve leaves room
        if (gear != nullptr) // readable on any cloth
        {
            g.setColour (juce::Colours::black.withAlpha (0.6f));
            g.fillRoundedRectangle (xFor (freq) + 1, labelY, 24, 14, 3);
        }
        g.setColour (isCabinet (block->type) ? text : dim);
        g.drawText (label, (int) xFor (freq) + 3, (int) labelY + 1, 30, 13, juce::Justification::left);
    }

    auto* eq = dynamic_cast<EqBlock*> (block.get());
    auto* ir = dynamic_cast<IrBlock*> (block.get());
    auto* cabinet = dynamic_cast<CabinetBlock*> (block.get());
    if (ir != nullptr && ! ir->hasImpulse())
        return;

    const auto range = eq != nullptr ? 20.0f : 36.0f;
    std::vector<float> dB;
    for (int i = 0; i <= 120; ++i)
    {
        const auto f = 20.0 * std::pow (1000.0, i / 120.0);
        dB.push_back (juce::Decibels::gainToDecibels (eq != nullptr ? eq->magnitudeAt (f) : cabinet != nullptr ? cabinet->magnitudeAt (f) : ir->magnitudeAt (f), -100.0f));
    }
    // An EQ is read against 0 dB; a cabinet against its own loudest point.
    const auto top = eq != nullptr ? range : *std::max_element (dB.begin(), dB.end()) + 3.0f;
    const auto bottom = eq != nullptr ? -range : top - range;

    if (eq != nullptr)
    {
        g.setColour (outline);
        g.drawHorizontalLine ((int) r.getCentreY(), r.getX(), r.getRight());
    }

    juce::Path p;
    for (size_t i = 0; i < dB.size(); ++i)
    {
        const auto x = r.getX() + r.getWidth() * (float) i / (float) (dB.size() - 1);
        const auto y = juce::jmap (juce::jlimit (bottom, top, dB[i]), bottom, top, r.getBottom(), r.getY());
        i == 0 ? p.startNewSubPath (x, y) : p.lineTo (x, y);
    }
    if (gear != nullptr)
    {
        g.setColour (juce::Colours::black.withAlpha (0.65f));
        g.strokePath (p, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    g.setColour (block->bypassed ? dim : colour);
    g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved));
}

void BlockCard::resized()
{
    faceImage = {};
    if (flat)
        return layoutPanel();
    if (gear != nullptr)
        return layoutGear();
    auto r = getLocalBounds().reduced (10);
    if (block->midi)
        r.removeFromBottom (16);
    auto header = r.removeFromTop (28);
    power.setBounds (header.removeFromLeft (28));
    removeButton.setBounds (header.removeFromRight (26).reduced (1));
    r.removeFromTop (8);

    if (isFileBlock() || isModelBlock())
    {
        auto row = r.removeFromTop (32);
        previous.setBounds (row.removeFromLeft (28));
        next.setBounds (row.removeFromRight (28));
        main.setBounds (row.reduced (4, 0));
        r.removeFromTop (8);
    }
    else if (main.isVisible())
    {
        auto row = r.removeFromTop (32);
        if (next.isVisible())
            next.setBounds (row.removeFromRight (32).withTrimmedLeft (4));
        main.setBounds (row);
        r.removeFromTop (8);
    }

    if (block->type == BlockType::mix)
    {
        layoutMixer (r);
        return;
    }
    // From the top, at fixed sizes. In a window too low for that, the knob rows give way first, then the text and the curve.
    const auto s = partsOf (*block);
    if (isCompact())
    {
        const auto need = juce::jmax (s.detail, s.curve);
        auto knobHeight = s.rows > 0 ? juce::jlimit (juce::jmin (72, r.getHeight()), knobRow, r.getHeight() - 6 - need) : 0; // smaller knobs can't be read
        if (s.rows > 0 && r.getHeight() - 6 - knobHeight < 24) // a strip too low for a line of text helps the knobs more
            knobHeight = juce::jmin (knobRow, r.getHeight());
        auto content = r.removeFromTop (juce::jlimit (0, need, r.getHeight() - (s.rows > 0 ? knobHeight + 6 : 0)));
        if (s.rows > 0)
        {
            r.removeFromTop (6);
            auto row = r.removeFromTop (knobHeight);
            const auto width = row.getWidth() / s.columns;
            for (auto* k : knobs)
                k->setBounds (row.removeFromLeft (width));
            for (auto* t : toggles)
                t->setBounds (row.withSizeKeepingCentre (juce::jmin (82, row.getWidth() - 2), 28));
        }
        curveArea = block->type == BlockType::eq ? content : isCabinet (block->type) ? content.removeFromRight (content.getWidth() * 3 / 5) : juce::Rectangle<int>();
        detailArea = block->type == BlockType::eq ? juce::Rectangle<int>() : content.withTrimmedRight (isCabinet (block->type) ? 6 : 0);
        return;
    }

    const auto need = s.detail + s.curve + (s.detail > 0 && s.curve > 0 ? 6 : 0);
    int knobHeight = 0;
    if (s.rows > 0)
    {
        const auto room = r.getHeight() - s.toggles - 8;
        knobHeight = juce::jlimit (juce::jlimit (0, smallestKnobRow, room / s.rows), knobRow, (room - need) / s.rows);
    }
    auto content = r.removeFromTop (juce::jlimit (0, need, r.getHeight() - s.toggles - (s.rows > 0 ? 8 + s.rows * knobHeight : 0)));
    if (isCabinet (block->type))
    {
        curveArea = content.removeFromBottom (juce::jmax (0, content.getHeight() - 38));
        content.removeFromBottom (6);
    }
    else if (block->type == BlockType::eq)
    {
        curveArea = content;
        content = {};
    }
    detailArea = content;

    if (s.rows > 0)
    {
        r.removeFromTop (8);
        const auto area = r.removeFromTop (s.rows * knobHeight);
        for (int i = 0; i < knobs.size(); ++i)
            knobs[i]->setBounds (area.getX() + (i % s.columns) * area.getWidth() / s.columns, area.getY() + (i / s.columns) * knobHeight, area.getWidth() / s.columns, knobHeight - 4);
    }
    if (! toggles.isEmpty())
    {
        r.removeFromTop (8);
        auto row = r.removeFromTop (28);
        for (auto* t : toggles)
            t->setBounds (row.removeFromLeft (104).withTrimmedRight (6));
    }
}

void BlockCard::layoutGear()
{
    const auto height = getHeight() - (block->midi ? 16 : 0);
    gearScale = juce::jlimit (0.1f, 1.0f, (float) height / (float) gear->height);
    gearOrigin = { ((float) getWidth() - (float) gear->width * gearScale) / 2, 0 };
    const auto around = [this] (juce::Point<float> centre, float w, float h) { return juce::Rectangle<float> (w, h).withCentre (onCard (centre)).toNearestInt().getIntersection (getLocalBounds()); };

    // The rotary part of a slider is what the text box leaves; its middle has to be on the shaft
    float spacing = 74;
    for (auto& [id, a] : gear->controls)
        for (auto& [other, b] : gear->controls)
            if (id != other && std::abs (a.y - b.y) < 1)
                spacing = juce::jmin (spacing, std::abs (a.x - b.x));
    for (auto* k : knobs)
    {
        const auto c = onCard (gear->controls.at (k->getComponentID()));
        const auto half = gear->knobRadius * gearScale + 5;
        k->setBounds (juce::Rectangle<float> (c.x - spacing * gearScale / 2, c.y - half, spacing * gearScale, half * 2 + 18).toNearestInt());
    }
    for (auto* t : toggles)
    {
        constexpr float radius = 14;
        t->getProperties().set ("toggle", radius * gearScale);
        t->setBounds (around (gear->controls.at (t->getComponentID()), 46 * gearScale, 56 * gearScale));
    }
    const auto r = gear->powerRadius * gearScale;
    power.setGear (gear, r);
    power.setBounds (gear->isPedal ? around (gear->power, r * 2, r * 2) : around (gear->power, r * 2.8f, r * 3.2f));
    removeButton.setBounds (juce::Rectangle<int> (24, 24).withPosition (getWidth() - 40, gear->isPedal ? 8 : gear->grille.isEmpty() ? 24 : 10));
    detailArea = onCard (gear->screen.isEmpty() ? gear->text : gear->screen);
    curveArea = gear->grille.isEmpty() ? juce::Rectangle<int>() : onCard (gear->grille);
    if (! gear->badge.isEmpty())
    {
        const auto plate = onCard (gear->badge);
        main.setBounds (plate);
        previous.setBounds (plate.withX (plate.getX() - 34).withWidth (28).withSizeKeepingCentre (28, 28));
        next.setBounds (plate.withX (plate.getRight() + 6).withWidth (28).withSizeKeepingCentre (28, 28));
    }
}

void BlockCard::layoutPanel()
{
    auto r = getLocalBounds().reduced (12, 6);
    const auto narrow = getWidth() < 560;
    auto header = r.removeFromTop (34);
    header.removeFromLeft (4);
    power.setBounds (header.removeFromLeft (46).withSizeKeepingCentre (42, 24));
    header.removeFromLeft (8);
    removeButton.setBounds (header.removeFromRight (30).withSizeKeepingCentre (28, 28));
    more.setBounds (header.removeFromRight (36).withSizeKeepingCentre (32, 28));
    if (main.isVisible())
    {
        auto row = narrow ? r.removeFromTop (34) : header.removeFromRight (juce::jmin (340, header.getWidth() / 2));
        row = row.withSizeKeepingCentre (row.getWidth(), 30);
        row.removeFromRight (narrow ? 0 : 10);
        if (next.isVisible())
            next.setBounds (row.removeFromRight (34).withTrimmedLeft (4));
        if (previous.isVisible())
            previous.setBounds (row.removeFromLeft (34).withTrimmedRight (4));
        main.setBounds (row);
    }
    titleArea = header;
    r.removeFromTop (narrow ? 2 : 6);

    // The curve at the right, where there is room beside the knobs
    const auto columnsOf = [] (int width, int least) { return juce::jmax (1, width / least); };
    const auto count = juce::jmax (1, knobs.size() + (toggles.isEmpty() ? 0 : 1));
    curveArea = {};
    if (hasCurve() && r.getWidth() > count * 78 + 200)
        curveArea = r.removeFromRight (juce::jmin (380, r.getWidth() - count * 78)).withTrimmedLeft (12).withTrimmedBottom (4);
    // As few rows as keep a knob wide enough to read
    auto rows = (count + columnsOf (r.getWidth(), 64) - 1) / columnsOf (r.getWidth(), 64);
    while (rows > 1 && r.getHeight() / rows < 58)
        --rows; // a low window: rather narrow than flat
    const auto columns = (count + rows - 1) / rows;
    const auto width = juce::jmin (124, r.getWidth() / columns), height = juce::jmin (132, r.getHeight() / rows);
    const auto area = r.withSizeKeepingCentre (width * columns, height * rows);
    const auto cell = [&] (int i) { return juce::Rectangle<int> (area.getX() + (i % columns) * width, area.getY() + (i / columns) * height, width, height - 2).reduced (2, 0); };
    for (int i = 0; i < knobs.size(); ++i)
        knobs[i]->setBounds (cell (i));
    if (! toggles.isEmpty())
    {
        auto stack = cell (knobs.size());
        const auto each = juce::jmin (36, stack.getHeight() / toggles.size());
        stack = stack.withSizeKeepingCentre (stack.getWidth(), each * toggles.size());
        for (auto* t : toggles)
            t->setBounds (stack.removeFromTop (each).reduced (1, 3));
    }
    detailArea = titleArea; // what refresh() repaints
}

void BlockCard::paintPanel (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (panel);
    g.fillRoundedRectangle (r, 8);
    g.setColour (raised.withAlpha (0.55f));
    g.fillRoundedRectangle (r.withHeight (46), 8);
    g.setColour (outline);
    g.drawRoundedRectangle (r, 8, 1);
    g.setColour (colour);
    g.fillRoundedRectangle (r.getX() + 2, r.getY() + 10, 4, 26, 2);
    auto area = titleArea;
    g.setFont (font (18, true));
    const auto wanted = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), title()) + 14;
    g.setColour (block->bypassed ? dim : text);
    g.drawFittedText (title(), area.removeFromLeft (juce::jmin (wanted, area.getWidth())), juce::Justification::centredLeft, 1, 0.7f);
    juce::StringArray about;
    if (auto* gate = dynamic_cast<GateBlock*> (block.get()))
        about.add (gateOpen ? tr (u8"열림", u8"Open") : tr (u8"닫힘", u8"Closed"));
    about.addArray (juce::StringArray::fromLines (details()));
    if (block->midi)
        about.add (block->midi.describe());
    about.removeEmptyStrings();
    if (area.getWidth() > 60)
    {
        g.setFont (font (13));
        g.setColour (block->error.isNotEmpty() ? danger : dim);
        g.drawText (about.joinIntoString (juce::String (u8" · ")), area, juce::Justification::centredLeft);
    }
    if (! curveArea.isEmpty())
        paintCurve (g, curveArea.toFloat());
}

void BlockCard::layoutMixer (juce::Rectangle<int> r)
{
    // Balance on top, then what belongs to A on the left and what belongs to B on the right
    const auto height = juce::jlimit (0, knobRow, (r.getHeight() - 36 - 32) / 3);
    detailArea = r.removeFromTop (juce::jlimit (0, 32, r.getHeight() - 36 - 3 * height));
    curveArea = {};
    const auto half = r.getWidth() / 2;
    const auto knob = [this] (const char* id)
    {
        int i = 0;
        for (auto& p : block->params)
        {
            if (p->id == id)
                break;
            i += p->toggle ? 0 : 1;
        }
        return knobs[i];
    };
    knob ("balance")->setBounds (r.removeFromTop (height).withTrimmedBottom (4).withSizeKeepingCentre (half + 20, height - 4));
    for (auto [a, b] : { std::pair { "levelA", "levelB" }, { "panA", "panB" } })
    {
        auto row = r.removeFromTop (height).withTrimmedBottom (4);
        knob (a)->setBounds (row.removeFromLeft (half));
        knob (b)->setBounds (row);
    }
    r.removeFromTop (8);
    auto row = r.removeFromTop (28);
    toggles[0]->setBounds (row.removeFromLeft (half).reduced (3, 0));
    toggles[1]->setBounds (row.reduced (3, 0));
}

void BlockCard::mouseDown (const juce::MouseEvent& e)
{
    scrolling = false;
    if (e.mods.isPopupMenu())
        showMenu();
}

// Touch: a finger that moves at once scrolls the chain, one held for 350 ms first picks the card up,
// and one held for 500 ms without moving opens the menu (there is no right click).
void BlockCard::mouseDrag (const juce::MouseEvent& e)
{
    if (flat || block->type == BlockType::mix || ! e.mods.isLeftButtonDown() || (! dragging && e.getDistanceFromDragStart() < 6))
        return;
    if (e.source.isTouch() && ! dragging)
    {
        // Decided before the viewport starts scrolling at 8 px
        if (scrolling || e.getLengthOfMousePress() < 350)
        {
            scrolling = true;
            return;
        }
        setViewportIgnoreDragFlag (true);
    }
    dragging = true;
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    repaint();
    listener.cardDragged (*this, e, false);
}

void BlockCard::mouseUp (const juce::MouseEvent& e)
{
    if (e.source.isTouch() && ! e.source.hasMovedSignificantlySincePressed() && e.getLengthOfMousePress() >= 500) // mouseWasDraggedSinceMouseDown() is true for any press over 300 ms
        showMenu();
    setViewportIgnoreDragFlag (false);
    if (std::exchange (dragging, false))
    {
        setMouseCursor (juce::MouseCursor::NormalCursor);
        repaint();
        listener.cardDragged (*this, e, true);
    }
    else if (! flat && canChange() && ! scrolling && ! e.mods.isPopupMenu() && ! e.source.hasMovedSignificantlySincePressed()
             && ! (e.source.isTouch() && e.getLengthOfMousePress() >= 500)) // that was the menu
        change();
}

/** Offers something else to put in this block's place. */
void BlockCard::change()
{
    if (block->type == BlockType::plugin)
        listener.choosePlugin (*this);
    else if (block->file == juce::File() && ! listener.canBrowseTones())
        chooseFile(); // no folder to list yet
    else
        showFiles();
}

void BlockCard::showFiles()
{
    juce::PopupMenu m;
    m.addItem (tr (u8"다른 파일 열기…", u8"Open another file…"), [s = juce::Component::SafePointer<BlockCard> (this)] { if (s != nullptr) s->chooseFile(); });
    if (listener.canBrowseTones())
        m.addItem (tr (u8"TONE3000에서 찾기…", u8"Find on TONE3000…"), [s = juce::Component::SafePointer<BlockCard> (this)] { if (s != nullptr) s->listener.browseTones (*s); });
    m.addSeparator();
    for (auto& f : Session::filesBeside (*block))
        m.addItem (f.getFileNameWithoutExtension(), true, f == block->file, [s = juce::Component::SafePointer<BlockCard> (this), f] { if (s != nullptr) s->session.loadFile (s->block->uid, f); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (*this).withDeletionCheck (*this));
}

void BlockCard::showMenu()
{
    const auto uid = block->uid;
    juce::PopupMenu m;
    if (block->type == BlockType::mix)
    {
        const auto count = [this] (Lane lane) { return (int) std::count_if (session.blocks().begin(), session.blocks().end(), [lane] (auto& b) { return b->lane == lane; }); };
        const auto item = [&] (Lane keep, Lane dropped, const juce::String& label)
        {
            const auto n = keep == Lane::main ? 0 : count (dropped);
            m.addItem (n == 0 ? label : label + tr (u8" (블록 %1개 삭제)", u8" (removes %1 blocks)").replace ("%1", juce::String (n)), [this, keep] { session.unsplit (keep); });
        };
        m.addSectionHeader (tr (u8"한 줄로 되돌리기", u8"Back to one path"));
        item (Lane::a, Lane::b, tr (u8"A만 남기기", u8"Keep only A"));
        item (Lane::b, Lane::a, tr (u8"B만 남기기", u8"Keep only B"));
        item (Lane::main, Lane::main, tr (u8"모두 남기고 A, B 순서로 잇기", u8"Keep everything, A followed by B"));
        m.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (*this));
        return;
    }
    m.addItem (tr (u8"왼쪽으로 이동", u8"Move left"), session.canStep (uid, -1), false, [this, uid] { session.step (uid, -1); });
    m.addItem (tr (u8"오른쪽으로 이동", u8"Move right"), session.canStep (uid, 1), false, [this, uid] { session.step (uid, 1); });
    if (session.mixer() != nullptr)
        for (auto [lane, label] : { std::pair { Lane::a, tr (u8"A 갈래로 옮기기", u8"Move to lane A") }, { Lane::b, tr (u8"B 갈래로 옮기기", u8"Move to lane B") } })
            if (block->lane != lane)
                m.addItem (label, [this, uid, lane] { session.move (uid, std::numeric_limits<int>::max(), lane); });
    if (auto* p = dynamic_cast<PluginBlock*> (block.get()))
        m.addItem (tr (u8"카드에 표시할 노브…", u8"Knobs on the card…"), p->getInstance() != nullptr, false, [this, uid] { listener.chooseKnobs (uid); });
    if (block->type == BlockType::plugin)
        m.addItem (tr (u8"다른 플러그인으로 바꾸기…", u8"Change the plug-in…"), [this] { listener.choosePlugin (*this); });
    m.addItem (tr (u8"다시 불러오기", u8"Reload"), block->file != juce::File() || block->type == BlockType::plugin, false, [this, uid] { session.reload (uid); });
   #if ! (JUCE_IOS || JUCE_ANDROID) // revealToUser() does nothing there
    if (block->file.exists())
        m.addItem (tr (u8"파일 위치 열기", u8"Show file in folder"), [f = block->file] { f.revealToUser(); });
   #endif
    m.addSeparator();
    m.addItem (tr (u8"삭제", u8"Remove"), [this, uid] { session.remove (uid); });
    m.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (*this));
}

#if JUCE_ANDROID
// Android picks documents as content:// URLs, which juce::File can't open and the session can't store.
// shortcut: keeps a copy in the app (a changed original is not seen, files with the same name replace each other); store document URLs if that matters.
juce::File importCopy (const juce::URL& url)
{
    const auto document = juce::AndroidDocument::fromDocument (url);
    juce::MemoryBlock data;
    if (const auto in = document.createInputStream(); in == nullptr || in->readIntoMemoryBlock (data) <= 0)
        return {};
    const auto copy = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Imported")
                          .getChildFile (juce::File::createLegalFileName (document.getInfo().getName()));
    return copy.getParentDirectory().createDirectory() && copy.replaceWithData (data.getData(), data.getSize()) ? copy : juce::File();
}
#endif

void BlockCard::chooseModel (int index)
{
    block->param ("model")->set ((float) index);
    sync();
}

void BlockCard::showModels()
{
    juce::PopupMenu m;
    const auto& p = *block->param ("model");
    for (int i = 0; i < p.choices.size(); ++i)
    {
        juce::PopupMenu::Item item (p.choices[i]);
        item.shortcutKeyDescription = basis (block->type, i);
        item.action = [s = juce::Component::SafePointer<BlockCard> (this), i] { if (s != nullptr) s->chooseModel (i); };
        m.addItem (std::move (item.setID (i + 1).setTicked (i == juce::roundToInt (p.get()))));
    }
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (main).withDeletionCheck (*this));
}

void BlockCard::chooseFile()
{
    const auto isNam = block->type == BlockType::nam;
    chooser = std::make_unique<juce::FileChooser> (isNam ? tr (u8"NAM 모델 선택", u8"Choose a NAM model") : tr (u8"캐비닛 IR 선택", u8"Choose a cabinet IR"), block->file.getParentDirectory(),
                                                   isNam ? "*.nam" : "*.wav;*.aif;*.aiff;*.flac");
    // The card may be rebuilt while the dialog is open, so capture the session rather than `this`.
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [s = juce::Component::SafePointer<BlockCard> (this), uid = block->uid] (const juce::FileChooser& fc)
                          {
                             #if JUCE_ANDROID
                              const auto file = fc.getURLResult().isEmpty() ? juce::File() : importCopy (fc.getURLResult());
                             #else
                              const auto file = fc.getResult();
                             #endif
                              if (s != nullptr && file != juce::File())
                                  s->session.loadFile (uid, file);
                          });
}
