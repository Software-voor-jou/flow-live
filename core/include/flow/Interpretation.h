#pragma once

#include "flow/HarmonyAnalysis.h"
#include "flow/Marker.h"
#include "flow/Midi.h"
#include "flow/TempoAnalysis.h"

#include <optional>

namespace flow
{

/** Everything the user can correct in one part. Copied as a whole for undo; it never contains MIDI data. */
struct Interpretation
{
    TempoMap tempoMap = TempoMap::constant (120.0, {}, {});
    bool tempoKnown = false;
    bool tempoIsUserEdited = false;
    double tempoConfidence = 0.0;
    std::vector<double> beatConfidence;     ///< Matches the beats of `tempoMap`, or is empty.

    std::vector<AnalysisMarker> markers;
    std::vector<DismissedMarker> dismissed;

    std::vector<KeyHypothesis> keys;
    std::string userKey;                    ///< Overrides `keys` when not empty.

    bool operator== (const Interpretation&) const = default;
};

/** Runs all analyses. Corrections in `current` are kept: an edited tempo map is not replaced and
    user markers win. Pure and deterministic; intended for a background thread. */
Interpretation analyse (const std::vector<MidiEvent>&, const Interpretation& current);

/** The same for notes. With `barOne`, the beat nearest to that moment becomes the start of bar 1.
    `previousBpm` is the tempo of the part before, see `analyseTempo`. */
Interpretation analyse (const std::vector<Note>&, const Interpretation& current, std::optional<PerformanceTime> barOne = {},
                        std::optional<double> previousBpm = {});

/** Marker corrections, as pure functions on the interpretation. */
namespace marker_edit
{
    Interpretation relabel (Interpretation, std::size_t index, std::string label);
    Interpretation move (Interpretation, std::size_t index, PerformanceTime);
    Interpretation remove (Interpretation, std::size_t index);
    Interpretation add (Interpretation, MarkerKind, PerformanceTime, std::string label);
}

} // namespace flow
