#include "AboutPanel.h"
#include <PedaloData.h>

using namespace style;

static juce::String plain (const char* data, int size)
{
    // The documents are Markdown, of which we only use headings.
    auto lines = juce::StringArray::fromLines (juce::String::fromUTF8 (data, size));
    for (auto& l : lines)
        if (l.startsWithChar ('#'))
            l = l.trimCharactersAtStart ("# ");
    return lines.joinIntoString ("\n").trim();
}

juce::String AboutPanel::textFor (Page p)
{
    switch (p)
    {
        case about:
            return juce::String (u8"기타리스트를 위한 이펙트 호스트입니다. NAM 앰프 모델, 캐비닛 IR, 플러그인을 한 체인에서 자유롭게 이어 씁니다.\n\n"
                                 u8"Copyright © 2026 blueriderx\n\n"
                                 u8"이 프로그램은 자유 소프트웨어입니다. 자유 소프트웨어 재단이 공표한 GNU Affero 일반 공중 사용 허가서(AGPL) 제3판에 따라 재배포하거나 수정할 수 있습니다. "
                                 u8"유용하게 쓰이기를 바라며 배포하지만, 상품성이나 특정 목적에 맞는지에 대한 묵시적 보증을 포함해 어떠한 보증도 하지 않습니다. 전문은 ‘라이선스’에서 볼 수 있습니다.\n\n"
                                 u8"Neural Amp Modeler Core(Steven Atkinson)와 JUCE를 비롯한 오픈소스로 만들었습니다. 목록은 ‘오픈소스’에 있습니다. "
                                 u8"Pedalo는 이들 프로젝트나 플러그인 제작사와 제휴 관계가 없습니다.\n\n"
                                 u8"VST와 ASIO는 Steinberg Media Technologies GmbH의 상표입니다. 그 밖의 제품 이름은 각 소유자의 상표입니다.");
        case privacy: return plain (PedaloData::PRIVACY_md, PedaloData::PRIVACY_mdSize);
        case licence: return plain (PedaloData::LICENSE, PedaloData::LICENSESize);
        case notices: return plain (PedaloData::THIRDPARTYNOTICES_txt, PedaloData::THIRDPARTYNOTICES_txtSize);
        case numPages: break;
    }
    return {};
}

AboutPanel::AboutPanel()
    : source (juce::String (u8"소스 코드: ") + PEDALO_SOURCE_URL, juce::URL (PEDALO_SOURCE_URL)),
      icon (juce::ImageFileFormat::loadFrom (PedaloData::icon_png, (size_t) PedaloData::icon_pngSize).rescaled (192, 192, juce::Graphics::highResamplingQuality))
{
    static const char8_t* const names[] { u8"정보", u8"개인정보", u8"라이선스", u8"오픈소스" };
    for (int i = 0; i < numPages; ++i)
    {
        auto* b = tabs.add (new juce::TextButton (juce::String (names[i])));
        b->onClick = [this, i] { show ((Page) i); };
        addAndMakeVisible (b);
    }
    body.setMultiLine (true);
    body.setReadOnly (true);
    body.setCaretVisible (false);
    body.setScrollbarsShown (true);
    body.setLineSpacing (1.25f);
    body.setColour (juce::TextEditor::backgroundColourId, panel);
    body.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    body.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
    body.setColour (juce::TextEditor::textColourId, text);
    addAndMakeVisible (body);
    source.setFont (font (14), false, juce::Justification::centredLeft);
    source.setColour (juce::HyperlinkButton::textColourId, accent);
    addChildComponent (source);
    setSize (620, 560);
    show (about);
}

void AboutPanel::show (Page p)
{
    page = p;
    for (int i = 0; i < tabs.size(); ++i)
        tabs[i]->setToggleState (i == p, juce::dontSendNotification);
    source.setVisible (p == about);
    body.setFont (font (p == licence || p == notices ? 13.0f : 15.0f));
    body.setText (textFor (p), false);
    body.moveCaretToTop (false);
    resized();
    repaint();
}

void AboutPanel::paint (juce::Graphics& g)
{
    g.fillAll (panel);
    if (page != about)
        return;
    auto r = getLocalBounds().reduced (20).withTrimmedTop (48).removeFromTop (96);
    g.drawImage (icon, r.removeFromLeft (96).toFloat());
    r.removeFromLeft (18);
    g.setColour (text);
    g.setFont (font (30, true));
    g.drawText ("Pedalo", r.removeFromTop (54), juce::Justification::bottomLeft);
    g.setColour (dim);
    g.setFont (font (15));
    g.drawText (juce::String (u8"버전 ") + PEDALO_VERSION + juce::String (u8" · AGPLv3"), r.removeFromTop (28), juce::Justification::centredLeft);
}

void AboutPanel::resized()
{
    auto r = getLocalBounds().reduced (20);
    auto top = r.removeFromTop (32);
    for (auto* t : tabs)
    {
        t->setBounds (top.removeFromLeft (96));
        top.removeFromLeft (6);
    }
    r.removeFromTop (16);
    if (page == about)
    {
        r.removeFromTop (96 + 12);
        source.setBounds (r.removeFromBottom (28));
    }
    body.setBounds (r);
}
