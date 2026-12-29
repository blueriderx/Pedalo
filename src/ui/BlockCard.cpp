#include "BlockCard.h"

using namespace style;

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

    for (auto& p : block->params)
    {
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
    resized();
    repaint();
}

int BlockCard::widthFor (const Block& b)
{
    if (b.lane != Lane::main) // everything in one row
        switch (b.type)
        {
            case BlockType::gate: return 184;
            case BlockType::nam:  return 252;
            case BlockType::eq:   return 452;
            case BlockType::ir:   return 300;
            default:              break;
        }
    switch (b.type)
    {
        case BlockType::gate:   return 152;
        case BlockType::nam:    return 250;
        case BlockType::eq:     return 268;
        case BlockType::ir:     return 268;
        case BlockType::plugin: return 200;
        case BlockType::mix:    return 196;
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
}

void BlockCard::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (1.0f);
    const auto active = ! block->bypassed && ! block->faulted;
    g.setColour (panel);
    g.fillRoundedRectangle (r, 9.0f);
    g.setColour (dragging ? colour : outline);
    g.drawRoundedRectangle (r, 9.0f, dragging ? 2.0f : 1.0f);
    g.setColour (active ? colour : outline);
    g.fillRoundedRectangle (r.getX() + 12, r.getY(), r.getWidth() - 24, 3.0f, 1.5f);

    g.setColour (active ? text : dim);
    g.setFont (font (16.0f, true));
    g.drawFittedText (title(), 42, 10, getWidth() - 76, 28, juce::Justification::centredLeft, 1, 0.8f);

    if (block->midi)
    {
        g.setColour (dim);
        g.setFont (font (12.5f));
        g.drawText (block->midi.describe(), getLocalBounds().reduced (10, 6).removeFromBottom (18), juce::Justification::centred);
    }

    if (auto* gate = dynamic_cast<GateBlock*> (block.get()); gate != nullptr)
    {
        auto area = detailArea.toFloat();
        const auto lamp = area.removeFromTop (18).withSizeKeepingCentre (10, 10);
        g.setColour (gateOpen && active ? good : outline);
        g.fillEllipse (lamp);
        g.setColour (dim);
        g.setFont (font (12.5f));
        g.drawText (gateOpen ? "OPEN" : "CLOSED", area.removeFromTop (18), juce::Justification::centred);
        return;
    }

    if (hasCurve())
        paintCurve (g, curveArea.toFloat());

    g.setColour (block->error.isNotEmpty() ? danger : dim);
    g.setFont (font (13.0f));
    const auto maxLines = juce::jmax (1, detailArea.getHeight() / 16);
    auto lines = juce::StringArray::fromLines (details());
    if (lines.size() > 1 && lines.size() > maxLines) // a line break is always drawn, room or no room
        lines.removeRange (maxLines, lines.size());
    g.drawFittedText (lines.joinIntoString ("\n"), detailArea, juce::Justification::topLeft, maxLines, 0.85f);
}

void BlockCard::paintCurve (juce::Graphics& g, juce::Rectangle<float> r) const
{
    g.setColour (background);
    g.fillRoundedRectangle (r, 5.0f);
    r.reduce (4, 4);

    const auto xFor = [&r] (double f) { return r.getX() + r.getWidth() * (float) (std::log (f / 20.0) / std::log (1000.0)); };
    g.setFont (font (10.5f));
    for (auto [freq, label] : { std::pair { 100.0, "100" }, { 1000.0, "1k" }, { 10000.0, "10k" } })
    {
        g.setColour (raised);
        g.drawVerticalLine ((int) xFor (freq), r.getY(), r.getBottom());
        g.setColour (dim);
        g.drawText (label, (int) xFor (freq) + 3, (int) r.getBottom() - 13, 30, 13, juce::Justification::left);
    }

    auto* eq = dynamic_cast<EqBlock*> (block.get());
    auto* ir = dynamic_cast<IrBlock*> (block.get());
    if (ir != nullptr && ! ir->hasImpulse())
        return;

    const auto range = eq != nullptr ? 20.0f : 36.0f;
    std::vector<float> dB;
    for (int i = 0; i <= 120; ++i)
    {
        const auto f = 20.0 * std::pow (1000.0, i / 120.0);
        dB.push_back (juce::Decibels::gainToDecibels (eq != nullptr ? eq->magnitudeAt (f) : ir->magnitudeAt (f), -100.0f));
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
    auto r = getLocalBounds().reduced (10);
    if (block->midi)
        r.removeFromBottom (16);
    auto header = r.removeFromTop (28);
    power.setBounds (header.removeFromLeft (28));
    removeButton.setBounds (header.removeFromRight (26).reduced (1));
    r.removeFromTop (8);

    if (isFileBlock())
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
    if (isCompact())
    {
        const auto columns = knobs.size() + (toggles.isEmpty() ? 0 : 1);
        if (columns > 0)
        {
            auto row = r.removeFromBottom (juce::jlimit (70, 104, r.getHeight() - 34));
            const auto width = row.getWidth() / columns;
            for (auto* k : knobs)
                k->setBounds (row.removeFromLeft (width));
            for (auto* t : toggles)
                t->setBounds (row.withSizeKeepingCentre (juce::jmin (82, row.getWidth() - 2), 28));
            r.removeFromBottom (6);
        }
        curveArea = block->type == BlockType::eq ? r : block->type == BlockType::ir ? r.removeFromRight (r.getWidth() * 3 / 5) : juce::Rectangle<int>();
        detailArea = block->type == BlockType::eq ? juce::Rectangle<int>() : r.withTrimmedRight (block->type == BlockType::ir ? 6 : 0);
        return;
    }

    // Controls sit at the bottom so that they line up across cards.
    if (! toggles.isEmpty())
    {
        auto row = r.removeFromBottom (28);
        for (auto* t : toggles)
            t->setBounds (row.removeFromLeft (104).withTrimmedRight (6));
        r.removeFromBottom (8);
    }
    if (! knobs.isEmpty())
    {
        const auto columns = block->type == BlockType::gate ? 1 : juce::jmin (3, knobs.size());
        const auto rows = (knobs.size() + columns - 1) / columns;
        const auto height = juce::jmin (112, (int) (r.getHeight() * 0.78f) / rows);
        auto area = r.removeFromBottom (rows * height);
        for (int i = 0; i < knobs.size(); ++i)
            knobs[i]->setBounds (area.getX() + (i % columns) * area.getWidth() / columns, area.getY() + (i / columns) * height, area.getWidth() / columns, height - 4);
        r.removeFromBottom (8);
    }
    if (block->type == BlockType::ir)
    {
        curveArea = r.removeFromBottom (juce::jmax (0, r.getHeight() - 38));
        r.removeFromBottom (6);
    }
    else if (block->type == BlockType::eq)
    {
        curveArea = r;
        r = {};
    }
    detailArea = r;
}

void BlockCard::layoutMixer (juce::Rectangle<int> r)
{
    // Balance on top, then what belongs to A on the left and what belongs to B on the right
    auto row = r.removeFromBottom (28);
    const auto half = row.getWidth() / 2;
    toggles[0]->setBounds (row.removeFromLeft (half).reduced (3, 0));
    toggles[1]->setBounds (row.reduced (3, 0));
    r.removeFromBottom (8);
    const auto height = juce::jmin (112, (r.getHeight() - 38) / 3);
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
    for (auto [a, b] : { std::pair { "panA", "panB" }, { "levelA", "levelB" } })
    {
        row = r.removeFromBottom (height).withTrimmedBottom (4);
        knob (a)->setBounds (row.removeFromLeft (half));
        knob (b)->setBounds (row);
    }
    knob ("balance")->setBounds (r.removeFromBottom (height).withTrimmedBottom (4).withSizeKeepingCentre (half + 20, height - 4));
    curveArea = {};
    detailArea = r;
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
