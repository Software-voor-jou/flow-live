#pragma once

#include "flow/Click.h"

#include <optional>

namespace flow
{

/** The stretch of a part that repeats: whole bars, starting at bar 1. */
struct Loop
{
    PerformanceTime start, end;
    int bars = 0;

    std::int64_t lengthNs() const { return end.ns - start.ns; }
    bool operator== (const Loop&) const = default;
};

/** Up to where the part was played, unless `Part::loopBars` says otherwise. It begins and ends just
    before the bar line, so that a note played slightly early is not cut off.
    Nothing when the tempo is unknown: then there are no bars. */
std::optional<Loop> loopOf (const std::vector<Note>& take, const Parts&, std::size_t index);

/** The result of recording a layer. `loopBeganNs` is when pass 0 of the loop began, on the clock of
    the events. Nothing when no note was played. */
std::optional<Layer> makeLayer (const std::vector<MidiEvent>&, std::int64_t loopBeganNs, const Loop&);

/** The same while still recording: only the notes that have ended, so that the loop can already
    repeat them without touching a key or pedal that is still down. */
std::optional<Layer> makeLayerSoFar (const std::vector<MidiEvent>&, std::int64_t loopBeganNs, const Loop&);

/** Ends whatever is still held when recording stops. */
void releaseAll (std::vector<MidiEvent>&, PerformanceTime);

/** With the layer added to a part. When others are soloed, so is this one: what you play stays audible. */
Parts withLayer (Parts, std::size_t index, Layer);

/** One instrument for layers. Every layer of a part has its own, so that layers never cut off each
    other's notes. Layers of different parts share them, because parts do not sound together. */
struct Voice
{
    LayerSound sound;
    int copy = 1;                           ///< The first, second... with this same sound.
    std::vector<MidiEvent> events = {};
    std::size_t slot = 0;                   ///< Filled in by whoever has the instruments; 0 is that of layer 1.

    bool operator== (const Voice&) const = default;
};

/** The instrument for a layer, without its events. */
Voice voiceFor (const Part&, std::size_t layer);

/** The instrument for a layer that is still to be recorded. */
Voice nextVoice (const Part&, const LayerSound&);

/** Everything to be heard, ready for the audio thread. */
struct Playback
{
    std::vector<MidiEvent> events;          ///< Of the take: layer 1.
    std::vector<Click> clicks;
    PerformanceTime start, end;
    bool loops = false;
    std::vector<Voice> voices = {};         ///< Of the other layers.
};

/** The whole take, with the layers of each part where they belong. Without layers, and with
    everything audible, these are exactly the recorded events. */
Playback playbackOfTake (const std::vector<MidiEvent>& take, const Parts&);

/** One pass of a loop. Notes of layers that ring past the end sound on into the next pass. */
Playback playbackOfLoop (const std::vector<MidiEvent>& take, const Parts&, std::size_t index, const Loop&);

} // namespace flow
