#pragma once

#include "flow/Part.h"

#include <optional>

namespace flow
{

struct Click
{
    PerformanceTime time;
    bool startsBar = false;

    bool operator== (const Click&) const = default;
};

/** A click on every beat up to `end`. Parts without a known tempo stay silent: a neutral grid is not a pulse. */
std::vector<Click> clicksFor (const Parts&, PerformanceTime end);

/** Clicks along while playing, on beats that are predicted and may still shift a little.

    Every beat sounds once, however often its prediction changes, and the pulse goes on by itself
    when a prediction comes late. Does not allocate, so it can run on the audio thread. */
class LiveClick
{
public:
    struct Beat
    {
        std::int64_t timeNs = 0, periodNs = 0;
        int inBar = 1, beatsPerBar = 4;     ///< 1 is the start of a bar.
    };

    void expect (Beat);
    void stop() { next.reset(); last.reset(); }

    struct Sound { std::int64_t timeNs = 0; bool startsBar = false; };

    /** The click in this stretch of time, if there is one. Stretches follow each other and are shorter than a beat. */
    std::optional<Sound> between (std::int64_t fromNs, std::int64_t toNs);

private:
    static void advance (Beat&);

    std::optional<Beat> next;
    std::optional<std::int64_t> last;       ///< Time of the last click.
};

} // namespace flow
