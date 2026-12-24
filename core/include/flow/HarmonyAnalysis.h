#pragma once

#include "flow/Marker.h"
#include "flow/Midi.h"

namespace flow
{

struct KeyHypothesis
{
    std::string name;           ///< For example "D minor".
    double confidence = 0.0;

    bool operator== (const KeyHypothesis&) const = default;
};

struct HarmonyAnalysisResult
{
    std::vector<AnalysisMarker> chords;     ///< One per chord change; an empty label means unknown.
    std::vector<KeyHypothesis> keys;        ///< Best first, at most three; empty when unknown.
};

/** Where chords may change: ascending beat times, and which of them start a bar. */
struct HarmonyGrid
{
    std::vector<PerformanceTime> beats;
    std::vector<bool> startsBar;            ///< Same size as `beats`.
};

/** Experimental. Knows nothing about where the grid came from, so it can be replaced on its own. */
HarmonyAnalysisResult analyseHarmony (const std::vector<Note>&, const HarmonyGrid&);

/** The 24 names used by KeyHypothesis. */
const std::vector<std::string>& allKeyNames();

} // namespace flow
