#pragma once

#include "flow/Midi.h"
#include "flow/TempoMap.h"

#include <optional>

namespace flow
{

struct TempoAnalysisResult
{
    TempoMap map;                           ///< Neutral 120 BPM map when `known` is false.
    bool known = false;
    double confidence = 0.0;                ///< Whole take, 0..1.
    std::vector<double> beatConfidence;     ///< One per beat in `map`; empty when unknown.
    double downbeatConfidence = 0.0;        ///< How clearly the bar start stands out.
};

/** Deterministic beat tracking for freely played MIDI. Pure function; never call from a realtime thread.

    The opening tempo is the pulse for all of the notes: the player breathes around it, and halftime,
    double time and triplets are other note values. `previousBpm` is the tempo of the part before;
    it decides when there are too few notes to tell, for instance in a part that opens in halftime. */
TempoAnalysisResult analyseTempo (const std::vector<Note>&, Meter, std::optional<double> previousBpm = {});

} // namespace flow
