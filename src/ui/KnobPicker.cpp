#include "KnobPicker.h"

using namespace style;

KnobPicker::KnobPicker (Session& s, int u) : session (s), uid (u)
{
    if (const auto b = block(); b != nullptr && b->getInstance() != nullptr)
        for (auto* p : b->getInstance()->getParameters())
            if (const auto name = p->getName (60).trim(); p->isAutomatable() && name.isNotEmpty() && ! name.startsWith ("MIDI CC ")) // JUCE plug-ins add a thousand of those
            {
                ids.add (PluginBlock::idOf (*p));
                names.add (name);
            }
    search.setTextToShowWhenEmpty (tr (u8"이름으로 찾기", u8"Search by name"), dim);
    search.setTitle (tr (u8"이름으로 찾기", u8"Search by name"));
    search.setFont (font (15));
    search.onTextChange = [this] { setFilter (search.getText()); };
    addAndMakeVisible (search);
    list.setModel (this);
    list.setRowHeight (32);
    list.setColour (juce::ListBox::backgroundColourId, background);
    addAndMakeVisible (list);
    session.addChangeListener (this);
    setFilter ({});
    setSize (420, 520);
}

KnobPicker::~KnobPicker() { session.removeChangeListener (this); }

void KnobPicker::setFilter (const juce::String& words)
{
    listed.clear();
    for (int i = 0; i < ids.size(); ++i)
        if (words.trim().isEmpty() || names[i].containsIgnoreCase (words.trim()))
            listed.add (i);
    list.updateContent();
    list.repaint();
}

void KnobPicker::toggle (int row)
{
    const auto b = block();
    if (b == nullptr || ! juce::isPositiveAndBelow (row, listed.size()))
        return;
    auto shown = b->shown;
    const auto i = listed[row];
    if (std::erase_if (shown, [&] (auto& s) { return s.id == ids[i]; }) == 0)
    {
        if ((int) shown.size() >= PluginBlock::maxShown)
            return;
        shown.push_back ({ ids[i], names[i] });
    }
    session.setShown (uid, std::move (shown));
}

void KnobPicker::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected)
{
    if (! juce::isPositiveAndBelow (row, listed.size()))
        return;
    const auto b = block();
    const auto on = b != nullptr && b->hasKnob (ids[listed[row]]);
    if (selected)
        g.fillAll (raised);
    auto r = juce::Rectangle<int> (w, h).reduced (10, 0);
    const auto box = r.removeFromLeft (18).toFloat().withSizeKeepingCentre (16, 16);
    g.setColour (on ? accent : outline);
    g.drawRoundedRectangle (box, 3, 1.5f);
    if (on)
        g.fillRoundedRectangle (box.reduced (4), 1.5f);
    r.removeFromLeft (10);
    g.setColour (on ? text : text.withAlpha (0.8f));
    g.setFont (font (15));
    g.drawFittedText (names[listed[row]], r, juce::Justification::centredLeft, 1, 0.8f);
}

void KnobPicker::paint (juce::Graphics& g)
{
    g.fillAll (panel);
    const auto b = block();
    const auto count = b != nullptr ? (int) b->shown.size() : 0;
    g.setColour (count >= PluginBlock::maxShown ? accent : dim);
    g.setFont (font (13.5f));
    g.drawFittedText (ids.isEmpty() ? tr (u8"이 플러그인에는 고를 수 있는 파라미터가 없습니다.", u8"This plug-in has no parameters to choose from.")
                                    : tr (u8"카드에 놓을 노브를 고르세요 (%1/%2). 프리셋과 함께 저장됩니다.", u8"Choose the knobs for the card (%1/%2). They are saved with the preset.")
                                          .replace ("%1", juce::String (count)).replace ("%2", juce::String (PluginBlock::maxShown)),
                      getLocalBounds().reduced (16, 0).removeFromTop (44), juce::Justification::centredLeft, 2);
}

void KnobPicker::resized()
{
    auto r = getLocalBounds().reduced (16, 0);
    r.removeFromTop (44);
    search.setBounds (r.removeFromTop (32));
    r.removeFromTop (8);
    r.removeFromBottom (14);
    list.setBounds (r);
}
