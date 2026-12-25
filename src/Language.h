#pragma once
#include <juce_core/juce_core.h>

/** Korean when the system is displayed in Korean, English everywhere else, or what the user chose. */
namespace language
{
enum class Choice { automatic, korean, english };

inline bool isKorean (const juce::String& languageCode) { return languageCode.startsWithIgnoreCase ("ko"); }

struct State
{
    std::atomic<Choice> choice { Choice::automatic };
    const bool systemIsKorean = isKorean (juce::SystemStats::getDisplayLanguage());
};
inline State& state()
{
    static State s;
    return s;
}

inline Choice choice() { return state().choice; }
inline void choose (Choice c) { state().choice = c; }
inline bool korean() { return choice() == Choice::automatic ? state().systemIsKorean : choice() == Choice::korean; }

inline juce::String toString (Choice c) { return c == Choice::korean ? "ko" : c == Choice::english ? "en" : "auto"; }
inline Choice fromString (const juce::String& s) { return s == "ko" ? Choice::korean : s == "en" ? Choice::english : Choice::automatic; }

/** An English text. Refuses to compile when there is Korean in it. */
struct English
{
    consteval English (const char8_t* t) : text (t)
    {
        for (; *t != 0; ++t)
            if (*t >= 0xe3 && *t <= 0xed)
                throw "Korean in an English text";
    }
    const char8_t* text;
};
}

/** The text in the language of the user interface. */
inline juce::String tr (const char8_t* korean, language::English english) { return language::korean() ? korean : english.text; }
