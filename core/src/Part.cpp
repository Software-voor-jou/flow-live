#include "flow/Part.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace flow
{

std::size_t partAt (const Parts& parts, PerformanceTime time)
{
    std::size_t found = 0;
    for (std::size_t i = 1; i < parts.size() && parts[i].start <= time; ++i) found = i;
    return found;
}

std::vector<Note> notesOfPart (const std::vector<Note>& notes, const Parts& parts, std::size_t index)
{
    const auto startsBefore = [] (const Note& n, PerformanceTime t) { return n.start < t; };
    const auto from = index == 0 ? notes.begin() : std::lower_bound (notes.begin(), notes.end(), parts[index].start, startsBefore);

    if (index + 1 >= parts.size())
        return { from, notes.end() };

    const auto end = parts[index + 1].start;
    std::vector<Note> result (from, std::lower_bound (from, notes.end(), end, startsBefore));
    for (auto& n : result) n.end = std::min (n.end, end);
    return result;
}

Parts analyseParts (const std::vector<Note>& notes, Parts parts)
{
    std::optional<double> previousBpm;

    for (std::size_t i = 0; i < parts.size(); ++i)
    {
        auto& part = parts[i];
        part.interpretation = analyse (notesOfPart (notes, parts, i), part.interpretation, i == 0 ? std::nullopt : std::optional (part.start), previousBpm);

        if (const auto& map = part.interpretation.tempoMap; part.interpretation.tempoKnown)
            previousBpm = 60.0e9 * static_cast<double> (map.lastBeat() - map.firstBeat()) / static_cast<double> (map.beatTimes().back().ns - map.beatTimes().front().ns);
    }

    return parts;
}

namespace part_edit
{

namespace
{
    bool isLongEnough (const Parts& parts, std::size_t index)
    {
        const auto longEnough = [&] (std::size_t i) { return parts[i].start.seconds() - parts[i - 1].start.seconds() >= minPartSeconds; };
        return longEnough (index) && (index + 1 == parts.size() || longEnough (index + 1));
    }

    /** Bar 1 at the start of the part, whatever was counted before. */
    void countFromStart (Part& part)
    {
        const auto& map = part.interpretation.tempoMap;
        const auto beat = static_cast<std::int64_t> (std::llround (map.beatAt (part.start).beats));

        if (auto numbered = TempoMap::create (map.firstBeat() - beat, map.beatTimes(), map.meter()))
            part.interpretation.tempoMap = std::move (*numbered);
    }

    /** Markers stay where they were heard, so another part may become their owner. */
    template <typename Item>
    void divide (std::vector<Item>& before, std::vector<Item>& after, PerformanceTime border)
    {
        auto all = std::move (before);
        all.insert (all.end(), std::make_move_iterator (after.begin()), std::make_move_iterator (after.end()));
        before.clear();
        after.clear();
        for (auto& item : all) (item.time < border ? before : after).push_back (std::move (item));
    }

    void divideMarkers (Interpretation& before, Interpretation& after, PerformanceTime border)
    {
        divide (before.markers, after.markers, border);
        divide (before.dismissed, after.dismissed, border);
    }
}

PerformanceTime snapToNotes (const std::vector<Note>& notes, PerformanceTime time)
{
    constexpr std::int64_t reachNs = 100'000'000;
    const auto near = std::lower_bound (notes.begin(), notes.end(), time.ns - reachNs, [] (const Note& n, std::int64_t t) { return n.start.ns < t; });
    return near != notes.end() && near->start.ns <= time.ns + reachNs ? near->start : time;
}

std::optional<Parts> startAt (Parts parts, const std::vector<Note>& notes, PerformanceTime time)
{
    const auto start = snapToNotes (notes, time);
    const auto index = partAt (parts, start) + 1;
    parts.insert (parts.begin() + static_cast<std::ptrdiff_t> (index), Part { {}, start, parts[index - 1].interpretation });

    if (! isLongEnough (parts, index))
        return {};

    auto& before = parts[index - 1].interpretation;
    auto& after = parts[index].interpretation;
    // A layer sounds in every part that its notes fall in.
    parts[index].mix = parts[index - 1].mix;
    parts[index].layerName = parts[index - 1].layerName;
    parts[index].layers = parts[index - 1].layers;
    parts[index - 1].loopBars = 0;
    after.markers.clear();
    after.dismissed.clear();
    divideMarkers (before, after, start);
    countFromStart (parts[index]);
    return parts;
}

std::optional<Parts> moveStart (Parts parts, const std::vector<Note>& notes, std::size_t index, PerformanceTime time)
{
    if (index == 0 || index >= parts.size())
        return {};

    parts[index].start = snapToNotes (notes, time);

    if (! isLongEnough (parts, index))
        return {};

    divideMarkers (parts[index - 1].interpretation, parts[index].interpretation, parts[index].start);
    countFromStart (parts[index]);
    return parts;
}

std::optional<Parts> joinWithPrevious (Parts parts, std::size_t index)
{
    if (index == 0 || index >= parts.size())
        return {};

    const auto border = parts[index].start;
    auto& before = parts[index - 1].interpretation;
    auto& after = parts[index].interpretation;

    // Each keeps its own beats, up to half a beat from where they met.
    const auto margin = PerformanceTime::fromSeconds (30.0 / after.tempoMap.bpmAt (border));
    std::vector<PerformanceTime> beats;
    for (const auto t : before.tempoMap.beatTimes()) if (t.ns < border.ns - margin.ns) beats.push_back (t);
    for (const auto t : after.tempoMap.beatTimes()) if (t.ns >= border.ns - margin.ns) beats.push_back (t);

    if (auto map = TempoMap::create (before.tempoMap.firstBeat(), std::move (beats), before.tempoMap.meter()))
        before.tempoMap = std::move (*map);

    before.beatConfidence.clear();
    before.tempoKnown = before.tempoKnown || after.tempoKnown;
    before.tempoIsUserEdited = before.tempoIsUserEdited || after.tempoIsUserEdited;
    before.markers.insert (before.markers.end(), after.markers.begin(), after.markers.end());
    before.dismissed.insert (before.dismissed.end(), after.dismissed.begin(), after.dismissed.end());

    // What was split comes together again; the rest is added.
    for (const auto& layer : parts[index].layers)
        if (std::none_of (parts[index - 1].layers.begin(), parts[index - 1].layers.end(), [&] (const Layer& l) { return l.events == layer.events && l.loopStart == layer.loopStart; }))
            parts[index - 1].layers.push_back (layer);

    parts[index - 1].loopBars = 0;
    parts.erase (parts.begin() + static_cast<std::ptrdiff_t> (index));
    return parts;
}

} // namespace part_edit
} // namespace flow
