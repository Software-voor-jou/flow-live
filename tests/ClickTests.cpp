#include "Live.h"
#include "TestFramework.h"
#include "flow/Click.h"

using namespace flow;

namespace
{
    PerformanceTime at (double s) { return PerformanceTime::fromSeconds (s); }
}

TEST ("click: on every beat, with an accent on the bar, in every part")
{
    Parts parts (2);
    parts[0].interpretation.tempoKnown = parts[1].interpretation.tempoKnown = true;
    parts[0].interpretation.tempoMap = TempoMap::constant (120.0, at (1.0), { 4 });
    parts[1].start = at (4.98);                                                        // played 20 ms before its beat
    parts[1].interpretation.tempoMap = TempoMap::constant (60.0, at (5.0), { 3 });

    const auto clicks = clicksFor (parts, at (9.5));
    std::vector<double> times;
    std::vector<double> bars;
    for (const auto& c : clicks) { times.push_back (c.time.seconds()); if (c.startsBar) bars.push_back (c.time.seconds()); }
    CHECK (times == (std::vector<double> { 0.0, 0.5, 1.0, 1.5, 2.0, 2.5, 3.0, 3.5, 4.0, 4.5, 5.0, 6.0, 7.0, 8.0, 9.0 }));
    CHECK (bars == (std::vector<double> { 1.0, 3.0, 5.0, 8.0 }));

    // Without a tempo there is nothing to click along with.
    parts[0].interpretation.tempoKnown = false;
    CHECK (clicksFor (parts, at (9.5)).size() == 5);
    CHECK (clicksFor (Parts (1), at (9.5)).empty());
}

TEST ("click: live, every beat sounds once while its prediction keeps shifting")
{
    for (unsigned seed = 0; seed < 20; ++seed)
    {
        perf::Random r (seed);
        LiveClick click;
        CHECK (! click.between (0, 10'000'000).has_value());

        constexpr std::int64_t block = 3'000'000, period = 500'000'000;
        std::vector<LiveClick::Sound> sounds;

        for (std::int64_t t = 0; t < 19'700'000'000; t += block)
        {
            // A result about every 100 ms, up to 80 ms late, with 10 ms of doubt; none at all for two seconds.
            if ((t / block) % 33 == 0 && ! (t > 8'000'000'000 && t < 10'000'000'000))
            {
                const auto about = t - static_cast<std::int64_t> (r.between (0.0, 80.0e6));
                const auto beat = about / period + 1;
                click.expect ({ beat * period + static_cast<std::int64_t> (r.between (-10.0e6, 10.0e6)), period, static_cast<int> (beat % 4) + 1, 4 });
            }

            if (const auto s = click.between (t, t + block)) sounds.push_back (*s);
        }

        CHECK_MSG (sounds.size() == 39, sounds.size());

        for (std::size_t i = 0; i < sounds.size(); ++i)
        {
            const auto beat = static_cast<std::int64_t> (i) + 1;
            CHECK (std::abs (sounds[i].timeNs - beat * period) < 14'000'000);
            CHECK (sounds[i].startsBar == (beat % 4 == 0));
        }
    }
}

TEST ("click: after a hole it goes on with the pulse instead of catching up")
{
    LiveClick click;
    click.expect ({ 1'000'000'000, 500'000'000, 1, 4 });
    const auto s = click.between (3'240'000'000, 3'260'000'000);
    CHECK (! s.has_value());
    const auto next = click.between (3'490'000'000, 3'510'000'000);
    CHECK (next.has_value() && next->timeNs == 3'500'000'000 && ! next->startsBar);

    // Nonsense changes nothing.
    click.expect ({ 0, 0, 1, 4 });
    click.expect ({ 0, 500, 1, 0 });
    CHECK (click.between (3'990'000'000, 4'010'000'000).has_value());
    click.stop();
    CHECK (! click.between (4'490'000'000, 4'510'000'000).has_value());
}
