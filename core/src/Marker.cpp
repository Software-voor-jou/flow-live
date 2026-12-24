#include "flow/Marker.h"

#include <algorithm>
#include <cstdlib>

namespace flow
{

std::vector<AnalysisMarker> mergeMarkers (const std::vector<AnalysisMarker>& detected,
                                          const std::vector<AnalysisMarker>& current,
                                          const std::vector<DismissedMarker>& dismissed)
{
    constexpr std::int64_t toleranceNs = 250'000'000;
    std::vector<AnalysisMarker> result;

    for (const auto& m : current)
        if (m.source == MarkerSource::user)
            result.push_back (m);

    const auto numUser = result.size();

    for (const auto& m : detected)
    {
        const auto clashes = [&] (const auto& other)
        {
            return other.kind == m.kind && std::abs (other.time.ns - m.time.ns) <= toleranceNs;
        };

        if (std::none_of (result.begin(), result.begin() + static_cast<std::ptrdiff_t> (numUser), clashes)
            && std::none_of (dismissed.begin(), dismissed.end(), clashes))
            result.push_back (m);
    }

    std::stable_sort (result.begin(), result.end(), [] (const auto& a, const auto& b)
    {
        return a.time != b.time ? a.time < b.time : a.kind < b.kind;
    });

    return result;
}

} // namespace flow
