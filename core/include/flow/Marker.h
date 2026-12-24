#pragma once

#include "flow/Time.h"

#include <string>
#include <vector>

namespace flow
{

enum class MarkerKind { chord, phrase, section };
enum class MarkerSource { automatic, user };

/** A hypothesis about the music, or the user's correction of one. Anchored to what was played,
    so that correcting the tempo map does not move it away from its notes. */
struct AnalysisMarker
{
    MarkerKind kind = MarkerKind::chord;
    PerformanceTime time;
    std::string label;                              ///< Empty chord label means "unknown".
    double confidence = 0.0;                        ///< 0..1; always 1 for user markers.
    MarkerSource source = MarkerSource::automatic;

    bool operator== (const AnalysisMarker&) const = default;
};

/** An automatic marker the user removed; it must not come back after re-analysis. */
struct DismissedMarker
{
    MarkerKind kind = MarkerKind::chord;
    PerformanceTime time;

    bool operator== (const DismissedMarker&) const = default;
};

/** Combines fresh detections with corrections. User markers always win over nearby detections. */
std::vector<AnalysisMarker> mergeMarkers (const std::vector<AnalysisMarker>& detected,
                                          const std::vector<AnalysisMarker>& current,
                                          const std::vector<DismissedMarker>& dismissed);

} // namespace flow
