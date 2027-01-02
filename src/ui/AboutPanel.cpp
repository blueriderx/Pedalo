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
            return tr (u8"기타리스트를 위한 이펙트 호스트입니다. NAM 앰프 모델, 캐비닛 IR, 플러그인을 한 체인에서 자유롭게 이어 씁니다.\n\n"
                       u8"Copyright © 2026 blueriderx\n\n"
                       u8"만든 사람: blueriderx, Claude (Anthropic의 AI)\n\n"
                       u8"이 프로그램은 자유 소프트웨어입니다. 자유 소프트웨어 재단이 공표한 GNU Affero 일반 공중 사용 허가서(AGPL) 제3판에 따라 재배포하거나 수정할 수 있습니다. "
                       u8"유용하게 쓰이기를 바라며 배포하지만, 상품성이나 특정 목적에 맞는지에 대한 묵시적 보증을 포함해 어떠한 보증도 하지 않습니다. 전문은 ‘라이선스’에서 볼 수 있습니다.\n\n"
                       u8"Neural Amp Modeler Core(Steven Atkinson)와 JUCE를 비롯한 오픈소스로 만들었습니다. 목록은 ‘오픈소스’에 있습니다. "
                       u8"Pedalo는 이들 프로젝트나 플러그인 제작사와 제휴 관계가 없습니다.\n\n"
                       u8"VST와 ASIO는 Steinberg Media Technologies GmbH의 상표입니다. 그 밖의 제품 이름은 각 소유자의 상표입니다.",
                       u8"An effects host for guitarists. Combine NAM amp models, cabinet IRs and plug-ins freely in one chain.\n\n"
                       u8"Copyright © 2026 blueriderx\n\n"
                       u8"Contributors: blueriderx, Claude (AI by Anthropic)\n\n"
                       u8"This program is free software: you can redistribute it and/or modify it under the terms of version 3 of the GNU Affero General Public License (AGPL) as published by the Free Software Foundation. "
                       u8"It is distributed in the hope that it will be useful, but without any warranty; without even the implied warranty of merchantability or fitness for a particular purpose. The full text is under ‘License’.\n\n"
                       u8"Built with Neural Amp Modeler Core (Steven Atkinson), JUCE and other open source software, listed under ‘Open source’. "
                       u8"Pedalo is not affiliated with these projects or with any plug-in maker.\n\n"
                       u8"VST and ASIO are trademarks of Steinberg Media Technologies GmbH. Other product names are trademarks of their owners.");
        case privacy: 
        {
            const auto both = plain (PedaloData::PRIVACY_md, PedaloData::PRIVACY_mdSize);
            const juce::String english ("Pedalo privacy policy"); // the heading of the second half
            return language::korean() ? both.fromFirstOccurrenceOf (juce::String (u8"Pedalo 개인정보 처리방침"), true, false).upToFirstOccurrenceOf (english, false, false).trim() : both.fromFirstOccurrenceOf (english, true, false);
        }
        case licence: return plain (PedaloData::LICENSE, PedaloData::LICENSESize);
        case notices: return plain (PedaloData::THIRDPARTYNOTICES_txt, PedaloData::THIRDPARTYNOTICES_txtSize);
       #if ! (JUCE_IOS || JUCE_ANDROID)
        case support: return tr (u8"휴대폰 카메라로 찍어 주세요.", u8"Buy me a coffee");
       #endif
        case numPages: break;
    }
    return {};
}

AboutPanel::AboutPanel()
    : source ({}, juce::URL (PEDALO_SOURCE_URL)),
      icon (juce::ImageFileFormat::loadFrom (PedaloData::icon_png, (size_t) PedaloData::icon_pngSize).rescaled (192, 192, juce::Graphics::highResamplingQuality))
     #if ! (JUCE_IOS || JUCE_ANDROID)
      , coffee ("Buy me a coffee", juce::URL ("https://buymeacoffee.com/blueriderxm")),
      kakao (juce::ImageFileFormat::loadFrom (PedaloData::supportkakao_jpg, (size_t) PedaloData::supportkakao_jpgSize)),
      toss (juce::ImageFileFormat::loadFrom (PedaloData::supporttoss_jpg, (size_t) PedaloData::supporttoss_jpgSize))
     #endif
{
    for (int i = 0; i < numPages; ++i)
    {
        auto* b = tabs.add (new juce::TextButton());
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
   #if ! (JUCE_IOS || JUCE_ANDROID)
    coffee.setFont (font (15), false, juce::Justification::centredLeft);
    coffee.setColour (juce::HyperlinkButton::textColourId, accent);
    addChildComponent (coffee);
   #endif
    for (int i = 0; i < 3; ++i)
    {
        languages[i].onClick = [this, i]
        {
            language::choose ((language::Choice) i);
            retranslate();
            if (onLanguageChanged != nullptr)
                onLanguageChanged();
        };
        addChildComponent (languages[i]);
    }
    automatic.setColour (juce::ToggleButton::tickColourId, accent);
    updateState.setFont (font (13.5f));
    updateState.setColour (juce::Label::textColourId, dim);
    updateState.setMinimumHorizontalScale (0.75f);
    for (auto* c : std::initializer_list<juce::Component*> { &automatic, &checkNow, &updateState, &saveBackup, &restoreBackup })
        addChildComponent (c);
    setSize (620, 620);
    retranslate();
}

void AboutPanel::showUpdates (Updater& u, bool isAutomatic, std::function<void (bool)> onAutomatic, std::function<void()> onUpdate)
{
    updater = &u;
    update = std::move (onUpdate);
    automatic.setToggleState (isAutomatic, juce::dontSendNotification);
    automatic.onClick = [this, f = std::move (onAutomatic)] { f (automatic.getToggleState()); };
    checkNow.onClick = [this]
    {
        if (updater->available())
            update();
        else
            updater->check();
        timerCallback();
    };
    startTimerHz (5);
    retranslate();
}

void AboutPanel::showBackup (std::function<void()> save, std::function<void()> restore)
{
    hasBackup = true;
    saveBackup.onClick = std::move (save);
    restoreBackup.onClick = std::move (restore);
    show (page);
}

void AboutPanel::timerCallback()
{
    const auto state = updater->state();
    const auto& found = updater->available();
    checkNow.setEnabled (state == Updater::State::idle);
    checkNow.setButtonText (found ? tr (u8"%1 업데이트", u8"Update to %1").replace ("%1", found->version) : tr (u8"지금 확인", u8"Check now"));
    updateState.setText (state == Updater::State::checking      ? tr (u8"확인하는 중…", u8"Checking…")
                         : state == Updater::State::downloading ? tr (u8"내려받는 중 ", u8"Downloading ") + juce::String (juce::roundToInt (100 * updater->progress())) + "%"
                         : updater->error().isNotEmpty()        ? updater->error()
                         : found                                ? tr (u8"새 버전이 있습니다.", u8"There is a new version.")
                         : updater->hasChecked()                ? tr (u8"최신 버전입니다.", u8"This is the latest version.")
                                                                : juce::String(),
                         juce::dontSendNotification);
}

void AboutPanel::retranslate()
{
    const juce::String names[] { tr (u8"정보", u8"About"), tr (u8"개인정보", u8"Privacy"), tr (u8"라이선스", u8"License"), tr (u8"오픈소스", u8"Open source"), tr (u8"후원", u8"Support") };
    for (int i = 0; i < numPages; ++i)
        tabs[i]->setButtonText (names[i]);
    const juce::String choices[] { tr (u8"자동", u8"Automatic"), juce::String (u8"한국어"), "English" };
    for (int i = 0; i < 3; ++i)
    {
        languages[i].setButtonText (choices[i]);
        languages[i].setToggleState (i == (int) language::choice(), juce::dontSendNotification);
    }
    automatic.setButtonText (tr (u8"시작할 때 새 버전 확인", u8"Look for a new version at start"));
    saveBackup.setButtonText (tr (u8"설정과 프리셋 백업…", u8"Back up settings and presets…"));
    restoreBackup.setButtonText (tr (u8"백업에서 복원…", u8"Restore a backup…"));
    if (updater != nullptr)
        timerCallback();
    source.setButtonText (tr (u8"소스 코드: ", u8"Source code: ") + PEDALO_SOURCE_URL);
    show (page);
}

void AboutPanel::show (Page p)
{
    page = p;
    for (int i = 0; i < tabs.size(); ++i)
        tabs[i]->setToggleState (i == p, juce::dontSendNotification);
    source.setVisible (p == about);
    for (auto* c : std::initializer_list<juce::Component*> { &automatic, &checkNow, &updateState })
        c->setVisible (p == about && updater != nullptr);
    saveBackup.setVisible (p == about && hasBackup);
    restoreBackup.setVisible (p == about && hasBackup);
    for (auto& l : languages)
        l.setVisible (p == about);
   #if ! (JUCE_IOS || JUCE_ANDROID)
    // Korean gets the KakaoPay and Toss codes, drawn in paint(); everyone else the link.
    coffee.setVisible (p == support && ! language::korean());
    body.setVisible (p != support);
   #endif
    body.setFont (font (p == licence || p == notices ? 13.0f : 15.0f));
    body.setText (textFor (p), false);
    body.moveCaretToTop (false);
    resized();
    repaint();
}

void AboutPanel::paint (juce::Graphics& g)
{
    g.fillAll (panel);
   #if ! (JUCE_IOS || JUCE_ANDROID)
    if (page == support && language::korean())
    {
        auto r = getLocalBounds().reduced (20).withTrimmedTop (48);
        g.setColour (text);
        g.setFont (font (15));
        g.drawText (textFor (support), r.removeFromTop (28), juce::Justification::centredLeft);
        r.removeFromTop (12);
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        for (const auto& [image, name] : { std::pair (&kakao, juce::String (u8"카카오페이")), std::pair (&toss, juce::String (u8"토스")) })
        {
            auto column = r.removeFromLeft (170);
            r.removeFromLeft (24);
            g.drawImage (*image, column.removeFromTop (170).toFloat(), juce::RectanglePlacement::centred);
            g.setColour (dim);
            g.drawText (name, column.removeFromTop (28), juce::Justification::centred);
        }
    }
   #endif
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
    g.drawText (tr (u8"버전 ", u8"Version ") + PEDALO_VERSION + juce::String (u8" · AGPLv3"), r.removeFromTop (28), juce::Justification::centredLeft);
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
        r.removeFromBottom (8);
        auto row = r.removeFromBottom (32);
        for (auto& l : languages)
        {
            l.setBounds (row.removeFromLeft (96));
            row.removeFromLeft (6);
        }
        r.removeFromBottom (8);
        if (hasBackup)
        {
            row = r.removeFromBottom (32);
            saveBackup.setBounds (row.removeFromLeft ((row.getWidth() - 6) * 3 / 5));
            restoreBackup.setBounds (row.withTrimmedLeft (6));
            r.removeFromBottom (8);
        }
        if (updater != nullptr)
        {
            updateState.setBounds (r.removeFromBottom (24));
            row = r.removeFromBottom (32);
            checkNow.setBounds (row.removeFromRight (150));
            automatic.setBounds (row);
            r.removeFromBottom (8);
        }
    }
   #if ! (JUCE_IOS || JUCE_ANDROID)
    if (page == support)
        coffee.setBounds (r.removeFromTop (28).withWidth (200));
   #endif
    body.setBounds (r);
}
