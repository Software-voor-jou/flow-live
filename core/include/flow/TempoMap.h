#pragma once

#include "flow/Time.h"

#include <optional>
#include <vector>

namespace flow
{

/** 2/4 to 7/4, and 6/8. In 6/8 a beat is a dotted quarter: two beats to a bar, not six. */
struct Meter
{
    int numerator = 4, denominator = 4;

    bool isValid() const          { return (denominator == 4 && numerator >= 2 && numerator <= 7) || (denominator == 8 && numerator == 6); }
    bool isCompound() const       { return denominator == 8; }
    int beatsPerBar() const       { return isCompound() ? numerator / 3 : numerator; }
    double quartersPerBeat() const { return isCompound() ? 1.5 : 1.0; }

    bool operator== (const Meter&) const = default;
};

struct TempoEvent
{
    BeatPosition beat;
    PerformanceTime time;
    double bpm = 0.0;           ///< Felt beats per minute, see Meter.
};

struct BarPosition
{
    std::int64_t bar = 1;       ///< 1-based; pickups are bar 0 and below.
    int beatInBar = 1;          ///< 1-based.
    double fraction = 0.0;      ///< Position within the beat, 0 <= fraction < 1.
};

/** Seconds per beat over consecutive beats, by weighted regression around the beat at index
    `centre`. Beats farther than some bars away hardly count. */
double calmPeriod (const std::vector<double>& beats, double centre);

/** Immutable translation between performance time and musical position.

    Stored as the clock time of each consecutive beat, with constant tempo between beats. Before
    the first and after the last beat, the nearest tempo is extended. */
class TempoMap
{
public:
    static constexpr double minBpm = 10.0, maxBpm = 600.0;

    /** Empty when there are fewer than two beats, times do not increase, or a tempo is out of range. */
    static std::optional<TempoMap> create (std::int64_t firstBeat, std::vector<PerformanceTime> beatTimes, Meter);

    /** Neutral map used while the tempo is unknown. */
    static TempoMap constant (double bpm, PerformanceTime beatZero, Meter);

    BeatPosition beatAt (PerformanceTime) const;
    PerformanceTime timeAt (BeatPosition) const;
    double bpmAt (PerformanceTime) const;

    /** The tempo as it is felt: over some bars around a moment instead of within one beat. For
        showing. The beats themselves follow the notes, and their small deviations are no tempo. */
    double calmBpmAt (PerformanceTime) const;
    BarPosition barPositionOf (BeatPosition) const;
    std::vector<TempoEvent> tempoEvents() const;

    std::int64_t firstBeat() const                          { return first; }
    std::int64_t lastBeat() const                           { return first + static_cast<std::int64_t> (times.size()) - 1; }
    const std::vector<PerformanceTime>& beatTimes() const   { return times; }
    Meter meter() const                                     { return barMeter; }

    bool operator== (const TempoMap&) const = default;

private:
    TempoMap (std::int64_t f, std::vector<PerformanceTime> t, Meter m) : first (f), times (std::move (t)), barMeter (m) {}
    double segmentSeconds (std::size_t) const;
    std::size_t segmentAt (PerformanceTime) const;

    std::int64_t first = 0;
    std::vector<PerformanceTime> times;
    Meter barMeter;
};

/** Manual corrections. Each returns a new map, or nothing when the result would be invalid. */
namespace tempo_edit
{
    std::optional<TempoMap> moveBeat (const TempoMap&, std::int64_t beat, PerformanceTime);
    std::optional<TempoMap> insertBeat (const TempoMap&, PerformanceTime);
    std::optional<TempoMap> removeBeat (const TempoMap&, std::int64_t beat);
    std::optional<TempoMap> halveTempo (const TempoMap&);
    std::optional<TempoMap> doubleTempo (const TempoMap&);
    std::optional<TempoMap> startBarAt (const TempoMap&, std::int64_t beat);
    std::optional<TempoMap> withMeter (const TempoMap&, Meter);
}

} // namespace flow
