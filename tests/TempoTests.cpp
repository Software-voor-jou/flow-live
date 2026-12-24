#include "Performance.h"
#include "TestFramework.h"
#include "flow/TempoAnalysis.h"

using namespace flow;

namespace
{
    PerformanceTime sec (double s) { return PerformanceTime::fromSeconds (s); }

    TempoMap randomMap (perf::Random& r)
    {
        std::vector<PerformanceTime> times { sec (r.between (0, 5)) };
        for (int i = 1 + r.below (60); i >= 0; --i) times.push_back ({ times.back().ns + sec (60.0 / r.between (30, 280)).ns });
        return *TempoMap::create (r.below (9) - 4, times, r.below (7) == 6 ? Meter { 6, 8 } : Meter { 2 + r.below (6) });
    }

    struct Accuracy { double worstBeat = 0.0, worstTempo = 0.0, biggestJump = 0.0; TempoAnalysisResult result; };

    Accuracy measure (perf::TempoCurve curve, double sd, int bars = 16)
    {
        perf::Player player (curve, 1.0, sd, 42);
        perf::playSong (player, bars);
        Accuracy a { 0, 0, 0, analyseTempo (extractNotes (player.events()), { 4 }) };

        for (int b = 0; b < bars * 4; ++b)
        {
            const auto t = player.timeOf (b);
            a.worstBeat = std::max (a.worstBeat, std::abs (a.result.map.beatAt (sec (t)).beats - b));
            a.worstTempo = std::max (a.worstTempo, std::abs (a.result.map.bpmAt (sec (player.timeOf (b + 0.5))) / curve (b + 0.5) - 1.0));
        }

        const auto events = a.result.map.tempoEvents();
        for (std::size_t i = 1; i < events.size(); ++i)
            a.biggestJump = std::max (a.biggestJump, std::abs (events[i].bpm / events[i - 1].bpm - 1.0));
        return a;
    }
}

TEST ("tempo map: time and beat convert back and forth (property)")
{
    perf::Random r (1);
    for (int i = 0; i < 300; ++i)
    {
        const auto map = randomMap (r);
        PerformanceTime previous { -20'000'000'000 };

        for (int k = 0; k < 60; ++k)
        {
            const PerformanceTime t { previous.ns + 1 + static_cast<std::int64_t> (r.uniform() * 1.5e9) };
            CHECK (std::abs (map.timeAt (map.beatAt (t)).ns - t.ns) <= 1);
            CHECK (map.beatAt (t) > map.beatAt (previous));
            previous = t;
        }
    }
}

TEST ("tempo map: bar positions, including pickups")
{
    const auto map = TempoMap::constant (120, sec (1), { 3 });
    CHECK (map.barPositionOf ({ 0.0 }).bar == 1 && map.barPositionOf ({ 0.0 }).beatInBar == 1);
    CHECK (map.barPositionOf ({ 5.5 }).bar == 2 && map.barPositionOf ({ 5.5 }).beatInBar == 3 && map.barPositionOf ({ 5.5 }).fraction == 0.5);
    CHECK (map.barPositionOf ({ -1.0 }).bar == 0 && map.barPositionOf ({ -1.0 }).beatInBar == 3);
}

TEST ("tempo map: rejects invalid beats")
{
    CHECK (! TempoMap::create (0, {}, { 4 }));
    CHECK (! TempoMap::create (0, { sec (1) }, { 4 }));
    CHECK (! TempoMap::create (0, { sec (1), sec (1) }, { 4 }));
    CHECK (! TempoMap::create (0, { sec (2), sec (1) }, { 4 }));
    CHECK (! TempoMap::create (0, { sec (0), sec (30) }, { 4 }));
    CHECK (! TempoMap::create (0, { sec (0), sec (1) }, { 0 }));
    CHECK (! TempoMap::create (std::int64_t { 1 } << 60, { sec (0), sec (1) }, { 4 }));
    CHECK (! TempoMap::create (0, { { INT64_MIN }, { INT64_MAX } }, { 4 }));
}

TEST ("tempo edits: result is valid and unrelated beats stay put (property)")
{
    perf::Random r (2);
    for (int i = 0; i < 300; ++i)
    {
        const auto map = randomMap (r);
        const auto beat = map.firstBeat() + r.below (static_cast<int> (map.beatTimes().size()));

        if (const auto moved = tempo_edit::moveBeat (map, beat, { map.timeAt ({ static_cast<double> (beat) }).ns + 10'000'000 }))
            for (auto b = map.firstBeat(); b <= map.lastBeat(); ++b)
                CHECK ((moved->timeAt ({ static_cast<double> (b) }) == map.timeAt ({ static_cast<double> (b) })) == (b != beat));

        if (const auto doubled = tempo_edit::doubleTempo (map))
            CHECK (tempo_edit::halveTempo (*doubled) == map);

        if (const auto bar = tempo_edit::startBarAt (map, beat))
        {
            CHECK (bar->beatTimes() == map.beatTimes());
            CHECK (bar->barPositionOf (bar->beatAt ({ map.beatTimes()[static_cast<std::size_t> (beat - map.firstBeat())].ns + 1000 })).beatInBar == 1);
        }

        const auto between = PerformanceTime { (map.beatTimes()[0].ns + map.beatTimes()[1].ns) / 2 };
        if (const auto inserted = tempo_edit::insertBeat (map, between))
            CHECK (tempo_edit::removeBeat (*inserted, map.firstBeat() + 1) == map);
    }

    const auto map = TempoMap::constant (120, {}, { 4 });
    CHECK (! tempo_edit::moveBeat (map, 0, sec (9)));
    CHECK (! tempo_edit::moveBeat (map, 99, sec (9)));
    CHECK (! tempo_edit::removeBeat (map, 0));
}

TEST ("tempo analysis: steady playing")
{
    for (const auto bpm : { 72.0, 90.0, 120.0, 145.0 })
        for (const auto sd : { 0.0, 0.012, 0.02 })
        {
            const auto a = measure ([=] (double) { return bpm; }, sd);
            CHECK_MSG (a.result.known, bpm);
            CHECK_MSG (a.worstBeat < 0.08, a.worstBeat);
            CHECK_MSG (a.worstTempo < 0.03, a.worstTempo);
        }
}

TEST ("tempo analysis: follows accelerando and ritardando without unexplained jumps")
{
    const std::vector<perf::TempoCurve> curves {
        [] (double b) { return 80.0 + 60.0 * std::clamp (b / 64.0, 0.0, 1.0); },
        [] (double b) { return 130.0 - 60.0 * std::clamp ((b - 32.0) / 32.0, 0.0, 1.0); },
        [] (double b) { return 90.0 + 60.0 * std::clamp ((b - 24.0) / 16.0, 0.0, 1.0); } };

    for (const auto& c : curves)
        for (const auto sd : { 0.0, 0.015 })
        {
            const auto a = measure (c, sd);
            CHECK (a.result.known);
            CHECK_MSG (a.worstBeat < 0.08, a.worstBeat);
            CHECK_MSG (a.worstTempo < 0.06, a.worstTempo);
            CHECK_MSG (a.biggestJump < 0.06, a.biggestJump);
        }
}

TEST ("tempo analysis: follows rubato")
{
    const auto a = measure ([] (double b) { return 100.0 + 15.0 * std::sin (b * 6.283185 / 16.0); }, 0.012);
    CHECK (a.result.known);
    CHECK_MSG (a.worstBeat < 0.08, a.worstBeat);
    CHECK_MSG (a.worstTempo < 0.12, a.worstTempo);
}

TEST ("tempo analysis: coasts through rests")
{
    perf::Player p ([] (double) { return 110.0; }, 0.5, 0.008, 3);
    for (int b = 0; b < 48; ++b)
        if (b < 20 || b >= 28) p.note (b, 0.9, 60 + b % 5, 90);
    const auto r = analyseTempo (extractNotes (p.events()), { 4 });
    CHECK (r.known);
    const auto beats = r.map.beatAt (sec (p.timeOf (40))).beats - r.map.beatAt (sec (p.timeOf (8))).beats;
    CHECK_MSG (std::abs (beats - 32.0) < 0.1, beats);
}

TEST ("tempo analysis: halftime and long chords keep the pulse")
{
    // Eight bars in quarters, sixteen bars that breathe on fewer and fewer notes, and four bars in quarters again.
    for (const auto bpm : { 92.0, 120.0, 134.0 })
        for (const auto sd : { 0.0, 0.012 })
        {
            const auto p = perf::halftime (bpm, sd);
            const auto r = analyseTempo (extractNotes (p.events()), { 4 });
            CHECK (r.known);
            double worst = 0.0;
            for (const auto& e : r.map.tempoEvents()) worst = std::max (worst, std::abs (e.bpm / bpm - 1.0));
            CHECK_MSG (worst < 0.12, std::to_string (bpm) + " " + std::to_string (worst));
            const auto beats = r.map.beatAt (sec (p.timeOf (110))).beats - r.map.beatAt (sec (p.timeOf (4))).beats;
            CHECK_MSG (std::abs (beats - 106.0) < 0.15, beats);
        }
}

TEST ("tempo analysis: double time, triplets and sextuplets keep the pulse")
{
    for (const auto bpm : { 92.0, 120.0, 134.0 })
        for (const auto sd : { 0.0, 0.012 })
        {
            const auto p = perf::doubletime (bpm, sd);
            const auto r = analyseTempo (extractNotes (p.events()), { 4 });
            CHECK (r.known);
            double worst = 0.0;
            for (int b = 0; b < 160; ++b) worst = std::max (worst, std::abs (r.map.beatAt (sec (p.timeOf (b))).beats - b));
            CHECK_MSG (worst < 0.1, std::to_string (bpm) + " " + std::to_string (worst));
        }
}

TEST ("tempo analysis: any mix of note values keeps the pulse, real slowing down and speeding up is followed")
{
    int wrong = 0;

    // The change happens in the four bars from beat 64 and stays.
    for (const auto change : { 0.0, -0.12, 0.15, -0.25 })
        for (const auto bpm : { 85.0, 120.0, 134.0, 150.0 })
            for (unsigned seed = 0; seed < 4; ++seed)
            {
                const auto p = perf::mixedValues ([=] (double b) { return bpm * (1.0 + 0.02 * std::sin (b / 7.0)) * (1.0 + change * std::clamp ((b - 64.0) / 16.0, 0.0, 1.0)); }, 0.01, seed, 112);
                const auto name = std::to_string (change) + " at " + std::to_string (bpm) + ", seed " + std::to_string (seed) + ": ";
                const auto r = analyseTempo (extractNotes (p.events()), { 4 });
                CHECK_MSG (r.known, name);
                const auto offset = std::round (r.map.beatAt (sec (p.timeOf (4))).beats) - 4.0;
                double worst = 0.0;
                for (int b = 0; b < 108; ++b) worst = std::max (worst, std::abs (r.map.beatAt (sec (p.timeOf (b))).beats - b - offset));
                if (change == 0.0) CHECK_MSG (worst < 0.25, name + std::to_string (worst));
                wrong += worst < 0.25 ? 0 : 1;
            }

    // Speeding up in the middle of triplets and long notes remains ambiguous now and then.
    CHECK_MSG (wrong <= 3, std::to_string (wrong) + " of 64");
}

TEST ("tempo analysis: random timing is unknown, not a confident guess")
{
    int known = 0;
    for (unsigned seed = 0; seed < 100; ++seed)
    {
        perf::Random r (seed);
        std::vector<Note> notes;
        double t = 1.0;
        for (int i = 0; i < 200; ++i)
        {
            t += 0.03 - 0.35 * std::log (1.0 - r.uniform());
            notes.push_back ({ sec (t), sec (t + 0.2), 40 + r.below (50), 30 + r.below (90), 0 });
        }
        known += analyseTempo (notes, { 4 }).known ? 1 : 0;
    }
    CHECK_MSG (known <= 5, known);
}

TEST ("tempo analysis: empty, tiny and extreme input")
{
    CHECK (! analyseTempo ({}, { 4 }).known);
    CHECK (! analyseTempo ({ { sec (1), sec (2), 60, 90, 0 } }, { 4 }).known);
    CHECK (! analyseTempo (std::vector<Note> (500, { sec (1), sec (2), 60, 90, 0 }), { 4 }).known);

    std::vector<Note> dense;
    for (int i = 0; i < 100'000; ++i) dense.push_back ({ { i * 500'000ll }, { i * 500'000ll + 400'000 }, i % 128, 1 + i % 127, 0 });
    const auto r = analyseTempo (dense, { 4 });
    CHECK (r.map.beatTimes().size() >= 2);
}

TEST ("tempo analysis: identical input gives identical output")
{
    const auto a = measure ([] (double b) { return 100.0 + b * 0.3; }, 0.015), b = measure ([] (double x) { return 100.0 + x * 0.3; }, 0.015);
    CHECK (a.result.map == b.result.map);
    CHECK (a.result.beatConfidence == b.result.beatConfidence);
    CHECK (a.result.beatConfidence.size() == a.result.map.beatTimes().size());
}

TEST ("tempo analysis: 6/8 is felt in two, not in six")
{
    for (const auto bpm : { 50.0, 60.0, 76.0, 92.0 })
        for (const auto sd : { 0.0, 0.012 })
        {
            const auto curve = [=] (double b) { return bpm + b * 0.1; };
            perf::Player p (curve, 1.0, sd, 5);

            for (int bar = 0; bar < 24; ++bar)
            {
                p.note (bar * 2.0, 0.9, 41 + bar % 3, 104);
                p.note (bar * 2.0 + 1.0, 0.9, 48, 82);
                for (int i = 0; i < 6; ++i) p.note (bar * 2.0 + i / 3.0, 0.3, 60 + (i * 4) % 9, i % 3 == 0 ? 84 : 62);
            }

            const auto r = analyseTempo (extractNotes (p.events()), { 6, 8 });
            CHECK_MSG (r.known, bpm);
            double worst = 0.0;
            for (int b = 0; b < 48; ++b) worst = std::max (worst, std::abs (r.map.beatAt (sec (p.timeOf (b))).beats - b));
            CHECK_MSG (worst < 0.08, std::to_string (bpm) + " " + std::to_string (worst));
        }
}

TEST ("meter: only supported meters are accepted")
{
    const std::vector<PerformanceTime> beats { sec (0), sec (1), sec (2) };
    CHECK (TempoMap::create (0, beats, { 6, 8 })->barPositionOf ({ 2.0 }).bar == 2);
    CHECK (TempoMap::create (0, beats, { 6, 4 })->barPositionOf ({ 2.0 }).bar == 1);
    for (const auto m : { Meter { 8, 4 }, Meter { 7, 8 }, Meter { 4, 2 }, Meter { 6, 0 } }) CHECK (! TempoMap::create (0, beats, m));
}

TEST ("tempo map: the calm tempo ignores wobble and follows real change")
{
    // 120 BPM with every other beat 15 ms late, then 32 beats that slow down to 100.
    std::vector<PerformanceTime> times;
    double t = 0.0;
    for (int b = 0; b < 96; ++b)
    {
        times.push_back (sec (t + (b % 2 == 0 ? 0.0 : 0.015)));
        t += 60.0 / (120.0 - 20.0 * std::clamp ((b - 48) / 32.0, 0.0, 1.0));
    }

    const auto map = *TempoMap::create (0, times, { 4 });
    for (int b = 0; b < 40; ++b) CHECK_MSG (std::abs (map.calmBpmAt (times[static_cast<std::size_t> (b)]) - 120.0) < 1.5, map.calmBpmAt (times[static_cast<std::size_t> (b)]));
    CHECK (std::abs (map.calmBpmAt (times[64]) - 110.0) < 1.5);
    CHECK (std::abs (map.calmBpmAt (times[95]) - 100.0) < 2.0);
    CHECK (std::abs (map.calmBpmAt (sec (-50.0)) - 120.0) < 1.5 && std::abs (map.calmBpmAt (sec (500.0)) - 100.0) < 2.0);
    CHECK (std::abs (TempoMap::constant (133.0, {}, { 4 }).calmBpmAt (sec (7.0)) - 133.0) < 0.01);
}
