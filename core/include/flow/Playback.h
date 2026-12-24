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

/** Everything to be heard, ready for the audio thread. */
struct Playback
{
    std::vector<MidiEvent> events;
    std::vector<Click> clicks;
    PerformanceTime start, end;
    bool loops = false;
};

/** The whole take, with the layers of each part where they belong. Without layers, and with
    everything audible, these are exactly the recorded events. */
Playback playbackOfTake (const std::vector<MidiEvent>& take, const Parts&);

/** One pass of a loop. Notes of layers that ring past the end sound on into the next pass. */
Playback playbackOfLoop (const std::vector<MidiEvent>& take, const Parts&, std::size_t index, const Loop&);

} // namespace flow
