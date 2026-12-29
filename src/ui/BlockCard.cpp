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
        if (p->id != "model")
            ++(p->toggle ? toggles : knobs);

    Parts s;
    switch (b.type)
    {
        case BlockType::gate:   s.detail = 36; break; // lamp and label
        case BlockType::nam:    s.file = 40; s.detail = compact ? 48 : 80; break;
        case BlockType::eq:     s.curve = compact ? 90 : 110; break;
        case BlockType::amp:    s.file = 40; s.detail = 48; break;
        case BlockType::cabinet:
        case BlockType::ir:     s.file = 40; s.detail = compact ? 0 : 32; s.curve = compact ? 64 : 110; break; // in a lane the text is beside the curve
        case BlockType::plugin: s.file = 40; s.detail = 48; break; // the "file row" is the editor button
        case BlockType::mix:    s.detail = 32; break;
        case BlockType::compressor: case BlockType::wah: case BlockType::fuzz: case BlockType::overdrive: case BlockType::distortion:
        case BlockType::sustainer: case BlockType::phaser: case BlockType::chorus: case BlockType::tremolo: case BlockType::delay:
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

BlockCard::BlockCard (Session& s, BlockPtr b, Listener& l)
    : block (std::move (b)), session (s), listener (l), colour (colourFor (block->type)), power (colour)
{
    const auto uid = block->uid;

    power.onClick = [this, uid] { session.setBypassed (uid, ! block->bypassed); };
    addAndMakeVisible (power);

    removeButton.setTitle (tr (u8"블록 삭제", u8"Remove block"));
    removeButton.setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
    // What should become of the two lanes is the user's call.
    removeButton.onClick = [this, uid] { if (block->type == BlockType::mix) showMenu(); else session.remove (uid); };
    addAndMakeVisible (removeButton);

    if (isFileBlock())
    {
        previous.setTitle (tr (u8"이전 파일", u8"Previous file"));
        next.setTitle (tr (u8"다음 파일", u8"Next file"));
        previous.onClick = [this, uid] { session.stepFile (uid, -1); };
        next.onClick = [this, uid] { session.stepFile (uid, 1); };
        addAndMakeVisible (previous);
        addAndMakeVisible (next);
        main.onClick = [this] { chooseFile(); };
        addAndMakeVisible (main);
    }
    else if (auto* p = dynamic_cast<PluginBlock*> (block.get()))
    {
        main.setButtonText (tr (u8"편집 창 열기", u8"Open editor"));
        main.setEnabled (p->getInstance() != nullptr);
        main.onClick = [this, uid] { listener.openEditor (uid); };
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
        if (p->id == "model")
            continue;
        if (p->toggle)
        {
            auto* t = toggles.add (new juce::TextButton (p->name));
            t->setClickingTogglesState (true);
            t->setToggleState (p->get() > 0.5f, juce::dontSendNotification);
            t->setColour (juce::TextButton::buttonOnColourId, colour);
            t->onClick = [this, t, param = p.get()] { param->set (t->getToggleState() ? 1.0f : 0.0f); repaint(); };
            addAndMakeVisible (t);
        }
        else
        {
            auto* k = knobs.add (new Knob (*p, colour));
            k->onChange = [this, param = p.get()] (float v)
            {
                param->set (v);
                if (hasCurve())
                    repaint (curveArea);
            };
            addAndMakeVisible (k);
        }
    }
    sync();
}

void BlockCard::sync()
{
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
    if (auto* s = skin())
    {
        power.setSkin (*s);
        for (auto* k : knobs)
            k->setSkin (*s);
        for (auto* t : toggles)
        {
            t->setColour (juce::TextButton::buttonOnColourId, s->panelInk);
            t->setColour (juce::TextButton::textColourOnId, s->panel);
        }
        removeButton.setColour (juce::TextButton::textColourOffId, s->ink);
    }
    resized();
    repaint();
}

juce::Rectangle<int> BlockCard::panelArea() const
{
    juce::Rectangle<int> area;
    for (auto* k : knobs)
        area = area.getUnion (k->getBounds());
    return area.isEmpty() ? area : area.expanded (3, 2).getIntersection (getLocalBounds().reduced (4));
}

juce::Image BlockCard::face (float scale) const
{
    const auto grille = block->type == BlockType::cabinet ? curveArea : juce::Rectangle<int>();
    return paintFace (*skin(), getLocalBounds(), detailArea, panelArea(), grille, scale);
}

int BlockCard::heightFor (const Block& b)
{
    // Margins, header and the gap below it; the footswitch label goes underneath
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
    if (b.lane != Lane::main) // everything in one row, at least 74 px for each knob
        switch (b.type)
        {
            case BlockType::gate:       return 184;
            case BlockType::nam:        return 252;
            case BlockType::eq:         return 452;
            case BlockType::ir:         return 300;
            case BlockType::plugin:     return 200;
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
        }
    switch (b.type)
    {
        case BlockType::gate:       return 152;
        case BlockType::nam:        return 250;
        case BlockType::eq:         return 268;
        case BlockType::ir:         return 268;
        case BlockType::plugin:     return 200;
        case BlockType::mix:        return 196;
        case BlockType::amp:        return 320;
        case BlockType::cabinet:    return 320;
        case BlockType::compressor: return 210;
        case BlockType::wah:        return 250;
        case BlockType::fuzz:       return 200;
        case BlockType::overdrive:  return 250;
        case BlockType::distortion: return 250;
        case BlockType::sustainer:  return 250;
        case BlockType::phaser:     return 230;
        case BlockType::chorus:     return 250;
        case BlockType::tremolo:    return 250;
        case BlockType::delay:      return 200; // two knobs by two
        case BlockType::reverb:     return 200;
    }
    return 200;
}

juce::String BlockCard::title() const { return block->displayName(); }

juce::String BlockCard::details() const
{
    if (block->loading)
        return tr (u8"불러오는 중…", u8"Loading…");
    if (block->error.isNotEmpty())
        return block->error;

    juce::StringArray lines;
    if (auto* n = dynamic_cast<NamBlock*> (block.get()))
    {
        if (auto* m = n->getModel())
        {
            const auto& i = m->info();
            for (auto& s : { i.name, i.gear, i.tone })
                if (! s.empty())
                    lines.add (juce::String::fromUTF8 (s.c_str()));
            lines.add (juce::String::fromUTF8 (i.architecture.c_str()) + juce::String (u8" · ") + juce::String (i.sampleRate / 1000.0, 1) + " kHz");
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
    else
        switch (block->type)
        {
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
                    default: lines.add (tr (u8"80년대 영국식 헤드, 6550 4개", u8"Eighties British head, four 6550")); break;
                }
                lines.add (tr (u8"뒤에 캐비닛이 필요합니다", u8"Needs a cabinet behind it"));
                break;
            case BlockType::cabinet:    lines.add (static_cast<CabinetBlock&> (*block).isDrawn() ? tr (u8"계산해 만든 응답, 지연 없음", u8"Computed response, no latency")
                                                                                                    : tr (u8"Guitarix 프로젝트의 IR, 지연 없음", u8"IR from the Guitarix project, no latency")); break;
            case BlockType::reverb:     lines.add (tr (u8"플레이트 (Dattorro 알고리즘)", u8"Plate, Dattorro algorithm")); break;
            case BlockType::gate: case BlockType::nam: case BlockType::eq: case BlockType::ir: case BlockType::plugin: case BlockType::mix:
            case BlockType::compressor: case BlockType::delay: break; // above
        }
    return lines.joinIntoString ("\n");
}

void BlockCard::refresh()
{
    if (auto* gate = dynamic_cast<GateBlock*> (block.get()))
        if (const auto now = gate->open.load(); now != gateOpen)
        {
            gateOpen = now;
            repaint (detailArea);
        }
    if (block->type == BlockType::compressor || block->type == BlockType::delay) // gain reduction; time, which follows the tempo
        if (auto now = details(); now != shownLive)
        {
            shownLive = std::move (now);
            repaint (detailArea);
        }
}

void BlockCard::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (1.0f);
    const auto active = ! block->bypassed && ! block->faulted;
    const auto* s = skin();
    if (s != nullptr)
    {
        // Kept as a picture: lamps and readings repaint a few times a second, and knobs whenever they turn
        const auto scale = juce::jlimit (1.0f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        if (faceImage.isNull() || faceSkin != s || std::abs (faceScale - scale) > 0.01f)
        {
            faceImage = face (scale);
            faceSkin = s;
            faceScale = scale;
        }
        g.drawImage (faceImage, getLocalBounds().toFloat());
    }
    else
    {
        g.setColour (panel);
        g.fillRoundedRectangle (r, 9.0f);
        g.setColour (outline);
        g.drawRoundedRectangle (r, 9.0f, 1.0f);
        g.setColour (active ? colour : outline);
        g.fillRoundedRectangle (r.getX() + 12, r.getY(), r.getWidth() - 24, 3.0f, 1.5f);
    }
    const auto print = s != nullptr ? s->ink : text, smallPrint = s != nullptr ? s->faint() : dim;

    g.setColour (active || s != nullptr ? print : dim);
    g.setFont (font (16.0f, true));
    g.drawFittedText (title(), 42, 10, getWidth() - 76, 28, juce::Justification::centredLeft, 1, 0.8f);

    if (block->midi)
    {
        g.setColour (smallPrint);
        g.setFont (font (12.5f));
        g.drawText (block->midi.describe(), getLocalBounds().reduced (10, 6).removeFromBottom (18), juce::Justification::centred);
    }

    if (auto* gate = dynamic_cast<GateBlock*> (block.get()); gate != nullptr)
    {
        auto area = detailArea.toFloat();
        const auto lamp = area.removeFromTop (18).withSizeKeepingCentre (10, 10);
        g.setColour (gateOpen && active ? good : background);
        g.fillEllipse (lamp);
        g.setColour (smallPrint);
        g.setFont (font (12.5f));
        g.drawText (gateOpen ? "OPEN" : "CLOSED", area.removeFromTop (18), juce::Justification::centred);
        return;
    }

    if (hasCurve())
        paintCurve (g, curveArea.toFloat());

    g.setColour (block->error.isNotEmpty() ? danger : smallPrint);
    g.setFont (font (13.0f));
    const auto maxLines = juce::jmax (1, detailArea.getHeight() / 16);
    auto lines = juce::StringArray::fromLines (details());
    if (lines.size() > 1 && lines.size() > maxLines) // a line break is always drawn, room or no room
        lines.removeRange (maxLines, lines.size());
    g.drawFittedText (lines.joinIntoString ("\n"), detailArea, juce::Justification::topLeft, maxLines, 0.85f);
}

void BlockCard::paintOverChildren (juce::Graphics& g)
{
    if (skin() == nullptr && ! dragging)
        return;
    const auto r = getLocalBounds().toFloat().reduced (1.0f);
    if (skin() != nullptr && (block->bypassed || block->faulted)) // switched off: in the shade
    {
        g.setColour (background.withAlpha (0.45f));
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
    // A cabinet has its grille there, darkened a little for the curve
    g.setColour (block->type == BlockType::cabinet ? background.withAlpha (0.35f) : background);
    g.fillRoundedRectangle (r, 5.0f);
    r.reduce (4, 4);

    const auto xFor = [&r] (double f) { return r.getX() + r.getWidth() * (float) (std::log (f / 20.0) / std::log (1000.0)); };
    g.setFont (font (10.5f));
    for (auto [freq, label] : { std::pair { 100.0, "100" }, { 1000.0, "1k" }, { 10000.0, "10k" } })
    {
        g.setColour (block->type == BlockType::cabinet ? text.withAlpha (0.18f) : raised);
        g.drawVerticalLine ((int) xFor (freq), r.getY(), r.getBottom());
        g.setColour (block->type == BlockType::cabinet ? text : dim);
        g.drawText (label, (int) xFor (freq) + 3, (int) r.getBottom() - 13, 30, 13, juce::Justification::left);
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
    g.setColour (block->bypassed ? dim : colour);
    g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved));
}

void BlockCard::resized()
{
    faceImage = {};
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
        main.setBounds (r.removeFromTop (32));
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
        const auto knobHeight = s.rows > 0 ? juce::jlimit (juce::jmin (smallestKnobRow, r.getHeight()), knobRow, r.getHeight() - 6 - need) : 0;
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
    if (block->type == BlockType::mix || ! e.mods.isLeftButtonDown() || (! dragging && e.getDistanceFromDragStart() < 6))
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
static juce::File importCopy (const juce::URL& url)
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
        m.addItem (p.choices[i], true, i == juce::roundToInt (p.get()), [s = juce::Component::SafePointer<BlockCard> (this), i] { if (s != nullptr) s->chooseModel (i); });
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
