#include "Live.h"
#include "TestFramework.h"

using namespace flow;

namespace
{
    std::vector<double> beatTimes (const perf::Player& p, int count)
    {
        std::vector<double> t;
        for (int b = 0; b < count; ++b) t.push_back (p.timeOf (b));
        return t;
    }
}

TEST ("live: tempo is known within 8 beats and the next beat is predicted within 50 ms")
{
    for (const auto bpm : { 72.0, 90.0, 120.0, 145.0 })
        for (const auto sd : { 0.0, 0.012 })
        {
            perf::Player p ([=] (double) { return bpm; }, 1.0, sd, 4);
            perf::playSong (p, 16);
            const auto r = live::measure (live::play (p.events(), { 4, 4 }), beatTimes (p, 64));
            CHECK_MSG (r.knownAtBeat >= 0 && r.knownAtBeat <= 8, r.knownAtBeat);
            CHECK_MSG (r.within50ms >= 0.9, r.within50ms);
        }
}

TEST ("live: a new part finds its own tempo within 4 beats, or 8 after a big jump")
{
    const std::vector<std::pair<int, perf::TempoCurve>> changes {
        { 32, [] (double b) { return b < 32.0 ? 100.0 : 125.0; } },
        { 32, [] (double b) { return b < 32.0 ? 120.0 : 100.0; } },
        { 32, [] (double b) { return b < 32.0 ? 134.0 : 100.0; } } };

    for (const auto& [at, curve] : changes)
        for (const auto sd : { 0.0, 0.012 })
        {
            perf::Player p (curve, 1.0, sd, 4);
            perf::playSong (p, 16);
            const auto r = live::measure (live::play (p.events(), { 4, 4 }, p.timeOf (at)), beatTimes (p, 64));
            // A jump by a third leaves the old pulse plausible for a little longer.
            for (int b = at + (curve (0.0) > 130.0 ? 9 : 5); b < 60; ++b) CHECK_MSG (r.errors[static_cast<std::size_t> (b)] < 0.06, std::to_string (b) + ": " + std::to_string (r.errors[static_cast<std::size_t> (b)]));
        }
}

TEST ("live: 6/8 is followed in two")
{
    perf::Player p ([] (double) { return 64.0; }, 1.0, 0.01, 5);
    for (int bar = 0; bar < 20; ++bar)
    {
        p.note (bar * 2.0, 0.9, 41, 104);
        for (int i = 0; i < 6; ++i) p.note (bar * 2.0 + i / 3.0, 0.3, 60 + (i * 4) % 9, i % 3 == 0 ? 84 : 62);
    }
    const auto r = live::measure (live::play (p.events(), { 6, 8 }), beatTimes (p, 40));
    CHECK_MSG (r.knownAtBeat >= 0 && r.knownAtBeat <= 8, r.knownAtBeat);
    CHECK_MSG (r.within50ms >= 0.9, r.within50ms);
}

TEST ("live: a new chord shows within one beat")
{
    perf::Player p ([] (double) { return 100.0; }, 1.0, 0.01, 8);
    perf::playSong (p, 16);
    const std::vector<std::string> names { "C", "Am", "F", "G" };
    const auto states = live::play (p.events(), { 4, 4 });
    int right = 0;

    for (int bar = 3; bar < 16; ++bar)
    {
        const auto* s = live::stateBefore (states, p.timeOf (bar * 4 + 1));
        const auto shown = s->chord.substr (0, names[static_cast<std::size_t> (bar % 4)].size());
        right += shown == names[static_cast<std::size_t> (bar % 4)] ? 1 : 0;
    }
    CHECK_MSG (right >= 12, right);
}

TEST ("live: what is settled does not move, and there is always a next beat")
{
    perf::Player p ([] (double b) { return 100.0 + 18.0 * std::sin (b / 5.0); }, 1.0, 0.015, 12);
    perf::playSong (p, 24);
    const auto states = live::play (p.events(), { 4, 4 });

    for (std::size_t i = 1; i < states.size(); ++i)
    {
        const auto &a = states[i - 1], &b = states[i];
        CHECK (b.nextBeat > b.now);
        CHECK (b.settledUntil >= a.settledUntil);
        if (! a.tempoKnown) continue;
        CHECK (b.tempoKnown);

        const auto& map = a.interpretation.tempoMap;
        for (auto beat = map.firstBeat(); beat <= map.lastBeat(); ++beat)
        {
            const BeatPosition position { static_cast<double> (beat) };
            if (map.timeAt (position) >= a.settledUntil) break;
            CHECK (b.interpretation.tempoMap.timeAt (position) == map.timeAt (position));
        }

        const auto settledChords = [&] (const LiveState& s)
        {
            std::string text;
            for (const auto& m : s.interpretation.markers)
                if (m.kind == MarkerKind::chord && m.time < a.settledUntil) text += std::to_string (m.time.ns) + m.label + ";";
            return text;
        };
        CHECK (settledChords (a) == settledChords (b));
    }
}

TEST ("live: during a rest confidence falls and the tempo holds")
{
    perf::Player p ([] (double) { return 110.0; }, 1.0, 0.008, 3);
    perf::playSong (p, 8);
    auto events = p.events();
    const auto end = p.timeOf (32);
    events.push_back ({ PerformanceTime::fromSeconds (end + 8.0), { 0x90, 60, 90 }, 3 });
    const auto states = live::play (events, { 4, 4 });
    const auto *before = live::stateBefore (states, end - 0.5), *after = live::stateBefore (states, end + 7.0);
    CHECK_MSG (after->confidence < 0.4 * before->confidence, after->confidence);
    CHECK_MSG (std::abs (after->bpm / 110.0 - 1.0) < 0.03, after->bpm);
}

TEST ("live: halftime and long chords keep the pulse")
{
    for (const auto bpm : { 92.0, 120.0, 134.0 })
        for (const auto sd : { 0.0, 0.012 })
        {
            const auto p = perf::halftime (bpm, sd);
            const auto r = live::measure (live::play (p.events(), { 4, 4 }), beatTimes (p, 112));
            CHECK_MSG (r.within50ms >= 0.9, std::to_string (bpm) + " " + std::to_string (r.within50ms));
        }
}

TEST ("live: double time, triplets and sextuplets keep the pulse")
{
    for (const auto bpm : { 92.0, 120.0, 134.0 })
        for (const auto sd : { 0.0, 0.012 })
        {
            const auto p = perf::doubletime (bpm, sd);
            const auto r = live::measure (live::play (p.events(), { 4, 4 }), beatTimes (p, 160));
            CHECK_MSG (r.within50ms >= 0.9, std::to_string (bpm) + " " + std::to_string (r.within50ms));
        }
}

TEST ("live: any mix of note values keeps the pulse, real slowing down and speeding up is followed")
{
    // The change happens in the four bars from beat 64 and stays.
    for (const auto change : { 0.0, -0.12, 0.15 })
        for (const auto bpm : { 85.0, 120.0, 134.0, 150.0 })
            for (unsigned seed = 0; seed < 4; ++seed)
            {
                const auto p = perf::mixedValues ([=] (double b) { return bpm * (1.0 + 0.02 * std::sin (b / 7.0)) * (1.0 + change * std::clamp ((b - 64.0) / 16.0, 0.0, 1.0)); }, 0.01, seed, 112);
                const auto name = std::to_string (change) + " at " + std::to_string (bpm) + ", seed " + std::to_string (seed) + ": ";
                const auto r = live::measure (live::play (p.events(), { 4, 4 }), beatTimes (p, 108));
                // At one tempo every beat is right; a real change costs a few beats.
                CHECK_MSG (r.within50ms >= (change == 0.0 ? 0.99 : 0.85), name + std::to_string (r.within50ms));
            }
}

TEST ("live: random timing gives little confidence")
{
    double sum = 0.0;
    int count = 0;
    for (unsigned seed = 0; seed < 20; ++seed)
    {
        perf::Random r (seed);
        std::vector<MidiEvent> events;
        double t = 1.0;
        for (int i = 0; i < 120; ++i)
        {
            t += 0.03 - 0.35 * std::log (1.0 - r.uniform());
            events.push_back ({ PerformanceTime::fromSeconds (t), { 0x90, static_cast<std::uint8_t> (40 + r.below (50)), static_cast<std::uint8_t> (30 + r.below (90)) }, 3 });
        }
        for (const auto& s : live::play (events, { 4, 4 })) { sum += s.confidence; ++count; }
    }
    CHECK_MSG (sum / count < 0.45, sum / count);
}

TEST ("live: the result does not depend on how often it is asked")
{
    perf::Player p ([] (double b) { return 90.0 + b * 0.4; }, 0.7, 0.015, 21);
    perf::playSong (p, 12);
    const auto events = p.events();
    const auto often = live::play (events, { 4, 4 }).back();

    LiveTracker atOnce ({ 4, 4 });
    for (const auto& e : events) atOnce.add (e);
    const auto& once = atOnce.advance (often.now);
    CHECK (once.interpretation == often.interpretation && once.nextBeat == often.nextBeat && once.chord == often.chord && once.confidence == often.confidence);
}

TEST ("live: arbitrary MIDI never breaks it (fuzz)")
{
    for (unsigned seed = 0; seed < 60; ++seed)
    {
        perf::Random r (seed);
        std::vector<MidiEvent> events;
        std::int64_t t = 0;
        const auto scale = std::pow (10.0, r.between (3, 9.3));

        for (int i = 1 + r.below (300); i > 0; --i)
        {
            t += static_cast<std::int64_t> (r.uniform() * scale);
            const std::array<std::uint8_t, 3> bytes { static_cast<std::uint8_t> (0x80 + r.below (0x40)), static_cast<std::uint8_t> (r.below (128)), static_cast<std::uint8_t> (r.below (128)) };
            events.push_back ({ { t }, bytes, 3 });
        }
        events.push_back ({ { t + 1 }, { 0xb0, 1, 1 }, 3 });

        for (const auto& s : live::play (events, r.below (2) ? Meter { 6, 8 } : Meter { 3, 4 }))
        {
            CHECK (s.confidence >= 0.0 && s.confidence <= 1.0 && s.nextBeat > s.now);
            CHECK (s.interpretation.beatConfidence.empty() || s.interpretation.beatConfidence.size() == s.interpretation.tempoMap.beatTimes().size());
        }
    }
}

TEST ("live: keeps up during a long take (stress)")
{
    perf::Player p ([] (double) { return 120.0; }, 0.5, 0.012, 5);
    perf::playSong (p, 450);
    const auto events = p.events();
    LiveTracker tracker ({ 4, 4 });
    for (const auto& e : events) tracker.add (e);
    tracker.advance ({ events.back().time.ns - 5'000'000'000 });

    const auto start = std::chrono::steady_clock::now();
    tracker.advance (events.back().time);
    const auto perStep = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count() / 50.0;
    CHECK_MSG (perStep < 60.0, perStep);         // a step covers 100 ms
}
