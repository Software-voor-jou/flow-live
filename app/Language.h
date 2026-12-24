#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/** Interface language. Source strings are English; assets/nl.txt holds the Dutch ones. */
namespace language
{
    enum class Id { english, dutch };

    /** The saved choice, or else the language of the system. */
    Id preferred();

    /** Makes a language active and remembers it. */
    void select (Id);
    void activate (Id);
    Id active();
}

inline juce::String utf8 (const char* s) { return juce::String::fromUTF8 (s); }

/** Translates an interface text. */
inline juce::String tr (const char* english) { return juce::translate (utf8 (english)); }
