#include "PackagesPanel.h"

using namespace style;

struct PackagesPanel::Row : juce::Component
{
    Row (PackagesPanel& p, const Packages::Package* pk, const Packages::Link* link) : owner (p), package (pk)
    {
        name = pk != nullptr ? pk->name : link->name;
        purpose = language::korean() ? (pk != nullptr ? pk->korean : link->korean) : (pk != nullptr ? pk->english : link->english);
        if (pk != nullptr)
            facts = pk->version + juce::String (u8" · ") + pk->licence + (pk->firmware ? juce::String (u8" · ") + tr (u8"원래 장비의 펌웨어 파일을 직접 넣어야 소리가 납니다", u8"needs a firmware file of the original unit, which you provide") : juce::String());
        page.setButtonText (tr (u8"페이지", u8"Page"));
        page.setTitle (name + ": " + page.getButtonText());
        page.onClick = [url = pk != nullptr ? pk->project : link->url] { juce::URL (url).launchInDefaultBrowser(); };
        addAndMakeVisible (page);
        if (pk != nullptr)
        {
            action.onClick = [this]
            {
                auto& pks = owner.packages;
                if (pks.installing() == package->id)
                    pks.cancel();
                else if (const auto& call = pks.placeOf (*package) == Packages::Place::none ? owner.onInstall : owner.onRemove; call != nullptr)
                    call (package->id);
            };
            addAndMakeVisible (action);
        }
        sync();
    }
    void sync()
    {
        if (package == nullptr)
            return;
        const auto& pks = owner.packages;
        const auto place = pks.placeOf (*package);
        const auto mine = pks.installing() == package->id;
        action.setButtonText (mine                                 ? tr (u8"취소 ", u8"Cancel ") + juce::String (juce::roundToInt (100 * pks.progress())) + "%"
                              : place == Packages::Place::withApp    ? tr (u8"포함됨", u8"Included")
                              : place == Packages::Place::downloaded ? tr (u8"제거", u8"Remove")
                                                                     : tr (u8"설치 (%1 MB)", u8"Install (%1 MB)").replace ("%1", juce::String ((double) package->size / 1e6, 1)));
        action.setTitle (name + ": " + action.getButtonText());
        action.setEnabled (mine || (place != Packages::Place::withApp && pks.installing().isEmpty()));
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().withTrimmedRight (package != nullptr ? 220 : 86).reduced (0, 5);
        g.setColour (text);
        g.setFont (font (15.5f, true));
        g.drawFittedText (name, r.removeFromTop (19), juce::Justification::centredLeft, 1);
        g.setFont (font (13.5f));
        g.drawFittedText (purpose, r.removeFromTop (18), juce::Justification::centredLeft, 1, 0.8f);
        g.setColour (dim);
        g.setFont (font (12.5f));
        g.drawFittedText (facts, r, juce::Justification::topLeft, 1, 0.75f);
        g.setColour (outline.withAlpha (0.5f));
        g.fillRect (getLocalBounds().removeFromBottom (1));
    }
    void resized() override
    {
        auto r = getLocalBounds().removeFromRight (212).withSizeKeepingCentre (212, 30);
        page.setBounds (r.removeFromRight (70));
        r.removeFromRight (6);
        action.setBounds (r);
    }

    PackagesPanel& owner;
    const Packages::Package* const package;
    juce::String name, purpose, facts;
    juce::TextButton action, page;
};

PackagesPanel::PackagesPanel (Packages& p) : packages (p)
{
    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);
    setSize (700, 600);
    refresh();
    startTimerHz (5);
}

void PackagesPanel::refresh()
{
    const auto position = viewport.getViewPosition();
    rows.clear();
    items.clear();
    const auto width = juce::jmax (300, getWidth() - 44);
    int y = 0;
    const auto place = [&] (juce::Component* c, int height)
    {
        content.addAndMakeVisible (items.add (c));
        c->setBounds (0, y, width, height);
        y += height;
    };
    const auto addRow = [&] (Row* r, int height) { rows.add (r); place (r, height); };
    const auto heading = [&] (const juce::String& title, const juce::String& note)
    {
        y += 12;
        for (auto& [words, size, height] : { std::tuple { title, 17.0f, 28 }, { note, 13.5f, 40 } })
        {
            auto* l = new juce::Label ({}, words);
            l->setFont (font (size, size > 15));
            l->setColour (juce::Label::textColourId, size > 15 ? text : dim);
            l->setBorderSize ({ 0, 0, 0, 0 });
            l->setJustificationType (juce::Justification::topLeft);
            l->setMinimumHorizontalScale (1);
            place (l, height);
        }
    };
    const auto section = [&] (bool withApp)
    {
        for (auto& p : packages.all())
            if ((packages.placeOf (p) == Packages::Place::withApp) == withApp)
                addRow (new Row (*this, &p, nullptr), 62);
    };
    if (std::any_of (packages.all().begin(), packages.all().end(), [this] (auto& p) { return packages.placeOf (p) == Packages::Place::withApp; }))
    {
        heading (tr (u8"Pedalo와 함께 설치됨", u8"Installed with Pedalo"), tr (u8"자유롭게 배포할 수 있는 플러그인입니다. 체인 위의 ‘VST3’에서 고르세요.", u8"Plug-ins whose licences let anyone pass them on. Find them under ‘VST3’ above the chain."));
        section (true);
    }
    heading (tr (u8"내려받아 설치", u8"Download and install"),
             tr (u8"누르면 제작자의 배포 페이지(GitHub)에서 받아 확인한 뒤 Pedalo에만 설치합니다. 각자의 라이선스가 적용됩니다.", u8"Downloaded from the maker's release page (GitHub), checked, and installed for Pedalo only. Each has its own licence."));
    section (false);
    heading (tr (u8"제작자 페이지에서 받기", u8"From the makers' own pages"),
             tr (u8"무료지만 제작자가 직접 배포합니다. 설치한 뒤 체인 위의 ‘VST3’에서 스캔하세요.", u8"Free, but handed out by their makers only. After installing one, scan under ‘VST3’ above the chain."));
    for (auto& l : packages.links())
        addRow (new Row (*this, nullptr, &l), 46);
    content.setSize (width, y + 8);
    viewport.setViewPosition (position);
}

void PackagesPanel::timerCallback()
{
    for (auto* r : rows)
        r->sync();
}

void PackagesPanel::paint (juce::Graphics& g) { g.fillAll (panel); }

void PackagesPanel::resized()
{
    viewport.setBounds (getLocalBounds().withTrimmedLeft (18));
    refresh();
}
