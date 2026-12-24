#pragma once

#include "flow/Interpretation.h"
#include "flow/Layer.h"

#include <optional>

namespace flow
{

/** A musical part, such as an intro or a drop, with a tempo and a bar count of its own.

    A part runs until the next one starts. A note belongs to the part in which it starts. The
    first part also holds everything before its start. */
struct Part
{
    std::string name;                       ///< Empty until the user names it.
    PerformanceTime start;
    Interpretation interpretation;

    Mix mix = {};                           ///< Of what was played in the take itself: layer 1.
    std::string layerName = {};             ///< The user's name for layer 1; may be empty.
    std::vector<Layer> layers = {};         ///< Layer 2 and up.
    int loopBars = 0;                       ///< Chosen length of the loop; 0 follows what was played.

    bool operator== (const Part&) const = default;
};

/** Never empty, and ordered by start. */
using Parts = std::vector<Part>;

std::size_t partAt (const Parts&, PerformanceTime);

/** The notes of one part, cut off where the next part starts. */
std::vector<Note> notesOfPart (const std::vector<Note>&, const Parts&, std::size_t index);

/** Analyses every part on its own. Bar 1 of a part is where the part starts, except in the first
    part, which may begin with a pickup. Corrections are kept, see `analyse`. */
Parts analyseParts (const std::vector<Note>&, Parts current);

/** Corrections of the division into parts, as pure functions. Tempo, chords and the like are up
    to date again after `analyseParts`. Nothing is returned when a part would become shorter than
    `minPartSeconds`. */
namespace part_edit
{
    constexpr double minPartSeconds = 1.0;

    /** A part start that is meant to fall on a beat, moved to the note that was played there. */
    PerformanceTime snapToNotes (const std::vector<Note>&, PerformanceTime);

    std::optional<Parts> startAt (Parts, const std::vector<Note>&, PerformanceTime);
    std::optional<Parts> moveStart (Parts, const std::vector<Note>&, std::size_t index, PerformanceTime);

    /** Makes a part and the one before it into one, with the name of the earlier part. */
    std::optional<Parts> joinWithPrevious (Parts, std::size_t index);
}

} // namespace flow
