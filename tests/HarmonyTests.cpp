#include "Performance.h"
#include "TestFramework.h"
#include "flow/HarmonyAnalysis.h"
#include "flow/StructureAnalysis.h"

using namespace flow;

namespace
{
    HarmonyGrid grid (int beats)
    {
        HarmonyGrid g;
        for (int i = 0; i <= beats; ++i) { g.beats.push_back ({ i * 500'000'000ll }); g.startsBar.push_back (i % 4 == 0); }
        return g;
    }

    void play (std::vector<Note>& notes, double beat, double length, std::vector<int> pitches, int velocity = 80)
    {
        for (const auto p : pitches)
            notes.push_back ({ PerformanceTime::fromSeconds (beat * 0.5), PerformanceTime::fromSeconds ((beat + length) * 0.5), p, velocity, 0 });
    }

    std::string labels (const std::vector<AnalysisMarker>& chords)
    {
        std::string s;
        for (const auto& c : chords) s += (s.empty() ? "" : " ") + (c.label.empty() ? std::string ("?") : c.label);
        return s;
    }
}

TEST ("harmony: every chord type on every root")
{
    const std::vector<std::pair<std::string, std::vector<int>>> types {
        { "", { 0, 4, 7 } }, { "m", { 0, 3, 7 } }, { "dim", { 0, 3, 6 } }, { "aug", { 0, 4, 8 } }, { "sus4", { 0, 5, 7 } }, { "sus2", { 0, 2, 7 } },
        { "7", { 0, 4, 7, 10 } }, { "maj7", { 0, 4, 7, 11 } }, { "m7", { 0, 3, 7, 10 } }, { "m7b5", { 0, 3, 6, 10 } }, { "dim7", { 0, 3, 6, 9 } }, { "7sus4", { 0, 5, 7, 10 } } };
    const std::vector<std::string> roots { "C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };

    for (const auto& [suffix, tones] : types)
        for (int root = 0; root < 12; ++root)
        {
            std::vector<Note> notes;
            std::vector<int> pitches { 36 + root };
            for (const auto t : tones) pitches.push_back (60 + root + t);
            play (notes, 0, 4, pitches);
            const auto chords = analyseHarmony (notes, grid (4)).chords;
            const auto expected = roots[static_cast<std::size_t> (root)] + suffix;
            CHECK_MSG (labels (chords) == expected, labels (chords) + " instead of " + expected);
        }
}

TEST ("harmony: known progression and key in all twelve keys, major and minor")
{
    const std::vector<std::string> roots { "C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    const auto name = [&] (int pc) { return roots[static_cast<std::size_t> (pc % 12)]; };

    for (int k = 0; k < 12; ++k)
    {
        std::vector<Note> major, minor;
        for (int round = 0; round < 2; ++round)
        {
            const auto b = round * 16.0;
            play (major, b, 4, { 48 + k, 60 + k, 64 + k, 67 + k });         // I
            play (major, b + 4, 4, { 41 + k, 60 + k, 65 + k, 69 + k });     // IV
            play (major, b + 8, 4, { 43 + k, 59 + k, 62 + k, 67 + k });     // V
            play (major, b + 12, 4, { 48 + k, 60 + k, 64 + k, 67 + k });    // I
            play (minor, b, 4, { 48 + k, 60 + k, 63 + k, 67 + k });         // i
            play (minor, b + 4, 4, { 41 + k, 60 + k, 65 + k, 68 + k });     // iv
            play (minor, b + 8, 4, { 43 + k, 59 + k, 62 + k, 67 + k });     // V
            play (minor, b + 12, 4, { 48 + k, 60 + k, 63 + k, 67 + k });    // i
        }

        const auto a = analyseHarmony (major, grid (32)), i = analyseHarmony (minor, grid (32));
        const auto loop = name (k) + " " + name (k + 5) + " " + name (k + 7);
        CHECK_MSG (labels (a.chords) == loop + " " + loop + " " + name (k), labels (a.chords));
        const auto minorLoop = name (k) + "m " + name (k + 5) + "m " + name (k + 7);
        CHECK_MSG (labels (i.chords) == minorLoop + " " + minorLoop + " " + name (k) + "m", labels (i.chords));
        CHECK (! a.keys.empty() && a.keys[0].name == name (k) + " major");
        CHECK (! i.keys.empty() && i.keys[0].name == name (k) + " minor");
    }
}

TEST ("harmony: broken chords")
{
    std::vector<Note> notes;
    const std::vector<std::vector<int>> chords { { 48, 55, 60, 64 }, { 45, 52, 57, 60 }, { 43, 50, 55, 59 } };
    for (int i = 0; i < 24; ++i) play (notes, i * 0.5, 0.5, { chords[static_cast<std::size_t> (i / 8)][static_cast<std::size_t> (i % 4)] });
    CHECK_MSG (labels (analyseHarmony (notes, grid (12)).chords) == "C Am G", labels (analyseHarmony (notes, grid (12)).chords));
}

TEST ("harmony: ambiguous material is unknown")
{
    std::vector<Note> single, cluster, chromatic;
    play (single, 0, 4, { 60 });
    play (cluster, 0, 4, { 60, 61, 62, 63, 64, 65 });
    for (int i = 0; i < 24; ++i) play (chromatic, i * 0.5, 0.5, { 60 + i % 12 });

    for (const auto* notes : { &single, &cluster, &chromatic })
    {
        const auto r = analyseHarmony (*notes, grid (12));
        CHECK_MSG (labels (r.chords) == "?", labels (r.chords));
        CHECK (r.keys.empty());
    }

    CHECK (analyseHarmony ({}, grid (4)).chords.empty());
    CHECK (analyseHarmony (single, {}).chords.empty());
}

TEST ("structure: a breathing space is a phrase boundary")
{
    std::vector<Note> notes;
    for (int i = 0; i < 12; ++i) play (notes, i, 0.9, { 60 + i % 5 });
    for (int i = 0; i < 12; ++i) play (notes, 15 + i, 0.9, { 60 + i % 5 });
    const auto m = analyseStructure (notes);
    CHECK (m.size() == 1 && m[0].kind == MarkerKind::phrase && m[0].time.ns == 7'500'000'000);
    CHECK (m.size() == 1 && m[0].confidence > 0.0 && m[0].confidence < 1.0);
}

TEST ("structure: a lasting change of texture is a section boundary")
{
    std::vector<Note> notes;
    for (int i = 0; i < 32; ++i) play (notes, i, 0.9, { 48 + i % 5 }, 50);
    for (int i = 0; i < 128; ++i) play (notes, 32 + i * 0.25, 0.2, { 66 + i % 6 }, 110);
    const auto m = analyseStructure (notes);
    CHECK (m.size() == 1 && m[0].kind == MarkerKind::section && std::abs (m[0].time.seconds() - 16.0) < 0.6);

    std::vector<Note> steady;
    for (int i = 0; i < 128; ++i) play (steady, i * 0.5, 0.4, { 60 + i % 6 });
    CHECK (analyseStructure (steady).empty());
    CHECK (analyseStructure ({}).empty());
}

TEST ("harmony: a fifth without a third is a power chord, unless the third follows")
{
    std::vector<Note> fifth, completed;
    play (fifth, 0, 4, { 50, 57, 62, 69 });
    play (completed, 0, 4, { 50, 57, 62, 69 });
    play (completed, 4, 4, { 50, 57, 62, 66 });
    CHECK_MSG (labels (analyseHarmony (fifth, grid (4)).chords) == "D5", labels (analyseHarmony (fifth, grid (4)).chords));
    CHECK_MSG (labels (analyseHarmony (completed, grid (8)).chords) == "D", labels (analyseHarmony (completed, grid (8)).chords));
}

TEST ("harmony: broken chords in 6/8, two beats to a bar")
{
    const std::vector<std::vector<int>> chords { { 57, 60, 64 }, { 57, 60, 65 }, { 55, 60, 64 }, { 55, 59, 62 } };
    const std::vector<int> bass { 45, 41, 48, 43 };
    std::vector<Note> notes;
    HarmonyGrid g;

    for (int bar = 0; bar <= 8; ++bar)
        for (int b = 0; b < 2; ++b) { g.beats.push_back ({ (bar * 2 + b) * 500'000'000ll }); g.startsBar.push_back (b == 0); }

    for (int bar = 0; bar < 8; ++bar)
    {
        const auto k = static_cast<std::size_t> (bar % 4);
        play (notes, bar * 2, 0.9, { bass[k] }, 104);
        for (int i = 0; i < 6; ++i) play (notes, bar * 2 + i / 3.0, 0.3, { chords[k][static_cast<std::size_t> (i % 3)] + (i > 2 ? 12 : 0) }, i % 3 == 0 ? 86 : 64);
    }

    CHECK_MSG (labels (analyseHarmony (notes, g).chords) == "Am F C G Am F C G", labels (analyseHarmony (notes, g).chords));
}

TEST ("harmony: a moving bass under a held chord is named")
{
    std::vector<Note> notes;
    const std::vector<int> bass { 50, 49, 48, 54, 52 };
    for (std::size_t bar = 0; bar < bass.size(); ++bar) play (notes, static_cast<double> (bar) * 4.0, 4, { bass[bar], 62, 66, 69 });
    CHECK_MSG (labels (analyseHarmony (notes, grid (20)).chords) == "D D/C# D/C D/F# D/E", labels (analyseHarmony (notes, grid (20)).chords));
}
