#include "flow/Interpretation.h"

#include "flow/StructureAnalysis.h"

#include <algorithm>
#include <cmath>

namespace flow
{

Interpretation analyse (const std::vector<MidiEvent>& events, const Interpretation& current) { return analyse (extractNotes (events), current); }

Interpretation analyse (const std::vector<Note>& notes, const Interpretation& current, std::optional<PerformanceTime> barOne, std::optional<double> previousBpm)
{
    auto result = current;

    if (! current.tempoIsUserEdited)
    {
        auto tempo = analyseTempo (notes, current.tempoMap.meter(), previousBpm);
        result.tempoMap = std::move (tempo.map);
        result.tempoKnown = tempo.known;
        result.tempoConfidence = tempo.confidence;
        result.beatConfidence = std::move (tempo.beatConfidence);

        if (barOne)
        {
            const auto& map = result.tempoMap;
            const auto beat = static_cast<std::int64_t> (std::llround (map.beatAt (*barOne).beats));
            auto numbered = result.tempoKnown ? TempoMap::create (map.firstBeat() - beat, map.beatTimes(), map.meter())
                                              : TempoMap::constant (120.0, *barOne, map.meter());
            if (numbered) result.tempoMap = std::move (*numbered);
        }
    }

    // Harmony needs a grid over all notes, also outside the detected or edited beats.
    HarmonyGrid grid;

    if (! notes.empty())
    {
        const auto& map = result.tempoMap;
        const auto end = std::max_element (notes.begin(), notes.end(), [] (const auto& a, const auto& b) { return a.end < b.end; })->end;
        const auto firstBeat = static_cast<std::int64_t> (std::floor (map.beatAt (notes.front().start).beats + 0.1));
        const auto lastBeat = static_cast<std::int64_t> (std::ceil (map.beatAt (end).beats)) + 1;

        for (auto b = firstBeat; b <= lastBeat; ++b)
        {
            const BeatPosition beat { static_cast<double> (b) };
            grid.beats.push_back (map.timeAt (beat));
            grid.startsBar.push_back (map.barPositionOf (beat).beatInBar == 1);
        }
    }

    auto harmony = analyseHarmony (notes, grid);
    auto detected = analyseStructure (notes);
    detected.insert (detected.end(), harmony.chords.begin(), harmony.chords.end());

    result.keys = std::move (harmony.keys);
    result.markers = mergeMarkers (detected, current.markers, current.dismissed);
    return result;
}

namespace marker_edit
{

namespace
{
    void dismissIfAutomatic (Interpretation& state, const AnalysisMarker& marker)
    {
        if (marker.source == MarkerSource::automatic)
            state.dismissed.push_back ({ marker.kind, marker.time });
    }

    void sortByTime (Interpretation& state)
    {
        std::stable_sort (state.markers.begin(), state.markers.end(), [] (const auto& a, const auto& b)
        {
            return a.time != b.time ? a.time < b.time : a.kind < b.kind;
        });
    }
}

Interpretation relabel (Interpretation state, std::size_t index, std::string label)
{
    if (index < state.markers.size())
    {
        auto& m = state.markers[index];
        m.label = std::move (label);
        m.source = MarkerSource::user;
        m.confidence = 1.0;
    }

    return state;
}

Interpretation move (Interpretation state, std::size_t index, PerformanceTime time)
{
    if (index < state.markers.size())
    {
        dismissIfAutomatic (state, state.markers[index]);
        auto& m = state.markers[index];
        m.time = time;
        m.source = MarkerSource::user;
        m.confidence = 1.0;
        sortByTime (state);
    }

    return state;
}

Interpretation remove (Interpretation state, std::size_t index)
{
    if (index < state.markers.size())
    {
        dismissIfAutomatic (state, state.markers[index]);
        state.markers.erase (state.markers.begin() + static_cast<std::ptrdiff_t> (index));
    }

    return state;
}

Interpretation add (Interpretation state, MarkerKind kind, PerformanceTime time, std::string label)
{
    state.markers.push_back ({ kind, time, std::move (label), 1.0, MarkerSource::user });
    sortByTime (state);
    return state;
}

} // namespace marker_edit
} // namespace flow
