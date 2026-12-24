#include "Performance.h"
#include "TestFramework.h"
#include "flow/Project.h"

using namespace flow;

namespace
{
    std::vector<MidiEvent> song()
    {
        perf::Player p ([] (double b) { return 100.0 + b * 0.2; }, 1.0, 0.012, 9);
        perf::playSong (p, 12);
        return p.events();
    }

    std::size_t findChord (const Interpretation& s, std::size_t skip)
    {
        for (std::size_t i = 0; i < s.markers.size(); ++i)
            if (s.markers[i].kind == MarkerKind::chord && skip-- == 0) return i;
        return s.markers.size();
    }
}

TEST ("project: whole analysis is deterministic and leaves the recording untouched")
{
    const auto events = song();
    const auto copy = events;
    const auto a = analyse (events, {}), b = analyse (events, {});
    CHECK (a == b);
    CHECK (events == copy);
    CHECK (a.tempoKnown && ! a.keys.empty() && a.keys[0].name == "C major");
}

TEST ("project: corrections survive re-analysis")
{
    const auto events = song();
    auto state = analyse (events, {});

    const auto corrected = findChord (state, 1), removed = findChord (state, 3);
    const auto correctedTime = state.markers[corrected].time, removedTime = state.markers[removed].time;
    state = marker_edit::remove (state, removed);
    state = marker_edit::relabel (state, corrected, "Am9");
    state = marker_edit::add (state, MarkerKind::section, PerformanceTime::fromSeconds (6), "Chorus");
    state.userKey = "A minor";
    state.tempoMap = *tempo_edit::halveTempo (state.tempoMap);
    state.tempoIsUserEdited = true;
    state.beatConfidence.clear();

    const auto again = analyse (events, state);
    const auto has = [&] (MarkerKind kind, PerformanceTime t, const std::string& label)
    {
        return std::any_of (again.markers.begin(), again.markers.end(), [&] (const auto& m) { return m.kind == kind && m.time == t && m.label == label && m.source == MarkerSource::user; });
    };

    CHECK (again.tempoMap == state.tempoMap);
    CHECK (again.userKey == "A minor");
    CHECK (has (MarkerKind::chord, correctedTime, "Am9"));
    CHECK (has (MarkerKind::section, PerformanceTime::fromSeconds (6), "Chorus"));
    CHECK (std::none_of (again.markers.begin(), again.markers.end(), [&] (const auto& m) { return m.kind == MarkerKind::chord && m.time == removedTime; }));
}

TEST ("project: moving a marker does not leave a copy behind")
{
    const auto events = song();
    auto state = analyse (events, {});
    const auto i = findChord (state, 2);
    const auto from = state.markers[i].time;
    const auto count = state.markers.size();
    state = analyse (events, marker_edit::move (state, i, { from.ns + 400'000'000 }));
    CHECK (state.markers.size() == count);
    CHECK (std::none_of (state.markers.begin(), state.markers.end(), [&] (const auto& m) { return m.kind == MarkerKind::chord && m.time == from; }));
}

TEST ("project: undo and redo restore every edit exactly")
{
    Project project (song(), Interpretation {});
    project.replaceParts ({ { {}, {}, analyse (project.events(), {}) } });
    CHECK (! project.canUndo());

    std::vector<Interpretation> history { project.parts().front().interpretation };
    perf::Random r (4);
    for (int i = 0; i < 40; ++i)
    {
        auto s = project.parts().front().interpretation;
        const auto index = static_cast<std::size_t> (r.below (static_cast<int> (s.markers.size()) + 1));
        switch (r.below (3))
        {
            case 0:  s = marker_edit::add (s, MarkerKind::phrase, { r.below (30000) * 1'000'000ll }, std::to_string (i)); break;
            case 1:  s = marker_edit::remove (s, index); break;
            default: s = marker_edit::relabel (s, index, "X" + std::to_string (i)); break;
        }
        if (s == project.parts().front().interpretation) continue;
        project.edit ({ { {}, {}, s } });
        history.push_back (s);
    }

    for (auto k = history.size() - 1; k-- > 0;) { CHECK (project.undo()); CHECK (project.parts().front().interpretation == history[k]); }
    CHECK (! project.undo());
    for (std::size_t k = 1; k < history.size(); ++k) { CHECK (project.redo()); CHECK (project.parts().front().interpretation == history[k]); }
    CHECK (! project.redo());
}

TEST ("project: arbitrary MIDI never breaks the analysis (fuzz)")
{
    for (unsigned seed = 0; seed < 150; ++seed)
    {
        perf::Random r (seed);
        std::vector<MidiEvent> events;
        std::int64_t t = 0;
        const auto scale = std::pow (10.0, r.between (0, 9.6));

        for (int i = r.below (400); i > 0; --i)
        {
            t += static_cast<std::int64_t> (r.uniform() * scale);
            const std::array<std::uint8_t, 3> bytes { static_cast<std::uint8_t> (0x80 + r.below (0x70)), static_cast<std::uint8_t> (r.below (128)), static_cast<std::uint8_t> (r.below (128)) };
            const std::uint8_t size = (bytes[0] & 0xe0) == 0xc0 ? 2 : 3;
            if (isValidChannelMessage (bytes.data(), size)) events.push_back ({ { t }, bytes, size });
        }

        const auto s = analyse (events, {});
        for (const auto& m : s.markers) CHECK (m.confidence >= 0.0 && m.confidence <= 1.0);
        CHECK (s.tempoConfidence >= 0.0 && s.tempoConfidence <= 1.0);
        CHECK (s.beatConfidence.empty() || s.beatConfidence.size() == s.tempoMap.beatTimes().size());
    }
}
