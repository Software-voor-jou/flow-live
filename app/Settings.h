#pragma once

#include <juce_data_structures/juce_data_structures.h>

/** Choices that belong to this computer, not to a project. */
namespace settings
{
    juce::String get (const juce::String& key);
    void set (const juce::String& key, const juce::String& value);

    /** Where the settings file is, for other files that belong to this computer. */
    juce::File folder();
}
