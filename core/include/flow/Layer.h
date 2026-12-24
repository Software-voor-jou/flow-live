#pragma once

#include "flow/Midi.h"

#include <memory>
#include <string>

namespace flow
{

/** How a layer takes part in what you hear. */
struct Mix
{
    bool muted = false, solo = false;
    double volume = 1.0;                    ///< 0..1, applied to the velocity of its notes.

    bool operator== (const Mix&) const = default;
};

/** Something played on top of a part while that part was looping. It never influences the tempo.

    The events are kept exactly as played, through all passes of the loop. `notesOf` folds them
    back onto the part, so a correction of the tempo or the loop never touches the recording. */
struct Layer
{
    std::string name;                       ///< Empty until the user names it.
    std::shared_ptr<const std::vector<MidiEvent>> events;   ///< Shared between undo steps; never null.
    PerformanceTime loopStart;              ///< The loop during recording. Pass n began at loopStart + n * loopNs.
    std::int64_t loopNs = 0;
    Mix mix;

    bool operator== (const Layer&) const;
};

/** The notes of a layer where they sound in the take, whichever pass they were played in. Ordered
    by start; a note may ring past the end of the loop. */
std::vector<Note> notesOf (const Layer&);

} // namespace flow
