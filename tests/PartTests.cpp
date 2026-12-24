#include "Live.h"
#include "TestFramework.h"
#include "flow/LiveParts.h"
#include "flow/PadTrigger.h"
#include "flow/Project.h"

using namespace flow;

namespace
{
    PerformanceTime at (double s) { return PerformanceTime::fromSeconds (s); }

    /** Eight bars at 100 BPM, one loose beat, then eight bars at 140. */
    struct TwoTempi
    {
        std::vector<MidiEvent> events;
        double second = 0.0;

        TwoTempi()
        {
            perf::Player a ([] (double) { return 100.0; }, 0.0, 0.008, 3);
            perf::playSong (a, 8);
            second = a.timeOf (33.0);
            perf::Player b ([] (double) { return 140.0; }, second, 0.008, 4);
            perf::playSong (b, 8);
            events = a.events();
            const auto more = b.events();
            events.insert (events.end(), more.begin(), more.end());
            std::stable_sort (events.begin(), events.end(), [] (const auto& x, const auto& y) { return x.time < y.time; });
        }
    };

    double averageBpm (const Interpretation& s)
    {
        const auto& t = s.tempoMap.beatTimes();
        return 60.0 * static_cast<double> (t.size() - 1) / (t.back().seconds() - t.front().seconds());
    }
}

TEST ("parts: each has a tempo and a bar count of its own")
{
    const TwoTempi song;
    const auto notes = extractNotes (song.events);
    const auto divided = part_edit::startAt (Parts (1), notes, at (song.second + 0.03));
    CHECK (divided.has_value());
    if (! divided) return;

    const auto parts = analyseParts (notes, *divided);
    CHECK (parts.size() == 2 && parts[0].start == at (0.0) && std::abs (parts[1].start.seconds() - song.second) < 0.03);
    CHECK_MSG (std::abs (averageBpm (parts[0].interpretation) - 100.0) < 1.0, averageBpm (parts[0].interpretation));
    CHECK_MSG (std::abs (averageBpm (parts[1].interpretation) - 140.0) < 1.5, averageBpm (parts[1].interpretation));

    const auto& map = parts[1].interpretation.tempoMap;
    CHECK (std::abs (map.beatAt (parts[1].start).beats) < 0.1);

    for (std::size_t i = 0; i < 2; ++i)
        for (const auto& m : parts[i].interpretation.markers)
            CHECK (partAt (parts, m.time) == i || m.time < parts[1].start);

    // A correction in one part leaves the other alone.
    auto edited = parts;
    edited[1].interpretation.tempoMap = *tempo_edit::doubleTempo (map);
    edited[1].interpretation.tempoIsUserEdited = true;
    edited = analyseParts (notes, edited);
    CHECK (edited[0] == parts[0]);
    CHECK (edited[1].interpretation.tempoMap == *tempo_edit::doubleTempo (map));
}

TEST ("parts: one that opens in halftime keeps the tempo of the part before")
{
    perf::Player p ([] (double b) { return 134.0 + 3.0 * std::sin (b / 6.0); }, 0.0, 0.01, 6);
    for (int b = 0; b < 32; ++b) p.chord (b, 1, { 38, 62, 66, 69 }, 90);
    for (int b = 32; b < 96; b += b % 16 == 8 ? 4 : 2) p.chord (b, 2, { 36, 60, 64, 69 }, 90);

    const auto notes = extractNotes (p.events());
    const auto parts = analyseParts (notes, *part_edit::startAt (Parts (1), notes, at (p.timeOf (32))));
    CHECK (parts[1].interpretation.tempoKnown);
    CHECK_MSG (std::abs (averageBpm (parts[1].interpretation) - 134.0) < 3.0, averageBpm (parts[1].interpretation));
}

TEST ("parts: dividing, moving and joining keep what the user decided")
{
    const TwoTempi song;
    const auto notes = extractNotes (song.events);
    Parts whole (1);
    whole[0].name = "Intro";
    whole[0].interpretation = marker_edit::add ({}, MarkerKind::section, at (3.0), "early");
    whole[0].interpretation = marker_edit::add (whole[0].interpretation, MarkerKind::section, at (song.second + 5.0), "late");

    const auto two = *part_edit::startAt (whole, notes, at (song.second));
    CHECK (two[0].name == "Intro" && two[1].name.empty());
    CHECK (two[0].interpretation.markers.size() == 1 && two[1].interpretation.markers.size() == 1);

    const auto moved = *part_edit::moveStart (two, notes, 1, at (2.0));
    CHECK (moved[0].interpretation.markers.empty() && moved[1].interpretation.markers.size() == 2);

    const auto joined = *part_edit::joinWithPrevious (analyseParts (notes, two), 1);
    CHECK (joined.size() == 1 && joined[0].name == "Intro");
    const auto& markers = joined[0].interpretation.markers;
    CHECK (std::count_if (markers.begin(), markers.end(), [] (const auto& m) { return m.source == MarkerSource::user; }) == 2);

    CHECK (! part_edit::startAt (two, notes, at (song.second + 0.5)).has_value());
    CHECK (! part_edit::startAt (two, notes, at (0.2)).has_value());
    CHECK (! part_edit::moveStart (two, notes, 0, at (4.0)).has_value());
    CHECK (! part_edit::moveStart (two, notes, 1, at (-1.0)).has_value());
    CHECK (! part_edit::joinWithPrevious (two, 0).has_value());
}

TEST ("parts: joining keeps edited beats on both sides")
{
    const TwoTempi song;
    const auto notes = extractNotes (song.events);
    auto parts = analyseParts (notes, *part_edit::startAt (Parts (1), notes, at (song.second)));
    parts[0].interpretation.tempoIsUserEdited = true;
    const auto joined = analyseParts (notes, *part_edit::joinWithPrevious (parts, 1));
    const auto& beats = joined[0].interpretation.tempoMap.beatTimes();
    CHECK (joined[0].interpretation.tempoIsUserEdited);
    CHECK (beats.front() == parts[0].interpretation.tempoMap.beatTimes().front());
    CHECK (beats.back() == parts[1].interpretation.tempoMap.beatTimes().back());
    CHECK (beats.size() >= 64 && beats.size() <= 67);
}

TEST ("parts: a tap while playing starts a part on the next bar")
{
    perf::Player p ([] (double) { return 120.0; }, 0.0, 0.006, 5);
    perf::playSong (p, 16);
    const auto events = p.events();
    const auto states = live::play (events, { 4, 4 });

    // Tapped in beat 3 of bar 6, and a quarter beat too late in bar 7: both mean the start of bar 7.
    for (const auto beat : { 22.5, 24.25 })
    {
        LiveParts live;
        const auto tapped = p.timeOf (beat), barSeven = p.timeOf (24.0);
        const auto* state = live::stateBefore (states, tapped);
        CHECK (live.request (*state, at (tapped)));
        CHECK (! live.request (*state, at (tapped + 0.1)));             // the pad bounced
        CHECK (live.nextStart (*state, at (tapped)).has_value() == (beat < 24.0));
        if (beat < 24.0) CHECK (live.parts (*state, at (tapped)).size() == 1);

        const auto* later = live::stateBefore (states, p.timeOf (30.2));
        const auto parts = live.parts (*later, at (p.timeOf (30.2)));
        CHECK (parts.size() == 2);
        CHECK_MSG (std::abs (parts[1].start.seconds() - barSeven) < 0.05, parts[1].start.seconds() - barSeven);
        const auto position = parts[1].interpretation.tempoMap.barPositionOf (parts[1].interpretation.tempoMap.beatAt (at (p.timeOf (30.2))));
        CHECK (position.bar == 2 && position.beatInBar == 3);

        // The next part counts from this one.
        CHECK (live.request (*later, at (p.timeOf (30.2))));
        const auto finished = live.finish (states.back(), extractNotes (events));
        CHECK (finished.size() == 3);
        CHECK_MSG (std::abs (finished[2].start.seconds() - p.timeOf (32.0)) < 0.04, finished[2].start.seconds());
    }

    // Tapped just before stopping: no empty part.
    LiveParts live;
    CHECK (live.request (states.back(), events.back().time));
    CHECK (live.finish (states.back(), extractNotes (events)).size() == 1);
}

TEST ("parts: arbitrary divisions of arbitrary MIDI stay valid (fuzz)")
{
    for (unsigned seed = 0; seed < 60; ++seed)
    {
        perf::Random r (seed);
        std::vector<MidiEvent> events;
        double t = 0.0;
        for (int i = 0; i < 300; ++i)
            events.push_back ({ at (t += r.between (0.0, 0.3)), { static_cast<std::uint8_t> (r.below (3) == 0 ? 0x80 : 0x90), static_cast<std::uint8_t> (40 + r.below (30)), 90 }, 3 });

        const auto notes = extractNotes (events);
        Parts parts (1);

        for (int i = 0; i < 12; ++i)
        {
            const auto index = static_cast<std::size_t> (r.below (static_cast<int> (parts.size()) + 1));
            const auto time = at (r.between (-2.0, t + 5.0));
            const auto next = r.below (3) == 0 ? part_edit::joinWithPrevious (parts, index) : r.below (2) == 0 ? part_edit::moveStart (parts, notes, index, time)
                                                                                                             : part_edit::startAt (parts, notes, time);
            if (next) parts = r.below (2) == 0 ? analyseParts (notes, *next) : *next;
            CHECK (! parts.empty() && parts[0].start == at (0.0));
            for (std::size_t k = 1; k < parts.size(); ++k) CHECK (parts[k].start.seconds() - parts[k - 1].start.seconds() >= part_edit::minPartSeconds);
            std::size_t total = 0;
            for (std::size_t k = 0; k < parts.size(); ++k) total += notesOfPart (notes, parts, k).size();
            CHECK (total == notes.size());
        }
    }
}

TEST ("pad: recognises pads and leaves playing alone")
{
    const std::uint8_t pad[] { 0x99, 44, 80 }, release[] { 0x89, 44, 0 }, pressure[] { 0xa9, 44, 30 }, key[] { 0x90, 44, 80 }, otherPad[] { 0x99, 45, 80 };
    const std::uint8_t button[] { 0xb0, 22, 127 }, buttonUp[] { 0xb0, 22, 0 }, sustain[] { 0xb0, 64, 127 }, wheel[] { 0xb0, 1, 127 };

    const auto id = pressedPad (pad, 3);
    CHECK (id.has_value() && ! id->isProbablyKey() && id->number == 44);
    CHECK (pressedPad (key, 3)->isProbablyKey());
    CHECK (! pressedPad (release, 3) && ! pressedPad (sustain, 3) && ! pressedPad (wheel, 3) && ! pressedPad (buttonUp, 3));
    CHECK (isSentBy (*id, pad, 3) && isSentBy (*id, release, 3) && isSentBy (*id, pressure, 3));
    CHECK (! isSentBy (*id, key, 3) && ! isSentBy (*id, otherPad, 3) && ! isSentBy (*id, button, 3));

    const auto cc = pressedPad (button, 3);
    CHECK (cc.has_value() && ! cc->isProbablyKey() && isSentBy (*cc, buttonUp, 3));
    CHECK (PadId::fromCode (id->code()) == id && PadId::fromCode (cc->code()) == cc);
    CHECK (! PadId::fromCode (0) && ! PadId::fromCode (0xffffffffu));
}
