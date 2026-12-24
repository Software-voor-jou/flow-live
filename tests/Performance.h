#pragma once

#include "flow/Midi.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <random>
#include <vector>

/** Simulated performances with a known tempo curve, so that analysis can be measured. */
namespace perf
{

/** Portable random numbers: standard distributions differ between compilers. */
class Random
{
public:
    explicit Random (unsigned seed) : engine (seed) {}
    double uniform() { return static_cast<double> (engine()) / 4294967296.0; }
    double between (double a, double b) { return a + (b - a) * uniform(); }
    int below (int n) { return static_cast<int> (uniform() * n); }
    double normal (double sd) { return sd * std::sqrt (-2.0 * std::log (1.0 - uniform())) * std::cos (6.283185307 * uniform()); }

private:
    std::mt19937 engine;
};

using TempoCurve = std::function<double (double beat)>;   ///< BPM at a beat

class Player
{
public:
    Player (TempoCurve curve, double startSeconds, double timingSd, unsigned seed)
        : tempo (std::move (curve)), start (startSeconds), sd (timingSd), random (seed) {}

    /** Clock time of a beat: the integral of the tempo curve. */
    double timeOf (double beat) const
    {
        const auto steps = std::max (1, static_cast<int> (std::ceil (std::abs (beat) * 32.0)));
        const auto h = beat / steps;
        double t = start;
        for (int i = 0; i < steps; ++i) t += h * 60.0 / tempo ((i + 0.5) * h);
        return t;
    }

    void note (double beat, double length, int pitch, int velocity, int channel = 0)
    {
        const auto deviation = std::clamp (random.normal (sd), -2.5 * sd, 2.5 * sd);
        const auto on = std::max (0.0, timeOf (beat) + deviation);
        const auto off = std::max (on + 0.02, timeOf (beat + length * 0.92) + deviation);
        add (on, 0x90 | channel, pitch, velocity);
        add (off, 0x80 | channel, pitch, 64);
    }

    void chord (double beat, double length, std::vector<int> pitches, int velocity)
    {
        for (const auto p : pitches) note (beat, length, p, velocity + random.below (9) - 4);
    }

    std::vector<flow::MidiEvent> events() const
    {
        auto sorted = recorded;
        std::stable_sort (sorted.begin(), sorted.end(), [] (const auto& a, const auto& b) { return a.time < b.time; });
        return sorted;
    }

private:
    void add (double seconds, int status, int a, int b)
    {
        recorded.push_back ({ flow::PerformanceTime::fromSeconds (seconds),
                              { static_cast<std::uint8_t> (status), static_cast<std::uint8_t> (a), static_cast<std::uint8_t> (b) }, 3 });
    }

    TempoCurve tempo;
    double start, sd;
    Random random;
    std::vector<flow::MidiEvent> recorded;
};

/** Left hand on beats 1 and 3, an off-beat eighth pattern and a melody: ordinary keyboard playing. */
inline void playSong (Player& p, int bars, int transpose = 0)
{
    const std::vector<std::vector<int>> chords { { 60, 64, 67 }, { 57, 60, 64 }, { 53, 57, 60 }, { 55, 59, 62 } };    // C Am F G
    const std::vector<int> bass { 48, 45, 41, 43 };
    const std::vector<int> melody { 72, 74, 76, 72, 76, 74, 72, 69, 69, 72, 77, 76, 74, 71, 74, 79 };

    for (int bar = 0; bar < bars; ++bar)
    {
        const auto c = static_cast<std::size_t> (bar % 4);
        const auto at = bar * 4.0;
        auto chord = chords[c];
        for (auto& n : chord) n += transpose;

        p.note (at, 2.0, bass[c] + transpose, 100);
        p.note (at + 2.0, 2.0, bass[c] + transpose, 88);
        p.chord (at, 1.9, chord, 80);
        p.chord (at + 2.0, 1.9, chord, 72);

        for (int i = 0; i < 4; ++i)
            p.note (at + i, 0.9, melody[c * 4 + static_cast<std::size_t> (i)] + transpose, 84);

        p.note (at + 1.5, 0.45, chord[1] + 12, 62);
        p.note (at + 3.5, 0.45, chord[2] + 12, 62);
    }
}

/** 28 bars at one pulse that breathes by 3%: quarters, then halves, whole notes and dotted groups, then quarters. */
inline Player halftime (double bpm, double timingSd)
{
    Player p ([=] (double b) { return bpm * (1.0 + 0.03 * std::sin (b / 7.0)); }, 0.0, timingSd, 11);
    const auto chord = [&p] (int beat, int length) { p.chord (beat, length, { 38 + beat / 8 % 5, 62, 66, 69 }, 90); };

    for (int b = 0; b < 32; ++b) chord (b, 1);
    for (int b = 32; b < 64; b += 2) chord (b, 2);
    for (int b = 64; b < 80; b += 4) chord (b, 4);
    for (int b = 80; b < 96; b += 8) { chord (b, 3); chord (b + 3, 1); chord (b + 4, 4); }
    for (int b = 96; b < 112; ++b) chord (b, 1);
    return p;
}

/** 40 bars at one breathing pulse on which the notes get denser: quarters, eighths, sixteenths,
    triplets, sextuplets, triplets over two beats, and quarters. */
inline Player doubletime (double bpm, double timingSd)
{
    Player p ([=] (double b) { return bpm * (1.0 + 0.03 * std::sin (b / 7.0)); }, 0.0, timingSd, 12);
    const double perBeat[] { 1.0, 2.0, 4.0, 3.0, 6.0, 1.5, 1.0 };
    const int bars[] { 8, 6, 6, 6, 4, 4, 6 };
    int beat = 0;

    for (std::size_t section = 0; section < 7; ++section)
        for (const auto end = beat + bars[section] * 4; beat < end; beat += 2)
            for (int i = 0; i < static_cast<int> (perBeat[section] * 2.0); ++i)
            {
                const auto at = beat + i / perBeat[section];
                p.note (at, 0.8 / perBeat[section], 62 + i % 3 * 4, i == 0 ? 100 : 84);
                if (i == 0 || perBeat[section] == 1.0) p.note (at, 0.9, 38 + beat / 8 % 5, 96);
            }

    return p;
}

/** Four bars of quarters, then note values that change at random every one to four beats: from
    sixteenths to whole notes, dotted notes and triplets. Always on the pulse of `curve`. */
inline Player mixedValues (TempoCurve curve, double timingSd, unsigned seed, int beats)
{
    Player p (std::move (curve), 0.0, timingSd, seed);
    Random r (seed + 1000);
    const auto play = [&] (double beat, double length) { p.chord (beat, length, { 38 + static_cast<int> (beat) / 8 % 5, 62 + r.below (3) * 2, 69 }, 90); };

    for (int b = 0; b < 16; ++b) play (b, 1);

    // One or more notes that together fill whole beats.
    const std::vector<std::vector<double>> figures { { 4 }, { 2 }, { 1 }, { 0.5, 0.5 }, { 0.25, 0.25, 0.25, 0.25 }, { 0.25, 0.25, 0.5 }, { 1.5, 0.5 },
                                                     { 0.75, 0.25 }, { 3, 1 }, { 1.0 / 3, 1.0 / 3, 1.0 / 3 } };

    for (double beat = 16; beat < beats;)
    {
        const auto& figure = figures[static_cast<std::size_t> (r.below (static_cast<int> (figures.size())))];
        for (auto times = 1 + r.below (4); times > 0; --times)
            for (const auto length : figure) { play (beat, length); beat = std::round ((beat + length) * 12.0) / 12.0; }
    }

    return p;
}

} // namespace perf
