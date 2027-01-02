#pragma once
#include "Style.h"

/** The guitar's pitch before the chain, in semitones: for playing in another tuning without retuning. Apart from the key of the
    backing track and from the pitch pedal. */
class InputPitch : public juce::Component
{
public:
    explicit InputPitch (std::atomic<float>& s) : semitones (s)
    {
        down.setButtonText (juce::String (u8"−"));
        up.setButtonText ("+");
        down.onClick = [this] { set (now() - 1); };
        up.onClick = [this] { set (now() + 1); };
        value.onClick = [this] { menu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (value).withDeletionCheck (*this)); };
        value.setColour (juce::TextButton::buttonOnColourId, style::accent);
        value.setColour (juce::TextButton::textColourOnId, style::background);
        for (auto* b : { &down, &value, &up })
            addAndMakeVisible (b);
        retranslate();
    }

    void retranslate()
    {
        const auto what = tr (u8"입력 피치", u8"Input pitch");
        setTitle (what);
        value.setTitle (what);
        value.setTooltip (what + ": " + tr (u8"기타 소리를 반음 단위로 올리거나 내려 체인에 넣습니다. 튜너에는 원래 음이 나옵니다", u8"raises or lowers the guitar before the chain, in semitones. The tuner shows it as played"));
        down.setTitle (tr (u8"입력 피치 반음 내리기", u8"Input pitch down a semitone"));
        up.setTitle (tr (u8"입력 피치 반음 올리기", u8"Input pitch up a semitone"));
        down.setTooltip (down.getTitle());
        up.setTooltip (up.getTitle());
        refresh();
    }

    juce::PopupMenu menu()
    {
        juce::PopupMenu m;
        for (int s = 12; s >= -12; --s)
        {
            auto label = (s > 0 ? "+" : "") + juce::String (s);
            switch (s)
            {
                case 12:  label << tr (u8"  (한 옥타브 위)", u8"  (an octave up)"); break;
                case 0:   label << tr (u8"  (그대로)", u8"  (as played)"); break;
                case -1:  label << tr (u8"  (반음 내림 튜닝, Eb)", u8"  (half step down, Eb)"); break;
                case -2:  label << tr (u8"  (온음 내림 튜닝, D)", u8"  (whole step down, D)"); break;
                case -5:  label << tr (u8"  (바리톤, B)", u8"  (baritone, B)"); break;
                case -12: label << tr (u8"  (한 옥타브 아래)", u8"  (an octave down)"); break;
                default:  break;
            }
            m.addItem (label, true, s == now(), [this, s] { set (s); });
        }
        return m;
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (style::dim);
        g.setFont (style::font (12));
        g.drawFittedText (tr (u8"피치", u8"Pitch"), getLocalBounds().withHeight (16), juce::Justification::centred, 1);
    }

    void resized() override
    {
        auto r = getLocalBounds().withTrimmedTop (17).withSizeKeepingCentre (getWidth(), juce::jmin (26, getHeight() - 17));
        const auto wide = getWidth() >= 90;
        down.setVisible (wide);
        up.setVisible (wide);
        if (wide)
        {
            down.setBounds (r.removeFromLeft (26));
            up.setBounds (r.removeFromRight (26));
            r.reduce (3, 0);
        }
        value.setBounds (r);
    }

private:
    int now() const { return juce::roundToInt (semitones.load()); }
    void set (int s)
    {
        semitones = (float) juce::jlimit (-12, 12, s);
        refresh();
    }
    void refresh()
    {
        value.setButtonText ((now() > 0 ? "+" : "") + juce::String (now()));
        value.setToggleState (now() != 0, juce::dontSendNotification);
        down.setEnabled (now() > -12);
        up.setEnabled (now() < 12);
    }

    std::atomic<float>& semitones;
    juce::TextButton down, value, up;
};
