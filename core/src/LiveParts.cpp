#include "flow/LiveParts.h"

#include <algorithm>
#include <cmath>

namespace flow
{

namespace
{
    constexpr double lateBeats = 0.5;
}

std::int64_t LiveParts::beatOf (const Start& start, const TempoMap& map)
{
    return start.beat ? *start.beat : static_cast<std::int64_t> (std::llround (map.beatAt (start.time).beats));
}

PerformanceTime LiveParts::timeOf (const Start& start, const LiveState& state)
{
    return start.beat ? state.interpretation.tempoMap.timeAt ({ static_cast<double> (*start.beat) }) : start.time;
}

bool LiveParts::request (const LiveState& state, PerformanceTime tapped)
{
    Start next { tapped, {} };

    if (state.tempoKnown)
    {
        // Bars are counted from the start of the current part.
        const auto& map = state.interpretation.tempoMap;
        const auto barOne = starts.empty() ? 0 : beatOf (starts.back(), map);
        const auto bar = map.meter().beatsPerBar();
        const auto beats = map.beatAt (tapped).beats - lateBeats - static_cast<double> (barOne);
        next.beat = barOne + bar * static_cast<std::int64_t> (std::ceil (beats / bar));
    }

    const auto previous = starts.empty() ? PerformanceTime {} : timeOf (starts.back(), state);

    if (timeOf (next, state).seconds() < previous.seconds() + part_edit::minPartSeconds)
        return false;

    starts.push_back (next);
    return true;
}

std::optional<PerformanceTime> LiveParts::nextStart (const LiveState& state, PerformanceTime now) const
{
    const auto next = starts.empty() ? now : timeOf (starts.back(), state);
    return next > now ? std::optional (next) : std::nullopt;
}

Parts LiveParts::parts (const LiveState& state, PerformanceTime now) const
{
    Parts result { Part { {}, {}, state.interpretation } };

    for (const auto& s : starts)
        if (const auto start = timeOf (s, state); start <= now && start > result.back().start)
            result.push_back ({ {}, start, {} });

    if (result.size() == 1)
        return result;

    const auto& all = state.interpretation;
    const auto& map = all.tempoMap;
    const auto& times = map.beatTimes();

    for (std::size_t i = 0; i < result.size(); ++i)
    {
        auto& part = result[i];
        const auto end = i + 1 < result.size() ? result[i + 1].start : PerformanceTime { INT64_MAX };
        auto& s = part.interpretation;
        s = {};
        s.tempoMap = map;
        s.tempoKnown = all.tempoKnown;
        s.tempoConfidence = all.tempoConfidence;
        s.keys = all.keys;

        if (all.tempoKnown)
        {
            // The beats in this part and one on either side, counted from its start.
            const auto after = [&] (PerformanceTime t) { return std::lower_bound (times.begin(), times.end(), t) - times.begin(); };
            const auto size = static_cast<std::ptrdiff_t> (times.size());
            const auto from = std::clamp<std::ptrdiff_t> (after (part.start) - 1, 0, size - 2);
            const auto to = std::clamp<std::ptrdiff_t> (after (end) + 1, from + 2, size);
            const auto barOne = i == 0 ? 0 : static_cast<std::int64_t> (std::llround (map.beatAt (part.start).beats));

            if (auto own = TempoMap::create (map.firstBeat() + from - barOne, { times.begin() + from, times.begin() + to }, map.meter()))
            {
                s.tempoMap = std::move (*own);
                if (all.beatConfidence.size() == times.size())
                    s.beatConfidence.assign (all.beatConfidence.begin() + from, all.beatConfidence.begin() + to);
            }
        }

        // A chord that sounds across the border is named again in the new part.
        const AnalysisMarker* sounding = nullptr;

        for (const auto& m : all.markers)
        {
            if (m.time < part.start) { if (m.kind == MarkerKind::chord) sounding = &m; }
            else if (m.time < end) s.markers.push_back (m);
        }

        const auto startsWithChord = std::any_of (s.markers.begin(), s.markers.end(), [&] (const auto& m) { return m.kind == MarkerKind::chord && m.time == part.start; });

        if (sounding != nullptr && ! startsWithChord)
        {
            auto chord = *sounding;
            chord.time = part.start;
            s.markers.insert (s.markers.begin(), std::move (chord));
        }
    }

    return result;
}

Parts LiveParts::finish (const LiveState& state, const std::vector<Note>& notes) const
{
    auto result = parts (state, notes.empty() ? PerformanceTime {} : notes.back().start);

    for (std::size_t i = 1; i < result.size(); ++i)
        result[i].start = part_edit::snapToNotes (notes, result[i].start);

    return result;
}

} // namespace flow
