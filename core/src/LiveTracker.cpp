#include "flow/LiveTracker.h"

#include "BeatModel.h"
#include "flow/StructureAnalysis.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <numeric>
#include <optional>

namespace flow
{

using namespace beat_model;

namespace
{
    constexpr double lookBack = 0.05;               // s, time given to a chord to arrive completely
    constexpr std::size_t accentMemory = 64;        // onsets
    constexpr double settleAfter = 3.5;             // beats
    constexpr std::size_t joinedBeats = 6;          // fixed beats that new ones must continue from smoothly
    constexpr double tempoMemory = 1.5;             // s
    constexpr double looseBeats = 8.0;
    constexpr std::size_t beatsToFindBar = 8;
    constexpr double barThreshold = 0.35;           // a few bars say little, so believe the player started on one
    constexpr int harmonyBeats = 16;                // beats of context for chords

    double median (std::vector<double> v)
    {
        const auto middle = v.begin() + static_cast<std::ptrdiff_t> (v.size() / 2);
        std::nth_element (v.begin(), middle, v.end());
        return *middle;
    }
}

struct LiveTracker::Impl
{
    explicit Impl (Meter m) : meter (m), pulse (pulseFor (m.isCompound())) {}

    struct Beat { double time = 0.0, confidence = 0.0; std::string chord; double chordConfidence = 0.0; };

    Meter meter;
    const Pulse& pulse;

    std::deque<MidiEvent> waiting;
    std::vector<MidiEvent> events;
    std::int64_t clock = 0;

    struct Group { double start = 0.0, weight = 0.0, sum = 0.0; int lowest = 127; };
    std::optional<Group> group;                     ///< Notes that may still form one chord.
    std::vector<Onset> onsets;
    std::deque<double> accents;
    std::optional<BeatLattice> lattice;

    std::vector<Beat> settled, open;                ///< Beats that are fixed, and beats that may still move.
    double period = 0.0, confidence = 0.0;
    double knownSince = 0.0;
    double shownPeriod = 0.0;                       ///< Follows the last bars without hurry.
    std::int64_t looseUntil = 0;                    ///< Until then a new part may still find its tempo.
    HomeTempo home;
    bool known = false;
    int barOffset = 0;                              ///< Index of the first beat that starts a bar.
    bool barFound = false;
    LiveState state;

    //==============================================================================
    void step()
    {
        clock += stepNs;
        const auto now = static_cast<double> (clock) * 1.0e-9;

        for (; ! waiting.empty() && waiting.front().time.ns <= clock; waiting.pop_front())
        {
            events.push_back (waiting.front());
            if (waiting.front().isNoteOn()) hear (waiting.front());
        }

        const auto before = onsets.size();
        if (group && group->start + chordWindow + 1.0e-6 < now)
        {
            finish (*group);
            group.reset();
        }

        if (lattice)
        {
            lattice->advanceTo (lattice->frameAtOrAfter (std::min (now - lookBack, group ? group->start : now)));

            // Without new notes there is no new evidence: keep the tempo instead of letting it drift.
            if (onsets.size() >= minOnsets && (onsets.size() != before || now - onsets.back().time < std::max (period, 0.5)))
                follow (*lattice, now);
        }

        describe (now);
    }

    void hear (const MidiEvent& e)
    {
        const auto t = e.time.seconds();
        auto current = group.value_or (Group { t, 0.0, 0.0, 127 });

        if (t - current.start > chordWindow)
        {
            finish (current);
            current = { t, 0.0, 0.0, 127 };
        }

        const auto w = e.bytes[2] / 127.0;
        current.weight += w;
        current.sum += w * t;
        current.lowest = std::min<int> (current.lowest, e.bytes[1]);
        group = current;
    }

    void finish (const Group& g)
    {
        const auto raw = rawAccent (g.weight, g.lowest);
        accents.push_back (raw);
        if (accents.size() > accentMemory) accents.pop_front();

        onsets.push_back (makeOnset (g.sum / g.weight, raw, median ({ accents.begin(), accents.end() }), g.lowest));

        auto& search = lattice ? *lattice : lattice.emplace (pulse, onsets.back().time);
        search.add (onsets.back());
    }

    //==============================================================================
    /** Finds the current beats again and joins them to the ones that are already fixed. */
    void follow (BeatLattice& search, double now)
    {
        const auto current = currentPulse (search, onsets, now, pulse.gridPerBeat);
        if (! current) return;

        confidence = current->confidence;
        period = current->period;
        known = known || confidence >= knownThreshold;
        if (! known) return;

        join (current->beats, current->confidences, current->onsets);

        if (clock >= looseUntil)
        {
            home.follow (*current, static_cast<double> (stepNs) * 1.0e-9);
            if (home.seconds() > 0.0) search.expectPeriod (home.seconds());
        }

        if (! barFound) findBar();
    }

    void allowNewTempo()
    {
        if (! lattice || home.seconds() <= 0.0) return;
        lattice->expectPeriod (home.seconds(), true);
        looseUntil = clock + static_cast<std::int64_t> (looseBeats * home.seconds() * 1.0e9);
        home.forget();
    }

    /** Continues from the fixed beats without a kink where the two meet. */
    void join (const std::vector<double>& beats, const std::vector<double>& confidences, const std::vector<Onset>& recent)
    {
        std::vector<double> line;
        for (auto i = settled.size() - std::min (settled.size(), joinedBeats); i < settled.size(); ++i)
            line.push_back (settled[i].time);

        const auto numFixed = line.size();
        open.clear();

        for (std::size_t i = 0; i < beats.size(); ++i)
            if (settled.empty() || beats[i] > settled.back().time + 0.5 * period)
            {
                line.push_back (beats[i]);
                open.push_back ({ beats[i], confidences[i], {}, 0.0 });
            }

        if (numFixed == 0) return;

        line = smoothBeats (line, recent, numFixed);
        for (std::size_t i = 0; i < open.size(); ++i) open[i].time = line[numFixed + i];
        if (line.size() >= 2) period = line.back() - line[line.size() - 2];
    }

    void findBar()
    {
        std::vector<double> times;
        for (const auto* part : { &settled, &open })
            for (const auto& b : *part) times.push_back (b.time);

        if (times.size() < 2) return;
        barOffset = findDownbeat (times, onsets, meter.beatsPerBar(), barThreshold).first;
        barFound = times.size() >= std::max (beatsToFindBar, static_cast<std::size_t> (2 * meter.beatsPerBar()));
    }

    //==============================================================================
    void describe (double now)
    {
        state.now = { clock };
        auto& view = state.interpretation;
        const auto notes = extractNotes (events, state.now);

        if (! known)
        {
            view.tempoMap = TempoMap::constant (120.0, events.empty() ? PerformanceTime {} : events.front().time, meter);
            state.confidence = confidence;
            state.nextBeat = { clock + stepNs };
            return;
        }

        // Beats continue at the last tempo until just after now, so there is always a next one.
        auto beats = settled;
        beats.insert (beats.end(), open.begin(), open.end());
        const auto heard = beats.size();
        const auto calm = calmBeat (beats);
        const auto isPlaying = now - onsets.back().time < std::max (period, 0.5);

        if (shownPeriod <= 0.0)
        {
            shownPeriod = calm;
            knownSince = now;
        }

        // The first estimate is a rough one, so it may be corrected quickly.
        const auto memory = std::min (tempoMemory, 0.2 + (now - knownSince) / 6.0);
        if (isPlaying) shownPeriod += (calm - shownPeriod) * (1.0 - std::exp (-static_cast<double> (stepNs) * 1.0e-9 / memory));

        // The last beat alone says too much about how it goes on, the last bars alone too little.
        const auto expected = 0.5 * (period + calm);
        while (beats.back().time <= now) beats.push_back ({ beats.back().time + expected, 0.0, {}, 0.0 });
        const auto next = beats.size() - 1;

        const auto silence = std::max (0.0, (now - onsets.back().time) / period - 2.0);
        state.confidence = confidence * std::exp (-silence / 3.0);
        for (auto i = heard; i < beats.size(); ++i) beats[i].confidence = state.confidence;

        nameChords (beats, notes);

        std::vector<PerformanceTime> times;
        for (const auto& b : beats) times.push_back (PerformanceTime::fromSeconds (b.time));

        if (auto map = TempoMap::create (-barOffset, std::move (times), meter))
            view.tempoMap = std::move (*map);

        state.tempoKnown = view.tempoKnown = true;
        state.bpm = 60.0 / shownPeriod;
        state.nextBeat = PerformanceTime::fromSeconds (beats[next].time);

        const auto isSettled = now - knownSince > 2.0;
        if (state.tempoLine.empty() ? isSettled : beats[next - 1].time > state.tempoLine.back().time.seconds() + 0.5 * period)
            state.tempoLine.push_back ({ PerformanceTime::fromSeconds (beats[next - 1].time), state.bpm });
        state.position = view.tempoMap.barPositionOf (view.tempoMap.beatAt (state.now));
        state.chord = beats[next - 1].chord;
        state.chordConfidence = beats[next - 1].chordConfidence;

        view.tempoConfidence = state.confidence;
        view.beatConfidence.clear();
        for (const auto& b : beats) view.beatConfidence.push_back (b.confidence);

        view.keys = analyseHarmony (notes, {}).keys;
        view.markers = analyseStructure (notes);

        for (std::size_t i = 0; i < next; ++i)
            if (i == 0 || beats[i].chord != beats[i - 1].chord)
                view.markers.push_back ({ MarkerKind::chord, PerformanceTime::fromSeconds (beats[i].time), beats[i].chord, beats[i].chordConfidence, MarkerSource::automatic });

        std::stable_sort (view.markers.begin(), view.markers.end(), [] (const auto& a, const auto& b) { return a.time < b.time; });
        settle();
    }

    /** The period over the last bars. */
    static double calmBeat (const std::vector<Beat>& beats)
    {
        std::vector<double> times;
        for (auto i = beats.size() - std::min<std::size_t> (beats.size(), 16); i < beats.size(); ++i) times.push_back (beats[i].time);
        return calmPeriod (times, static_cast<double> (times.size()) - 1.0);
    }

    void nameChords (std::vector<Beat>& beats, const std::vector<Note>& notes)
    {
        const auto bar = meter.beatsPerBar();
        auto first = std::max (0, static_cast<int> (std::min (settled.size(), beats.size() - 1)) - harmonyBeats);
        while (first > 0 && (first - barOffset) % bar != 0) --first;

        HarmonyGrid grid;
        for (auto i = static_cast<std::size_t> (first); i < beats.size(); ++i)
        {
            grid.beats.push_back (PerformanceTime::fromSeconds (beats[i].time));
            grid.startsBar.push_back ((static_cast<int> (i) - barOffset) % bar == 0);
        }

        std::vector<Note> recent;
        std::copy_if (notes.begin(), notes.end(), std::back_inserter (recent), [&] (const Note& n) { return n.end > grid.beats.front(); });
        const auto chords = analyseHarmony (recent, grid).chords;

        for (auto i = settled.size(); i < beats.size(); ++i)
        {
            const auto t = PerformanceTime::fromSeconds (beats[i].time);
            for (const auto& c : chords)
                if (c.time <= t) { beats[i].chord = c.label; beats[i].chordConfidence = c.confidence; }
        }

        for (std::size_t i = 0; i < open.size(); ++i)
        {
            open[i].chord = beats[settled.size() + i].chord;
            open[i].chordConfidence = beats[settled.size() + i].chordConfidence;
        }
    }

    void settle()
    {
        const auto limit = (open.empty() ? 0.0 : open.back().time) - settleAfter * period;
        std::size_t count = 0;

        // Renumbering bars would move everything, so nothing is fixed before the bar is found.
        while (barFound && count < open.size() && open[count].time < limit)
            settled.push_back (open[count++]);

        open.erase (open.begin(), open.begin() + static_cast<std::ptrdiff_t> (count));
        if (! settled.empty()) state.settledUntil = PerformanceTime::fromSeconds (settled.back().time);
    }
};

LiveTracker::LiveTracker (Meter meter) : impl (std::make_unique<Impl> (meter)) {}
LiveTracker::~LiveTracker() = default;

void LiveTracker::allowNewTempo() { impl->allowNewTempo(); }
void LiveTracker::add (const MidiEvent& e) { impl->waiting.push_back (e); }

const LiveState& LiveTracker::advance (PerformanceTime now)
{
    while (impl->clock + stepNs <= now.ns) impl->step();
    return impl->state;
}

} // namespace flow
