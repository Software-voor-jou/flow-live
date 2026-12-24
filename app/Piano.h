#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

/** A small piano-like sound that needs no plug-in: struck strings as decaying partials. */
std::unique_ptr<juce::Synthesiser> makePiano();
