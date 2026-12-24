#include "flow/TempoAnalysis.h"

#include "BeatModel.h"

#include <numeric>

namespace flow
{

using namespace beat_model;

namespace { constexpr double followStep = 0.2; }     // s

TempoAnalysisResult analyseTempo (const std::vector<Note>& notes, Meter meter, std::optional<double> previousBpm)
{
    const auto unknown = [&] (double confidence)
    {
        const auto start = notes.empty() ? PerformanceTime {} : notes.front().start;
        return TempoAnalysisResult { TempoMap::constant (120.0, start, meter), false, confidence, {}, 0.0 };
    };

    const auto onsets = findOnsets (notes);

    if (onsets.size() < minOnsets)
        return unknown (0.0);

    const auto& pulse = pulseFor (meter.isCompound());
    BeatLattice lattice (pulse, onsets.front().time);
    for (const auto& o : onsets) lattice.add (o);
    lattice.advanceTo (lattice.frameAtOrAfter (onsets.back().time) + maxPeriod + 2);
    auto beats = smoothBeats (lattice.beatsUpTo (lattice.bestEnd (onsets.back().time)), onsets);

    const auto average = [] (const std::vector<double>& v) { return std::accumulate (v.begin(), v.end(), 0.0) / static_cast<double> (v.size()); };
    const auto firstConfidence = average (beatConfidences (beats, onsets, pulse.gridPerBeat));

    // Once more, the way it is followed live, around the opening tempo: the first search takes halftime and triplets for another
    // tempo. Its result only stays when the notes really do not fit the pulse that was there.
    const auto fit = [&] (const std::vector<double>& v) { return shareOnGrid (v, onsets, meter.isCompound()); };

    const auto opening = [] (const std::vector<double>& v)
    {
        const auto n = std::min<std::size_t> (v.size() - 1, 16);
        return (v[n] - v.front()) / static_cast<double> (n);
    };

    const auto considerSteady = [&] (BeatLattice& search)
    {
        constexpr double worthLeaving = 0.02;
        search.advanceTo (search.frameAtOrAfter (onsets.back().time) + maxPeriod + 2);
        auto steady = smoothBeats (search.beatsUpTo (search.bestEnd (onsets.back().time)), onsets);
        if (steady.size() < 4 || beats.size() < 4) return;

        // Three notes on two beats fit both ways, so a good fit is no reason to open at another tempo.
        const auto opensElsewhere = std::abs (std::log (opening (beats) / opening (steady))) > 0.16;
        const auto isClear = average (beatConfidences (steady, onsets, pulse.gridPerBeat)) >= knownThreshold;
        if ((opensElsewhere && isClear) || fit (steady) + worthLeaving >= fit (beats)) beats = std::move (steady);
    };

    // First follow it from beginning to end as if it were live, then search again with what that taught.
    struct Heard { double time, period; };
    std::vector<Heard> homes;

    {
        BeatLattice search (pulse, onsets.front().time);
        for (const auto& o : onsets) search.add (o);
        HomeTempo home;

        const auto steps = static_cast<int> ((onsets.back().time - onsets.front().time) / followStep);

        for (int step = 5; step < steps; ++step)
        {
            const auto now = onsets.front().time + step * followStep;
            search.advanceTo (search.frameAtOrAfter (now));

            if (const auto current = currentPulse (search, onsets, now, pulse.gridPerBeat); current && current->isFresh)
            {
                home.follow (*current, followStep);
                if (home.seconds() <= 0.0) continue;
                search.expectPeriod (home.seconds());
                homes.push_back ({ now, home.seconds() });
            }
        }
    }

    if (! homes.empty())
    {
        BeatLattice search (pulse, onsets.front().time);
        for (const auto& o : onsets) search.add (o);

        // The opening is judged with the tempo that it turned out to have.
        for (const auto& h : homes)
        {
            search.expectPeriod (h.period);
            search.advanceTo (search.frameAtOrAfter (h.time));
        }

        considerSteady (search);
    }

    if (previousBpm && beats.size() >= 2)
    {
        // Few notes for that tempo, and slower than it: more likely long notes than a new tempo.
        const auto period = 60.0 / *previousBpm;
        const auto length = beats.back() - beats.front();
        const auto isSparse = static_cast<double> (onsets.size()) * period < 0.8 * length;
        const auto isSlower = length / static_cast<double> (beats.size() - 1) > 1.1 * period;

        if (isSparse && isSlower)
        {
            BeatLattice search (pulse, onsets.front().time);
            for (const auto& o : onsets) search.add (o);
            search.expectPeriod (period);
            considerSteady (search);
        }
    }

    std::vector<PerformanceTime> times;
    for (const auto b : beats) times.push_back (PerformanceTime::fromSeconds (b));

    const auto [downbeat, downbeatConfidence] = findDownbeat (beats, onsets, meter.beatsPerBar());
    auto map = TempoMap::create (-downbeat, std::move (times), meter);

    if (! map)
        return unknown (0.0);

    auto perBeat = beatConfidences (beats, onsets, pulse.gridPerBeat);
    const auto confidence = average (perBeat);

    // The search around a home tempo finds some order in anything, so on its own it must be clearer.
    if (confidence < knownThreshold || (firstConfidence < knownThreshold && confidence < 1.15 * knownThreshold))
        return unknown (confidence);

    return { std::move (*map), true, confidence, std::move (perBeat), downbeatConfidence };
}

} // namespace flow
