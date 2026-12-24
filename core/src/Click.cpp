#include "flow/Click.h"

#include <algorithm>
#include <cmath>

namespace flow
{

std::vector<Click> clicksFor (const Parts& parts, PerformanceTime end)
{
    std::vector<Click> result;

    for (std::size_t i = 0; i < parts.size(); ++i)
    {
        const auto& s = parts[i].interpretation;
        if (! s.tempoKnown) continue;

        const auto& map = s.tempoMap;
        const auto isLast = i + 1 == parts.size();
        const auto from = i == 0 ? PerformanceTime {} : parts[i].start;
        const auto to = isLast ? end : std::min (end, parts[i + 1].start);

        // A part starts on the note that was played there, which may be a little beside its beat.
        const auto margin = isLast ? 0.0 : 0.3;
        auto beat = i == 0 ? static_cast<std::int64_t> (std::ceil (map.beatAt (from).beats)) : static_cast<std::int64_t> (std::llround (map.beatAt (from).beats));

        for (; map.beatAt (to).beats - static_cast<double> (beat) > margin; ++beat)
        {
            const BeatPosition position { static_cast<double> (beat) };
            result.push_back ({ map.timeAt (position), map.barPositionOf (position).beatInBar == 1 });
        }
    }

    return result;
}

void LiveClick::advance (Beat& beat)
{
    beat.timeNs += beat.periodNs;
    beat.inBar = beat.inBar % beat.beatsPerBar + 1;
}

void LiveClick::expect (Beat beat)
{
    if (beat.periodNs <= 0 || beat.beatsPerBar <= 0) return;
    next = beat;

    // A new prediction of a beat that has already sounded is about the beat after it.
    while (last && next->timeNs <= *last + next->periodNs / 2) advance (*next);
}

std::optional<LiveClick::Sound> LiveClick::between (std::int64_t fromNs, std::int64_t toNs)
{
    constexpr std::int64_t lateNs = 25'000'000;
    if (! next) return {};

    // Better no click than one that is clearly late.
    while (next->timeNs < fromNs - lateNs) advance (*next);
    if (next->timeNs >= toNs) return {};

    const Sound sound { std::max (fromNs, next->timeNs), next->inBar == 1 };
    last = next->timeNs;
    advance (*next);
    return sound;
}

} // namespace flow
