#pragma once

#include "flow/LiveTracker.h"
#include "flow/Part.h"

namespace flow
{

/** The parts that are started while playing. The tracker runs on through all of them; only the
    bar count starts again. Afterwards `analyseParts` gives every part a tempo of its own. */
class LiveParts
{
public:
    /** A new part from the next bar on, or from the bar that has just begun: a tap up to half a
        beat late still counts. False when that part exists already or another is on its way. */
    bool request (const LiveState&, PerformanceTime tapped);

    /** Everything played so far, divided into the parts that have begun. */
    Parts parts (const LiveState&, PerformanceTime now) const;

    /** When a requested part that has not begun yet will begin. */
    std::optional<PerformanceTime> nextStart (const LiveState&, PerformanceTime now) const;

    /** The division of the finished take. Parts without notes are left out. */
    Parts finish (const LiveState&, const std::vector<Note>&) const;

private:
    /** Counted in beats of the tracker, which may still move in time; a moment while there are none. */
    struct Start { PerformanceTime time; std::optional<std::int64_t> beat; };

    static std::int64_t beatOf (const Start&, const TempoMap&);
    static PerformanceTime timeOf (const Start&, const LiveState&);

    std::vector<Start> starts;              ///< Of every part except the first.
};

} // namespace flow
