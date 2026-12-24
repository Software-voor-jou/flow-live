#include "Performance.h"
#include "TestFramework.h"
#include "flow/MidiFileExport.h"

using namespace flow;

namespace
{
    /** Independent reader for verification only; MIDI import is not part of phase 1. */
    struct Reader
    {
        struct Event { std::int64_t tick; std::vector<std::uint8_t> bytes; };
        std::vector<std::vector<Event>> tracks;
        int division = 0;
        bool ok = true;

        explicit Reader (const std::vector<std::uint8_t>& d)
        {
            std::size_t p = 0;
            const auto number = [&] (int n) { std::uint32_t v = 0; while (n-- > 0) v = v << 8 | (p < d.size() ? d[p] : 0u), ++p; return v; };
            const auto variable = [&] { std::uint32_t v = 0; std::uint8_t b = 0; do { b = p < d.size() ? d[p] : std::uint8_t { 0 }; ++p; v = v << 7 | (b & 0x7fu); } while (b & 0x80); return v; };

            ok = number (4) == 0x4d546864 && number (4) == 6 && number (2) == 1;
            const auto count = number (2);
            division = static_cast<int> (number (2));

            for (std::uint32_t t = 0; ok && t < count; ++t)
            {
                ok = number (4) == 0x4d54726b;
                const auto size = number (4);
                const auto end = p + size;
                std::int64_t tick = 0;
                auto& track = tracks.emplace_back();
                bool ended = false;

                while (ok && p < end)
                {
                    tick += variable();
                    Event e { tick, { d[p++] } };
                    if (e.bytes[0] == 0xff)
                    {
                        e.bytes.push_back (d[p++]);
                        ended = e.bytes[1] == 0x2f;
                        for (auto n = variable(); n > 0; --n) e.bytes.push_back (d[p++]);
                    }
                    else
                        for (int n = (e.bytes[0] & 0xe0) == 0xc0 ? 1 : 2; n > 0; --n) e.bytes.push_back (d[p++]);
                    track.push_back (std::move (e));
                }
                ok = ok && ended && p == end;
            }
            ok = ok && p == d.size();
        }

        /** Clock time of a tick according to the tempo events in the file. */
        double seconds (std::int64_t tick) const
        {
            double t = 0.0, us = 500000.0;
            std::int64_t at = 0;
            for (const auto& e : tracks[0])
                if (e.bytes[0] == 0xff && e.bytes[1] == 0x51)
                {
                    if (e.tick >= tick) break;
                    t += static_cast<double> (e.tick - at) / division * us * 1e-6;
                    at = e.tick;
                    us = e.bytes[2] * 65536.0 + e.bytes[3] * 256.0 + e.bytes[4];
                }
            return t + static_cast<double> (tick - at) / division * us * 1e-6;
        }
    };

    int count (const Reader& r, std::uint8_t type) { int n = 0; for (const auto& e : r.tracks[0]) n += e.bytes[0] == 0xff && e.bytes[1] == type; return n; }
}

TEST ("midi file: played timing survives export through changing tempo")
{
    for (const auto offset : { 0.0, 0.7, 25.0 })
    {
        perf::Player p ([] (double b) { return 100.0 + 25.0 * std::sin (b / 9.0); }, offset, 0.015, 6);
        perf::playSong (p, 40);
        const auto events = p.events();
        const auto state = analyse (events, {});
        CHECK (state.tempoKnown);
        const Reader file (exportMidiFile (events, { { {}, {}, state } }));
        CHECK (file.ok && file.division == 960 && file.tracks.size() == 2);

        std::vector<Reader::Event> notes;
        for (const auto& e : file.tracks[1]) if (e.bytes[0] != 0xff) notes.push_back (e);
        CHECK (notes.size() == events.size());

        double worst = 0.0;
        for (std::size_t i = 0; i < std::min (notes.size(), events.size()); ++i)
        {
            CHECK (std::equal (notes[i].bytes.begin(), notes[i].bytes.end(), events[i].bytes.begin()));
            const auto expected = events[i].time.seconds() - events[0].time.seconds();
            worst = std::max (worst, std::abs (file.seconds (notes[i].tick) - file.seconds (notes[0].tick) - expected));
        }
        CHECK_MSG (worst < 0.001, worst);
        CHECK (notes[0].tick < 4 * 960);
    }
}

TEST ("midi file: tempo events sit on the intended beats")
{
    const auto t = [] (double s) { return PerformanceTime::fromSeconds (s); };
    Interpretation s;
    s.tempoMap = *TempoMap::create (0, { t (0), t (0.5), t (1.0), t (1.5), t (2.0), t (3.0), t (4.0) }, { 4 });
    const Reader file (exportMidiFile ({ { t (0), { 0x90, 60, 90 }, 3 }, { t (3.5), { 0x80, 60, 0 }, 3 } }, { { {}, {}, s } }));
    std::vector<std::pair<std::int64_t, int>> tempi;
    for (const auto& e : file.tracks[0])
        if (e.bytes[1] == 0x51) tempi.emplace_back (e.tick, e.bytes[2] << 16 | e.bytes[3] << 8 | e.bytes[4]);
    CHECK (tempi == (std::vector<std::pair<std::int64_t, int>> { { 0, 500000 }, { 4 * 960, 1000000 } }));
}

TEST ("midi file: channels, markers, hanging notes, meter and empty input")
{
    const auto t = [] (double s) { return PerformanceTime::fromSeconds (s); };
    Interpretation s;
    s.tempoMap = TempoMap::constant (120, {}, { 3 });
    s = marker_edit::add (s, MarkerKind::chord, t (1), "Dm");
    const Reader file (exportMidiFile ({ { t (0), { 0x90, 60, 90 }, 3 }, { t (1), { 0xc5, 9, 0 }, 2 }, { t (2), { 0x95, 61, 90 }, 3 } }, { { {}, {}, s } }));
    CHECK (file.ok && file.tracks.size() == 3 && count (file, 0x06) == 1);
    CHECK (file.tracks[0][1].bytes[1] == 0x58 && file.tracks[0][1].bytes[2] == 3);
    int offs = 0;
    for (const auto& track : file.tracks) for (const auto& e : track) offs += (e.bytes[0] & 0xf0) == 0x80;
    CHECK (offs == 2);
    CHECK (exportMidiFile ({}, { { {}, {}, s } }).empty());
}

TEST ("midi file: 6/8 has its own time signature, and tempo per quarter note")
{
    const auto t = [] (double s) { return PerformanceTime::fromSeconds (s); };
    Interpretation s;
    s.tempoMap = *TempoMap::create (0, { t (0), t (0.9), t (1.8), t (2.7), t (3.6) }, { 6, 8 });
    const Reader file (exportMidiFile ({ { t (0), { 0x90, 60, 90 }, 3 }, { t (1.8), { 0x90, 62, 90 }, 3 }, { t (3.0), { 0x80, 62, 0 }, 3 } }, { { {}, {}, s } }));
    CHECK (file.ok);
    CHECK (file.tracks[0][1].bytes == (std::vector<std::uint8_t> { 0xff, 0x58, 6, 3, 36, 8 }));
    CHECK (file.tracks[0][2].bytes == (std::vector<std::uint8_t> { 0xff, 0x51, 0x09, 0x27, 0xc0 }));   // 600000 us
    CHECK (file.tracks[1][2].tick == 2880);                                                              // one bar of 6/8
    CHECK (std::abs (file.seconds (2880) - 1.8) < 1e-6);
}

TEST ("midi file: every part starts on a bar line, and timing survives the borders")
{
    const auto t = [] (double s) { return PerformanceTime::fromSeconds (s); };
    perf::Player a ([] (double) { return 100.0; }, 0.0, 0.01, 3), b ([] (double) { return 140.0; }, 0.6 * 33.0, 0.01, 4);
    perf::playSong (a, 8);
    perf::playSong (b, 8);
    auto events = a.events();
    const auto more = b.events();
    events.insert (events.end(), more.begin(), more.end());
    std::stable_sort (events.begin(), events.end(), [] (const auto& x, const auto& y) { return x.time < y.time; });

    // 33 beats before the border: eight bars and one loose beat. The first note is a few ms early, so an empty bar precedes it.
    const auto notes = extractNotes (events);
    const auto parts = analyseParts (notes, *part_edit::startAt (Parts (1), notes, t (0.6 * 33.0)));
    const Reader file (exportMidiFile (events, parts));
    CHECK (file.ok);

    std::vector<std::pair<std::int64_t, int>> meters;
    std::vector<std::int64_t> starts;
    for (const auto& e : file.tracks[0])
    {
        if (e.bytes[1] == 0x58) meters.emplace_back (e.tick, e.bytes[2]);
        if (e.bytes[1] == 0x06 && std::string (e.bytes.begin() + 2, e.bytes.end()).starts_with ("Part")) starts.push_back (e.tick);
    }
    CHECK (starts == (std::vector<std::int64_t> { 0, 37 * 960 }));
    CHECK (meters == (std::vector<std::pair<std::int64_t, int>> { { 0, 4 }, { 36 * 960, 1 }, { 37 * 960, 4 } }));

    double worst = 0.0;
    std::size_t i = 0;
    const auto first = file.seconds (file.tracks[1][1].tick);
    for (const auto& e : file.tracks[1])
        if (e.bytes[0] != 0xff) { worst = std::max (worst, std::abs (file.seconds (e.tick) - first - (events[i].time.seconds() - events[0].time.seconds()))); ++i; }
    CHECK (i == events.size());
    CHECK_MSG (worst < 0.001, worst);
}
