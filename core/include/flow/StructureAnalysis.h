#pragma once

#include "flow/Marker.h"
#include "flow/Midi.h"

namespace flow
{

/** Experimental. Suggests phrase boundaries (breathing spaces) and section boundaries (a lasting
    change in density, register, dynamics or pitch material). Both are hypotheses. */
std::vector<AnalysisMarker> analyseStructure (const std::vector<Note>&);

} // namespace flow
