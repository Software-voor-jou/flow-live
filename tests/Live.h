#pragma once

#include "Performance.h"
#include "flow/LiveTracker.h"

#include <chrono>

/** Plays events to a LiveTracker as if they were happening now, and measures its predictions. */
namespace live
{

/** `newPart` is the moment in seconds at which a new part begins, if any. */
inline std::vector<flow::LiveState> play (const std::vector<flow::MidiEvent>& events, flow::Meter meter, double newPart = -1.0)
{
    flow::LiveTracker tracker (meter);
    std::vector<flow::LiveState> states;
    std::size_t next = 0;

    for (std::int64_t now = flow::LiveTracker::stepNs; now <= std::min<std::int64_t> (events.back().time.ns, 600'000'000'000); now += flow::LiveTracker::stepNs)
    {
        const auto partNs = static_cast<std::int64_t> (newPart * 1.0e9);
        if (newPart > 0.0 && partNs <= now && partNs > now - flow::LiveTracker::stepNs) tracker.allowNewTempo();
        while (next < events.size() && events[next].time.ns <= now) tracker.add (events[next++]);
        states.push_back (tracker.advance ({ now }));
    }

    return states;
}

/** The last state that was on screen at least 20 ms before a moment. */
inline const flow::LiveState* stateBefore (const std::vector<flow::LiveState>& states, double seconds)
{
    const flow::LiveState* found = nullptr;
    for (const auto& s : states)
        if (s.now.seconds() <= seconds - 0.02) found = &s;
    return found;
}

struct Accuracy
{
    int knownAtBeat = -1;
    double within50ms = 0.0;            ///< Share of beats since the tempo was known.
    std::vector<double> errors;         ///< s per beat, between predicted and real; 9 when unknown or at the wrong tempo.
};

inline Accuracy measure (const std::vector<flow::LiveState>& states, const std::vector<double>& beats)
{
    Accuracy a;
    int good = 0, judged = 0;

    for (std::size_t b = 0; b < beats.size(); ++b)
    {
        const auto* s = stateBefore (states, beats[b]);
        a.errors.push_back (9.0);
        if (s == nullptr || ! s->tempoKnown) continue;
        if (a.knownAtBeat < 0) a.knownAtBeat = static_cast<int> (b);

        const auto realPeriod = b + 1 < beats.size() ? beats[b + 1] - beats[b] : beats[b] - beats[b - 1];
        const auto ratio = s->bpm * realPeriod / 60.0;
        const auto position = s->interpretation.tempoMap.beatAt (flow::PerformanceTime::fromSeconds (beats[b])).beats;
        if (ratio > 0.7 && ratio < 1.4) a.errors.back() = std::abs (position - std::round (position)) * 60.0 / s->bpm;

        ++judged;
        good += a.errors.back() < 0.05 ? 1 : 0;
    }

    a.within50ms = judged > 0 ? static_cast<double> (good) / judged : 0.0;
    return a;
}

} // namespace live
