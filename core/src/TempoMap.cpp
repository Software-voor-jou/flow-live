#include "flow/TempoMap.h"

#include <algorithm>

namespace flow
{

namespace
{
    std::int64_t floorDiv (std::int64_t a, std::int64_t b) { return a / b - ((a % b != 0 && (a % b < 0) != (b < 0)) ? 1 : 0); }
    std::int64_t floorMod (std::int64_t a, std::int64_t b) { return a - floorDiv (a, b) * b; }
}

std::optional<TempoMap> TempoMap::create (std::int64_t firstBeat, std::vector<PerformanceTime> beatTimes, Meter meter)
{
    if (beatTimes.size() < 2 || ! meter.isValid())
        return {};

    // Written so that extreme values from a damaged file cannot overflow.
    constexpr auto limit = std::int64_t { 1 } << 60;

    // Beat numbers must stay exact in a double.
    if (firstBeat < -1'000'000'000 || firstBeat > 1'000'000'000)
        return {};

    for (const auto& t : beatTimes)
        if (t.ns < -limit || t.ns > limit)
            return {};

    for (std::size_t i = 1; i < beatTimes.size(); ++i)
    {
        const auto seconds = static_cast<double> (beatTimes[i].ns - beatTimes[i - 1].ns) * 1.0e-9;

        if (seconds < 60.0 / maxBpm || seconds > 60.0 / minBpm)
            return {};
    }

    return TempoMap (firstBeat, std::move (beatTimes), meter);
}

TempoMap TempoMap::constant (double bpm, PerformanceTime beatZero, Meter meter)
{
    const auto period = std::llround (60.0e9 / std::clamp (bpm, minBpm + 1.0, maxBpm - 1.0));
    return TempoMap (0, { beatZero, { beatZero.ns + period } }, meter);
}

double TempoMap::segmentSeconds (std::size_t i) const { return static_cast<double> (times[i + 1].ns - times[i].ns) * 1.0e-9; }

std::size_t TempoMap::segmentAt (PerformanceTime t) const
{
    const auto it = std::upper_bound (times.begin(), times.end(), t);
    const auto index = std::max<std::ptrdiff_t> (0, it - times.begin() - 1);
    return std::min (static_cast<std::size_t> (index), times.size() - 2);
}

BeatPosition TempoMap::beatAt (PerformanceTime t) const
{
    const auto i = segmentAt (t);
    const auto inSegment = static_cast<double> (t.ns - times[i].ns) / static_cast<double> (times[i + 1].ns - times[i].ns);
    return { static_cast<double> (first + static_cast<std::int64_t> (i)) + inSegment };
}

PerformanceTime TempoMap::timeAt (BeatPosition b) const
{
    const auto relative = b.beats - static_cast<double> (first);
    const auto i = static_cast<std::size_t> (std::clamp (std::floor (relative), 0.0, static_cast<double> (times.size() - 2)));
    const auto length = static_cast<double> (times[i + 1].ns - times[i].ns);
    return { times[i].ns + std::llround ((relative - static_cast<double> (i)) * length) };
}

double TempoMap::bpmAt (PerformanceTime t) const { return 60.0 / segmentSeconds (segmentAt (t)); }

double calmPeriod (const std::vector<double>& beats, double centre)
{
    constexpr double width = 5.0, reach = 3.0 * width;      // beats
    const auto last = static_cast<double> (beats.size()) - 1.0;
    const auto from = static_cast<std::size_t> (std::clamp (std::ceil (centre - reach), 0.0, std::max (0.0, last - 1.0)));
    const auto to = static_cast<std::size_t> (std::clamp (std::floor (centre + reach), std::min (last, static_cast<double> (from) + 1.0), last));
    double w = 0.0, x = 0.0, y = 0.0, xx = 0.0, xy = 0.0;

    for (auto i = from; i <= to; ++i)
    {
        const auto distance = static_cast<double> (i) - centre;
        const auto time = beats[i] - beats[from];
        const auto g = std::exp (-0.5 * distance * distance / (width * width));
        w += g;
        x += g * distance;
        y += g * time;
        xx += g * distance * distance;
        xy += g * distance * time;
    }

    const auto spread = w * xx - x * x;
    return spread > 1.0e-12 ? (w * xy - x * y) / spread : beats[to] - beats[from];
}

double TempoMap::calmBpmAt (PerformanceTime t) const
{
    // Before the first and after the last beat, the tempo there continues.
    const auto centre = std::clamp (beatAt (t).beats - static_cast<double> (first), 0.0, static_cast<double> (times.size() - 1));
    std::vector<double> near;
    const auto from = static_cast<std::size_t> (std::max (0.0, std::floor (centre) - 16.0));
    const auto to = std::min (times.size(), static_cast<std::size_t> (centre) + 18);
    for (auto i = from; i < to; ++i) near.push_back (times[i].seconds());
    return 60.0 / calmPeriod (near, centre - static_cast<double> (from));
}

BarPosition TempoMap::barPositionOf (BeatPosition b) const
{
    const auto whole = static_cast<std::int64_t> (std::floor (b.beats));
    return { floorDiv (whole, barMeter.beatsPerBar()) + 1,
             static_cast<int> (floorMod (whole, barMeter.beatsPerBar())) + 1,
             b.beats - std::floor (b.beats) };
}

std::vector<TempoEvent> TempoMap::tempoEvents() const
{
    std::vector<TempoEvent> events;
    events.reserve (times.size() - 1);

    for (std::size_t i = 0; i + 1 < times.size(); ++i)
        events.push_back ({ { static_cast<double> (first + static_cast<std::int64_t> (i)) }, times[i], 60.0 / segmentSeconds (i) });

    return events;
}

namespace tempo_edit
{

std::optional<TempoMap> moveBeat (const TempoMap& map, std::int64_t beat, PerformanceTime time)
{
    if (beat < map.firstBeat() || beat > map.lastBeat())
        return {};

    auto times = map.beatTimes();
    times[static_cast<std::size_t> (beat - map.firstBeat())] = time;
    return TempoMap::create (map.firstBeat(), std::move (times), map.meter());
}

std::optional<TempoMap> insertBeat (const TempoMap& map, PerformanceTime time)
{
    auto times = map.beatTimes();
    const auto it = std::lower_bound (times.begin(), times.end(), time);
    const auto beforeFirst = it == times.begin();
    times.insert (it, time);

    // A beat added in front must not renumber the bars that follow it.
    return TempoMap::create (map.firstBeat() - (beforeFirst ? 1 : 0), std::move (times), map.meter());
}

std::optional<TempoMap> removeBeat (const TempoMap& map, std::int64_t beat)
{
    if (beat < map.firstBeat() || beat > map.lastBeat())
        return {};

    auto times = map.beatTimes();
    times.erase (times.begin() + (beat - map.firstBeat()));
    return TempoMap::create (map.firstBeat() + (beat == map.firstBeat() ? 1 : 0), std::move (times), map.meter());
}

std::optional<TempoMap> halveTempo (const TempoMap& map)
{
    std::vector<PerformanceTime> times;
    const auto firstEven = map.firstBeat() + floorMod (map.firstBeat(), 2);

    for (auto b = firstEven; b <= map.lastBeat(); b += 2)
        times.push_back (map.beatTimes()[static_cast<std::size_t> (b - map.firstBeat())]);

    return TempoMap::create (floorDiv (firstEven, 2), std::move (times), map.meter());
}

std::optional<TempoMap> doubleTempo (const TempoMap& map)
{
    std::vector<PerformanceTime> times;
    const auto& source = map.beatTimes();

    for (std::size_t i = 0; i < source.size(); ++i)
    {
        times.push_back (source[i]);

        if (i + 1 < source.size())
            times.push_back ({ source[i].ns + (source[i + 1].ns - source[i].ns) / 2 });
    }

    return TempoMap::create (map.firstBeat() * 2, std::move (times), map.meter());
}

std::optional<TempoMap> startBarAt (const TempoMap& map, std::int64_t beat)
{
    const auto shift = floorMod (beat, map.meter().beatsPerBar());
    return TempoMap::create (map.firstBeat() - shift, map.beatTimes(), map.meter());
}

std::optional<TempoMap> withMeter (const TempoMap& map, Meter meter)
{
    return TempoMap::create (map.firstBeat(), map.beatTimes(), meter);
}

} // namespace tempo_edit
} // namespace flow
