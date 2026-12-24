#include "flow/HarmonyAnalysis.h"

#include <algorithm>
#include <array>
#include <numeric>

namespace flow
{

namespace
{
    using Chroma = std::array<double, 12>;

    constexpr std::array<const char*, 12> pitchNames { "C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };

    struct ChordType { const char* suffix; std::array<int, 4> tones; int size; double complexity; };

    constexpr std::array<ChordType, 13> chordTypes { {
        { "",     { 0, 4, 7, 0 },   3, 0.0 },  { "m",    { 0, 3, 7, 0 },   3, 0.0 },
        { "dim",  { 0, 3, 6, 0 },   3, 0.05 }, { "aug",  { 0, 4, 8, 0 },   3, 0.05 },
        { "sus2", { 0, 2, 7, 0 },   3, 0.08 }, { "sus4", { 0, 5, 7, 0 },   3, 0.08 },
        { "7",    { 0, 4, 7, 10 },  4, 0.05 }, { "maj7", { 0, 4, 7, 11 },  4, 0.05 },
        { "m7",   { 0, 3, 7, 10 },  4, 0.05 }, { "m7b5", { 0, 3, 6, 10 },  4, 0.05 },
        { "dim7", { 0, 3, 6, 9 },   4, 0.05 }, { "5",    { 0, 7, 0, 0 },   2, 0.15 },
        { "7sus4", { 0, 5, 7, 10 }, 4, 0.17 } } };

    constexpr std::size_t numChords = chordTypes.size() * 12;
    constexpr std::size_t firstPowerChord = std::size_t { 11 } * 12;            // index of "5" in chordTypes
    static_assert (chordTypes[firstPowerChord / 12].size == 2);
    constexpr std::size_t unknownChord = numChords;
    constexpr std::size_t numStates = numChords + 1;
    constexpr double unknownScore = 0.45;
    constexpr double changeAtBar = 0.30, changeInBar = 0.60;    // chords usually change with the bar
    constexpr double sameBar = 0.50, otherBar = 0.10;           // how much a neighbouring beat helps
    constexpr double offBeat = 0.50;                            // passing notes say less about the chord
    constexpr int middleC = 60;                                 // lower notes can be a bass
    constexpr int noBass = -1;
    constexpr double minCertainty = 0.35;                       // below this a chord is called unknown
    constexpr double present = 0.04;            // share of the sound below which a tone does not count

    struct Segment
    {
        Chroma chroma {};
        Chroma aboveBass {};            ///< The same without the bass note and a fifth played on it.
        int lowest = 128;
        double weight = 0.0;

        void add (const Segment& other)
        {
            for (std::size_t p = 0; p < 12; ++p)
            {
                chroma[p] += other.chroma[p];
                aboveBass[p] += other.aboveBass[p];
            }

            weight += other.weight;
            lowest = std::min (lowest, other.lowest);
        }
    };

    double addSound (Segment& s, const Note& n, double seconds, double importance = 1.0)
    {
        const auto w = importance * seconds * (0.3 + 0.7 * n.velocity / 127.0);
        s.chroma[static_cast<std::size_t> (n.pitch % 12)] += w;
        s.weight += w;
        s.lowest = std::min (s.lowest, n.pitch);
        return w;
    }

    std::vector<Segment> soundPerSegment (const std::vector<Note>& notes, const std::vector<PerformanceTime>& boundaries)
    {
        std::vector<Segment> segments (boundaries.size() - 1);
        std::vector<std::array<double, 128>> keys (segments.size());

        for (const auto& n : notes)
        {
            // Notes slightly ahead of a beat belong to it, so they start counting at the next segment.
            const auto it = std::upper_bound (boundaries.begin(), boundaries.end(), PerformanceTime { n.start.ns + 40'000'000 });
            auto i = it == boundaries.begin() ? std::size_t { 0 } : static_cast<std::size_t> (it - boundaries.begin() - 1);

            auto importance = 1.0;

            if (i < segments.size())
            {
                const auto position = static_cast<double> (n.start.ns - boundaries[i].ns) / static_cast<double> (boundaries[i + 1].ns - boundaries[i].ns);
                importance = position > 0.2 ? offBeat : 1.0;
            }

            // Long pedal tones fade; after three seconds they say little about the current chord.
            const auto end = std::min (n.end.ns, n.start.ns + 3'000'000'000);

            for (auto first = true; i < segments.size() && (first || boundaries[i].ns < end); ++i, first = false)
            {
                const auto overlap = std::min (end, boundaries[i + 1].ns) - std::max (n.start.ns, boundaries[i].ns);
                const auto seconds = std::max (first ? 0.05 : 0.0, static_cast<double> (overlap) * 1.0e-9);

                if (seconds >= 0.05)
                    keys[i][static_cast<std::size_t> (n.pitch)] += addSound (segments[i], n, seconds, importance);
            }
        }

        for (std::size_t i = 0; i < segments.size(); ++i)
            for (std::size_t pitch = 0; pitch < 128; ++pitch)
            {
                const auto aboveLowest = static_cast<int> (pitch) - segments[i].lowest;
                const auto belongsToBass = aboveLowest == 0 || (aboveLowest == 7 && pitch < middleC);
                if (! belongsToBass) segments[i].aboveBass[pitch % 12] += keys[i][pitch];
            }

        return segments;
    }

    bool isPowerChord (std::size_t chord) { return chord < numChords && chordTypes[chord / 12].size == 2; }

    std::array<double, numStates> chordScores (const Segment& s)
    {
        std::array<double, numStates> scores {};

        if (s.weight <= 0.0)
            return scores;

        for (std::size_t c = 0; c < numChords; ++c)
        {
            const auto& type = chordTypes[c / 12];
            const auto root = c % 12;
            double inside = 0.0;
            int missing = 0;

            for (int t = 0; t < type.size; ++t)
            {
                const auto share = s.chroma[(root + static_cast<std::size_t> (type.tones[static_cast<std::size_t> (t)])) % 12] / s.weight;
                inside += share;
                missing += share < present ? 1 : 0;
            }

            const auto bassIsRoot = static_cast<std::size_t> (s.lowest % 12) == root;
            scores[c] = inside - (1.0 - inside) - 0.22 * missing - type.complexity + (bassIsRoot ? 0.12 : 0.0);
        }

        scores[unknownChord] = unknownScore;
        return scores;
    }

    int distinctTones (const Segment& s)
    {
        return static_cast<int> (std::count_if (s.chroma.begin(), s.chroma.end(), [&] (double v) { return s.weight > 0.0 && v / s.weight >= present; }));
    }

    /** The bass pitch class that rules each bar, or the last one known. */
    std::vector<int> bassPerSegment (const std::vector<Segment>& segments, const std::vector<bool>& startsBar)
    {
        std::vector<int> result (segments.size(), noBass);
        auto current = noBass;

        for (std::size_t i = 0; i < segments.size();)
        {
            auto end = i + 1;
            while (end < segments.size() && ! startsBar[end]) ++end;

            std::array<int, 12> votes {};
            int heard = 0;

            for (auto k = i; k < end; ++k)
                if (segments[k].weight > 0.0 && segments[k].lowest < middleC)
                {
                    ++votes[static_cast<std::size_t> (segments[k].lowest % 12)];
                    ++heard;
                }

            const auto most = std::max_element (votes.begin(), votes.end());
            if (heard > 0 && *most * 5 >= heard * 3) current = static_cast<int> (most - votes.begin());

            std::fill (result.begin() + static_cast<std::ptrdiff_t> (i), result.begin() + static_cast<std::ptrdiff_t> (end), current);
            i = end;
        }

        return result;
    }

    struct ChordName { std::string label; double confidence = 0.0; };

    std::string bassSuffix (std::size_t root, int bass)
    {
        constexpr std::array<const char*, 12> sharpNames { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        if (bass == noBass || static_cast<std::size_t> (bass) == root) return {};

        // A major third or seventh in the bass is a raised step: A/C#, not A/Db.
        const auto pitch = static_cast<std::size_t> (bass);
        const auto interval = (pitch + 12 - root) % 12;
        return std::string ("/") + (interval == 4 || interval == 11 ? sharpNames : pitchNames)[pitch];
    }

    double certainty (const std::array<double, numStates>& scores, std::size_t chord)
    {
        double total = 0.0;
        for (const auto v : scores) total += std::exp ((v - scores[chord]) / 0.10);
        return 1.0 / total;
    }

    ChordName nameChord (const Segment& region, std::size_t chord, int bass)
    {
        const auto enoughTones = [] (const Segment& s, std::size_t c) { return distinctTones (s) >= (isPowerChord (c) ? 2 : 3); };

        if (chord != unknownChord && enoughTones (region, chord))
        {
            auto scores = chordScores (region);

            // Preferring full chords is a matter of naming, not of doubt about what sounded.
            if (isPowerChord (chord)) scores[chord] += chordTypes[chord / 12].complexity;

            if (const auto confidence = certainty (scores, chord); confidence >= minCertainty)
            {
                const auto& type = chordTypes[chord / 12];
                const auto root = chord % 12;
                std::string suffix = type.suffix;

                // A seventh that is only in the bass is named there: D/C instead of D7/C.
                const auto seventh = type.size == 4 ? static_cast<int> ((root + static_cast<std::size_t> (type.tones[3])) % 12) : noBass;
                if (seventh != noBass && seventh == bass && region.aboveBass[static_cast<std::size_t> (seventh)] < present * region.weight)
                    suffix = suffix == "7" || suffix == "maj7" ? "" : suffix == "m7" ? "m" : suffix;

                return { pitchNames[root] + suffix + bassSuffix (root, bass), confidence };
            }
        }

        // The third comes later in the same chord: name what is there so far.
        if (chord != unknownChord && ! isPowerChord (chord) && distinctTones (region) == 2)
            return nameChord (region, firstPowerChord + chord % 12, bass);

        // A clear chord over a foreign bass note.
        if (bass == noBass)
            return {};

        Segment above;
        above.chroma = region.aboveBass;
        above.weight = std::accumulate (above.chroma.begin(), above.chroma.end(), 0.0);
        above.lowest = noBass;
        if (above.weight <= 0.0) return {};

        const auto scores = chordScores (above);
        const auto best = static_cast<std::size_t> (std::max_element (scores.begin(), scores.end()) - scores.begin());
        const auto confidence = certainty (scores, best);

        if (best == unknownChord || ! enoughTones (above, best) || confidence < minCertainty)
            return {};

        // With a bass that does not belong to it, only a complete chord is convincing.
        const auto& type = chordTypes[best / 12];
        for (int t = 0; t < type.size; ++t)
            if (above.chroma[(best + static_cast<std::size_t> (type.tones[static_cast<std::size_t> (t)])) % 12] < present * above.weight)
                return {};

        return { std::string (pitchNames[best % 12]) + chordTypes[best / 12].suffix + bassSuffix (best % 12, bass), confidence };
    }

    std::vector<AnalysisMarker> findChords (const std::vector<Note>& notes, const HarmonyGrid& grid)
    {
        const auto& boundaries = grid.beats;
        auto segments = soundPerSegment (notes, boundaries);
        const auto n = segments.size();
        std::vector<std::array<std::uint8_t, numStates>> back (n);
        std::array<double, numStates> scores {};

        // A bass note stays in the ear for the rest of the bar, also when it is played short.
        for (std::size_t i = 1; i < n; ++i)
            if (! grid.startsBar[i] && segments[i].weight > 0.0 && segments[i - 1].lowest < segments[i].lowest - 9)
                segments[i].lowest = segments[i - 1].lowest;

        for (std::size_t i = 0; i < n; ++i)
        {
            // Neighbouring beats help to complete broken chords, above all within the same bar.
            auto context = segments[i];

            for (const auto k : { i - 1, i + 1 })
                if (k < n && segments[i].weight > 0.0)
                {
                    const auto share = grid.startsBar[std::max (i, k)] ? otherBar : sameBar;

                    for (std::size_t p = 0; p < 12; ++p)
                    {
                        context.chroma[p] += share * segments[k].chroma[p];
                        context.weight += share * segments[k].chroma[p];
                    }
                }

            const auto emission = chordScores (context);
            const auto bestPrevious = static_cast<std::size_t> (std::max_element (scores.begin(), scores.end()) - scores.begin());
            const auto changed = scores[bestPrevious] - (grid.startsBar[i] ? changeAtBar : changeInBar);

            for (std::size_t s = 0; s < numStates; ++s)
            {
                const auto stay = scores[s] >= changed;
                back[i][s] = static_cast<std::uint8_t> (stay ? s : bestPrevious);
                scores[s] = (stay ? scores[s] : changed) + emission[s];
            }
        }

        std::vector<std::size_t> path (n);
        auto state = static_cast<std::size_t> (std::max_element (scores.begin(), scores.end()) - scores.begin());

        for (std::size_t i = n; i-- > 0;)
        {
            path[i] = state;
            state = back[i][state];
        }

        const auto bass = bassPerSegment (segments, grid.startsBar);
        std::vector<AnalysisMarker> chords;

        for (std::size_t i = 0; i < n;)
        {
            // One chord over one bass note.
            Segment region;
            auto end = i;
            for (; end < n && path[end] == path[i] && bass[end] == bass[i]; ++end)
                region.add (segments[end]);

            const auto name = nameChord (region, path[i], bass[i]);

            if (region.weight > 0.0 && (chords.empty() || chords.back().label != name.label))
                chords.push_back ({ MarkerKind::chord, boundaries[i], name.label, name.confidence, MarkerSource::automatic });

            i = end;
        }

        return chords;
    }

    std::vector<KeyHypothesis> findKeys (const std::vector<Note>& notes)
    {
        // Temperley's revision of the Krumhansl-Kessler key profiles.
        constexpr Chroma major { 5.0, 2.0, 3.5, 2.0, 4.5, 4.0, 2.0, 4.5, 2.0, 3.5, 1.5, 4.0 };
        constexpr Chroma minor { 5.0, 2.0, 3.5, 4.5, 2.0, 4.0, 2.0, 4.5, 3.5, 2.0, 1.5, 4.0 };

        Segment sound;
        for (const auto& n : notes)
            addSound (sound, n, std::clamp (static_cast<double> (n.end.ns - n.start.ns) * 1.0e-9, 0.05, 2.0));

        if (notes.size() < 8 || distinctTones (sound) < 5)
            return {};

        const auto correlate = [&] (const Chroma& profile, std::size_t root)
        {
            const auto meanP = std::accumulate (profile.begin(), profile.end(), 0.0) / 12.0;
            const auto meanC = sound.weight / 12.0;
            double pc = 0.0, pp = 0.0, cc = 0.0;

            for (std::size_t i = 0; i < 12; ++i)
            {
                const auto p = profile[i] - meanP, c = sound.chroma[(i + root) % 12] - meanC;
                pc += p * c;  pp += p * p;  cc += c * c;
            }

            return cc > 0.0 ? pc / std::sqrt (pp * cc) : 0.0;
        };

        std::vector<std::pair<double, std::size_t>> ranked;
        for (std::size_t k = 0; k < 24; ++k)
            ranked.emplace_back (correlate (k < 12 ? major : minor, k % 12), k);

        std::stable_sort (ranked.begin(), ranked.end(), [] (const auto& a, const auto& b) { return a.first > b.first; });

        if (ranked.front().first < 0.55)
            return {};

        double total = 0.0;
        for (const auto& r : ranked) total += std::exp ((r.first - ranked.front().first) / 0.08);

        std::vector<KeyHypothesis> keys;
        for (std::size_t i = 0; i < 3; ++i)
            keys.push_back ({ allKeyNames()[ranked[i].second], std::exp ((ranked[i].first - ranked.front().first) / 0.08) / total });

        if (keys.front().confidence < 0.35)
            return {};

        return keys;
    }

} // namespace

const std::vector<std::string>& allKeyNames()
{
    static const auto names = []
    {
        std::vector<std::string> v;
        for (const auto* mode : { " major", " minor" })
            for (const auto* p : pitchNames)
                v.push_back (std::string (p) + mode);
        return v;
    }();

    return names;
}

HarmonyAnalysisResult analyseHarmony (const std::vector<Note>& notes, const HarmonyGrid& grid)
{
    if (notes.empty())
        return {};

    HarmonyAnalysisResult result;
    result.keys = findKeys (notes);

    if (grid.beats.size() >= 2 && grid.startsBar.size() == grid.beats.size())
        result.chords = findChords (notes, grid);

    return result;
}

} // namespace flow
