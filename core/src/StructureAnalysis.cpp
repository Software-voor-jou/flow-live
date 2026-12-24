#include "flow/StructureAnalysis.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace flow
{

namespace
{
    std::vector<AnalysisMarker> findPhrases (const std::vector<Note>& notes)
    {
        struct Gap { std::size_t note; double seconds; };
        std::vector<Gap> gaps;
        auto clusterStart = notes.front().start.seconds();

        for (std::size_t i = 1; i < notes.size(); ++i)
        {
            const auto t = notes[i].start.seconds();

            if (t - clusterStart > 0.045)
            {
                gaps.push_back ({ i, t - clusterStart });
                clusterStart = t;
            }
        }

        std::vector<AnalysisMarker> phrases;

        for (std::size_t g = 0; g < gaps.size(); ++g)
        {
            const auto from = g >= 8 ? g - 8 : 0, to = std::min (gaps.size(), g + 9);
            std::vector<double> local;
            for (auto k = from; k < to; ++k)
                if (k != g) local.push_back (gaps[k].seconds);

            if (local.size() < 4)
                continue;

            const auto middle = local.begin() + static_cast<std::ptrdiff_t> (local.size() / 2);
            std::nth_element (local.begin(), middle, local.end());
            const auto ratio = gaps[g].seconds / *middle;
            const auto time = notes[gaps[g].note].start;

            if (gaps[g].seconds < 0.6 || ratio < 2.2)
                continue;

            const AnalysisMarker marker { MarkerKind::phrase, time, {}, std::min (0.9, 1.0 - std::exp (-(ratio - 1.2) / 2.0)), MarkerSource::automatic };

            if (! phrases.empty() && (time.ns - phrases.back().time.ns) < 2'000'000'000)
            {
                if (marker.confidence > phrases.back().confidence)
                    phrases.back() = marker;
            }
            else
            {
                phrases.push_back (marker);
            }
        }

        return phrases;
    }

    struct Texture { double density = 0.0, pitch = 0.0, velocity = 0.0; std::array<double, 12> chroma {}; };

    std::vector<AnalysisMarker> findSections (const std::vector<Note>& notes)
    {
        constexpr std::int64_t window = 8'000'000'000;
        constexpr double threshold = 1.2;

        const auto describe = [&] (std::size_t from, std::size_t to, double seconds)
        {
            Texture t;
            const auto n = static_cast<double> (to - from);

            for (auto i = from; i < to; ++i)
            {
                t.pitch += notes[i].pitch / n;
                t.velocity += notes[i].velocity / n;
                t.chroma[static_cast<std::size_t> (notes[i].pitch % 12)] += 1.0;
            }

            t.density = n / seconds;
            return t;
        };

        std::vector<std::pair<std::size_t, double>> candidates;
        std::size_t from = 0, to = 0;

        for (std::size_t i = 0; i < notes.size(); ++i)
        {
            const auto now = notes[i].start.ns;
            while (notes[from].start.ns < now - window) ++from;
            while (to < notes.size() && notes[to].start.ns < now + window) ++to;

            const auto newOnset = i == 0 || now - notes[i - 1].start.ns > 45'000'000;

            if (! newOnset || now - notes.front().start.ns < window || notes.back().start.ns - now < window * 3 / 4 || i - from < 6 || to - i < 6)
                continue;

            const auto a = describe (from, i, 8.0), b = describe (i, to, 8.0);
            const auto dot = std::inner_product (a.chroma.begin(), a.chroma.end(), b.chroma.begin(), 0.0);
            const auto aa = std::inner_product (a.chroma.begin(), a.chroma.end(), a.chroma.begin(), 0.0);
            const auto bb = std::inner_product (b.chroma.begin(), b.chroma.end(), b.chroma.begin(), 0.0);

            candidates.emplace_back (i, std::abs (std::log2 (b.density / a.density)) + std::abs (b.pitch - a.pitch) / 12.0
                                            + std::abs (b.velocity - a.velocity) / 30.0 + (1.0 - dot / std::sqrt (aa * bb)));
        }

        std::vector<AnalysisMarker> sections;

        for (std::size_t c = 0; c < candidates.size(); ++c)
        {
            const auto [note, novelty] = candidates[c];

            if (novelty < threshold)
                continue;

            const auto time = notes[note].start;
            auto isPeak = true;

            for (auto k = c; isPeak && k > 0 && time.ns - notes[candidates[k - 1].first].start.ns < window; --k)
                isPeak = candidates[k - 1].second < novelty;

            for (auto k = c + 1; isPeak && k < candidates.size() && notes[candidates[k].first].start.ns - time.ns < window; ++k)
                isPeak = candidates[k].second <= novelty;

            if (isPeak)
                sections.push_back ({ MarkerKind::section, time, {}, std::min (0.8, novelty / 4.0), MarkerSource::automatic });
        }

        return sections;
    }

} // namespace

std::vector<AnalysisMarker> analyseStructure (const std::vector<Note>& notes)
{
    if (notes.size() < 6)
        return {};

    auto markers = findPhrases (notes);
    const auto sections = findSections (notes);
    markers.insert (markers.end(), sections.begin(), sections.end());
    std::stable_sort (markers.begin(), markers.end(), [] (const auto& a, const auto& b) { return a.time < b.time; });
    return markers;
}

} // namespace flow
