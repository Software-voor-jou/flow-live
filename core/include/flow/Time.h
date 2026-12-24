#pragma once

#include <cmath>
#include <compare>
#include <cstdint>

namespace flow
{

/** Monotonic clock time in nanoseconds, relative to the start of the recording.
    This is what was actually played; it never changes after recording. */
struct PerformanceTime
{
    std::int64_t ns = 0;

    static PerformanceTime fromSeconds (double s) { return { static_cast<std::int64_t> (std::llround (s * 1.0e9)) }; }
    double seconds() const { return static_cast<double> (ns) * 1.0e-9; }

    auto operator<=> (const PerformanceTime&) const = default;
};

/** Musical position in beats as they are felt: a quarter note, or a dotted quarter in 6/8. Beat 0 is the first beat of bar 1; pickups are negative.
    Deliberately not convertible to PerformanceTime: only a TempoMap can translate between them. */
struct BeatPosition
{
    double beats = 0.0;

    auto operator<=> (const BeatPosition&) const = default;
};

} // namespace flow
