#include "BeatModel.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace flow::beat_model
{

namespace
{
    constexpr double jitter = 0.025;            // s, expected deviation from the grid
    constexpr double periodSpread = 0.46;       // width of the log-normal tempo preference
    constexpr double breathing = 0.15;          // the same, around a tempo that is already known
    constexpr double newPartSpread = 0.25;      // around the tempo of the part before
    constexpr double maxBreath = 0.16;          // farther from the known tempo it is no longer breathing
    constexpr double tempoDrift = 0.06;         // expected relative change per beat
    constexpr double noiseRate = 0.15;          // onsets per second

    constexpr Pulse simplePulse { { { { 0.0, 0.8 }, { 0.25, 0.12 }, { 1.0 / 3.0, 0.06 }, { 0.5, 0.3 },
                                      { 2.0 / 3.0, 0.06 }, { 0.75, 0.12 }, { 1.0, 0.8 } } }, 1.46, 0.43, 4 };
    constexpr Pulse knownSimplePulse { { { { 0.0, 0.8 }, { 1.0 / 6.0, 0.05 }, { 0.25, 0.12 }, { 1.0 / 3.0, 0.12 }, { 0.5, 0.3 },
                                           { 2.0 / 3.0, 0.12 }, { 0.75, 0.12 }, { 5.0 / 6.0, 0.05 }, { 1.0, 0.8 } } }, 1.46, 0.43, 4 };
    constexpr Pulse compoundPulse { { { { 0.0, 0.8 }, { 1.0 / 6.0, 0.05 }, { 1.0 / 3.0, 0.3 }, { 0.5, 0.06 },
                                        { 2.0 / 3.0, 0.3 }, { 5.0 / 6.0, 0.05 }, { 1.0, 0.8 } } }, 1.56, 0.80, 6 };

    constexpr auto impossible = -std::numeric_limits<float>::infinity();
    constexpr std::uint8_t startOfPath = 255;

    double onsetLogLikelihood (const Pulse& pulse, double offset, double period, double salience)
    {
        // exp(-x^2 / 2) lookup; the inner loop runs millions of times.
        static const auto gauss = []
        {
            std::array<double, 513> table {};
            for (std::size_t i = 0; i + 1 < table.size(); ++i)
                table[i] = std::exp (-0.5 * (static_cast<double> (i) / 128.0) * (static_cast<double> (i) / 128.0));
            return table;
        }();

        double rate = noiseRate;

        for (const auto& p : pulse.peaks)
        {
            if (p.rate == 0.0) continue;
            const auto x = std::abs (offset - p.position * period) / jitter;

            if (x < 4.0)
            {
                const auto onBeat = p.position == 0.0 || p.position == 1.0;
                rate += p.rate * (onBeat ? salience : 1.0 / salience) * gauss[static_cast<std::size_t> (x * 128.0)] / (jitter * 2.50663);
            }
        }

        return std::log (rate);
    }
}

const Pulse& pulseFor (bool compound) { return compound ? compoundPulse : simplePulse; }
const Pulse& knownPulseFor (const Pulse& pulse) { return &pulse == &simplePulse ? knownSimplePulse : pulse; }

double rawAccent (double velocityWeight, int lowestPitch) { return velocityWeight + (lowestPitch < 52 ? 0.4 : 0.0); }

Onset makeOnset (double time, double raw, double medianRaw, int lowestPitch)
{
    const auto accent = raw / medianRaw;
    return { time, std::clamp (accent, 0.5, 2.0), accent, lowestPitch };
}

std::vector<Onset> findOnsets (const std::vector<Note>& notes)
{
    std::vector<Onset> onsets;

    for (std::size_t i = 0; i < notes.size();)
    {
        const auto start = notes[i].start.seconds();
        double weight = 0.0, sum = 0.0;
        int lowest = 127;

        for (; i < notes.size() && notes[i].start.seconds() - start <= chordWindow; ++i)
        {
            const auto w = notes[i].velocity / 127.0;
            weight += w;
            sum += w * notes[i].start.seconds();
            lowest = std::min (lowest, notes[i].pitch);
        }

        onsets.push_back ({ sum / weight, rawAccent (weight, lowest), 0.0, lowest });
    }

    if (! onsets.empty())
    {
        std::vector<double> sorted;
        for (const auto& o : onsets) sorted.push_back (o.salience);
        const auto middle = sorted.begin() + static_cast<std::ptrdiff_t> (sorted.size() / 2);
        std::nth_element (sorted.begin(), middle, sorted.end());
        const auto median = *middle;

        for (auto& o : onsets)
            o = makeOnset (o.time, o.salience, median, o.lowestPitch);
    }

    return onsets;
}

//==============================================================================
BeatLattice::BeatLattice (const Pulse& p, double firstOnsetTime)
    : pulse (&p), origin (firstOnsetTime - maxPeriod * frame), firstFrame (0), ring (maxPeriod + 1)
{
    firstFrame = frameAtOrAfter (firstOnsetTime);
    for (auto& r : ring) r.fill (impossible);

    for (int i = 0; i < numPeriods; ++i)
    {
        const auto s = static_cast<std::size_t> (i);
        const auto z = std::log ((i + minPeriod) * frame / pulse->preferredPeriod) / periodSpread;
        prior[s] = -0.5 * z * z - pulse->ratePerBeat;
        reachable[s] = { numPeriods, 0 };

        for (int j = 0; j < numPeriods; ++j)
        {
            const auto d = std::log (static_cast<double> (i + minPeriod) / (j + minPeriod)) / tempoDrift;
            change[s][static_cast<std::size_t> (j)] = static_cast<float> (-0.5 * d * d);

            if (std::abs (d) <= 4.0)
                reachable[s] = { std::min (reachable[s].first, j), std::max (reachable[s].second, j) };
        }
    }
}

void BeatLattice::expectPeriod (double seconds, bool loosely)
{
    pulse = &knownPulseFor (*pulse);

    for (int i = 0; i < numPeriods; ++i)
    {
        const auto z = std::log ((i + minPeriod) * frame / seconds) / (loosely ? newPartSpread : breathing);
        prior[static_cast<std::size_t> (i)] = -0.5 * z * z - pulse->ratePerBeat;
    }
}

int BeatLattice::frameAtOrAfter (double time) const { return static_cast<int> (std::ceil ((time - origin) / frame - 1.0e-9)); }

void BeatLattice::add (const Onset& o) { onsets.push_back (o); }

void BeatLattice::advanceTo (int endFrame)
{
    if (endFrame <= processed)
        return;

    back.resize (static_cast<std::size_t> (endFrame) * numPeriods, startOfPath);
    onsetsBefore.reserve (static_cast<std::size_t> (endFrame));

    for (; processed < endFrame; ++processed)
    {
        const auto f = processed;
        auto known = onsetsBefore.empty() ? std::size_t { 0 } : onsetsBefore.back();
        while (known < onsets.size() && frameAtOrAfter (onsets[known].time + 1.0e-6) <= f) ++known;
        onsetsBefore.push_back (known);

        auto& scores = ring[static_cast<std::size_t> (f % (maxPeriod + 1))];
        scores.fill (impossible);

        for (int i = 0; i < numPeriods; ++i)
        {
            const auto s = static_cast<std::size_t> (i);
            const auto previous = f - (i + minPeriod);

            if (previous < 0)
                continue;

            auto from = previous <= firstFrame && f > firstFrame ? 0.0f : impossible;
            auto pointer = startOfPath;
            const auto& before = scoresAt (previous);

            for (int j = reachable[s].first; j <= reachable[s].second; ++j)
            {
                const auto candidate = before[static_cast<std::size_t> (j)] + change[s][static_cast<std::size_t> (j)];

                if (candidate > from)
                {
                    from = candidate;
                    pointer = static_cast<std::uint8_t> (j);
                }
            }

            if (from == impossible)
                continue;

            auto score = from + prior[s];
            const auto beatTime = timeOf (previous);
            const auto period = (i + minPeriod) * frame;

            for (auto k = onsetsBefore[static_cast<std::size_t> (previous)]; k < known; ++k)
                score += onsetLogLikelihood (*pulse, onsets[k].time - beatTime, period, onsets[k].salience);

            scores[s] = static_cast<float> (score);
            back[static_cast<std::size_t> (f) * numPeriods + s] = pointer;
        }
    }
}

BeatLattice::Cell BeatLattice::bestEnd (double lastOnsetTime) const
{
    const auto lastFrame = frameAtOrAfter (lastOnsetTime);
    auto best = impossible;
    Cell result;

    for (int f = lastFrame + 1; f < std::min (processed, lastFrame + maxPeriod + 1); ++f)
        for (int i = 0; i < numPeriods; ++i)
            if (f - (i + minPeriod) <= lastFrame && scoresAt (f)[static_cast<std::size_t> (i)] > best)
            {
                best = scoresAt (f)[static_cast<std::size_t> (i)];
                result = { f, i };
            }

    return result;
}

BeatLattice::Cell BeatLattice::bestCurrent() const
{
    auto best = -std::numeric_limits<double>::infinity();
    Cell result;

    for (int i = 0; i < numPeriods; ++i)
        for (int f = std::max (0, processed - (i + minPeriod)); f < processed; ++f)
        {
            const auto score = scoresAt (f)[static_cast<std::size_t> (i)];
            if (score == impossible) continue;

            const auto period = (i + minPeriod) * frame;
            auto total = score - pulse->ratePerBeat * static_cast<double> (processed - f) / (i + minPeriod);

            for (auto k = onsetsBefore[static_cast<std::size_t> (f)]; k < onsetsBefore.back(); ++k)
                total += onsetLogLikelihood (*pulse, onsets[k].time - timeOf (f), period, onsets[k].salience);

            if (total > best)
            {
                best = total;
                result = { f, i };
            }
        }

    return result;
}

std::vector<double> BeatLattice::beatsUpTo (Cell end, std::size_t maxBeats) const
{
    std::vector<double> beats;

    for (auto [f, state] = end; f >= 0 && beats.size() < maxBeats;)
    {
        beats.push_back (timeOf (f));
        const auto pointer = back[static_cast<std::size_t> (f) * numPeriods + static_cast<std::size_t> (state)];
        f -= state + minPeriod;

        if (pointer == startOfPath)
        {
            beats.push_back (timeOf (f));
            break;
        }

        state = pointer;
    }

    std::reverse (beats.begin(), beats.end());
    return beats;
}

//==============================================================================
std::optional<CurrentPulse> currentPulse (const BeatLattice& lattice, const std::vector<Onset>& onsets, double now, int gridPerBeat)
{
    constexpr std::size_t fittedBeats = 24, judgedBeats = 6;
    const auto isBefore = [] (const Onset& o, double t) { return o.time < t; };
    const auto end = std::lower_bound (onsets.begin(), onsets.end(), now, isBefore);
    if (static_cast<std::size_t> (end - onsets.begin()) < minOnsets) return {};

    const auto cell = lattice.bestCurrent();
    if (cell.frame < 0) return {};

    CurrentPulse p;
    p.beats = lattice.beatsUpTo (cell, fittedBeats);
    if (p.beats.size() < 4) return {};

    p.onsets.assign (std::lower_bound (onsets.begin(), end, p.beats.front() - 0.1, isBefore), end);
    if (p.onsets.empty()) return {};

    p.beats = smoothBeats (p.beats, p.onsets);
    p.confidences = beatConfidences (p.beats, p.onsets, gridPerBeat);
    const auto judged = std::min (judgedBeats, p.confidences.size());
    p.confidence = std::accumulate (p.confidences.end() - static_cast<std::ptrdiff_t> (judged), p.confidences.end(), 0.0) / static_cast<double> (judged);
    p.period = p.beats.back() - p.beats[p.beats.size() - 2];
    const auto span = std::min (judgedBeats, p.beats.size() - 1);
    p.average = (p.beats.back() - p.beats[p.beats.size() - 1 - span]) / static_cast<double> (span);
    p.isFresh = now - p.onsets.back().time < std::max (p.period, 0.5);
    return p;
}

void HomeTempo::follow (const CurrentPulse& now, double seconds)
{
    constexpr double sure = 0.7, doubtful = 0.2, memory = 2.0;

    if (period <= 0.0)
    {
        if (now.confidence >= sure) period = now.average;
        return;
    }

    // Farther away is not breathing but another note value: halftime, double time or triplets.
    const auto distance = std::log (now.period / period);
    if (now.confidence >= doubtful && std::abs (distance) <= maxBreath)
        period *= std::exp (distance * std::min (1.0, seconds / memory * now.confidence));
}

double shareOnGrid (const std::vector<double>& beats, const std::vector<Onset>& onsets, bool compound)
{
    double near = 0.0;

    for (const auto& o : onsets)
    {
        const auto it = std::upper_bound (beats.begin(), beats.end(), o.time);
        const auto i = static_cast<std::size_t> (std::clamp<std::ptrdiff_t> (it - beats.begin() - 1, 0, static_cast<std::ptrdiff_t> (beats.size()) - 2));
        const auto period = beats[i + 1] - beats[i];
        const auto position = (o.time - beats[i]) / period;
        auto off = 1.0;
        for (const auto parts : { compound ? 6.0 : 4.0, compound ? 4.0 : 6.0 }) off = std::min (off, std::abs (position * parts - std::round (position * parts)) / parts);
        const auto x = off * period / 0.015;
        near += std::exp (-0.5 * x * x);
    }

    return near / static_cast<double> (onsets.size());
}

const Onset* nearestOnset (const std::vector<Onset>& onsets, double t)
{
    auto it = std::lower_bound (onsets.begin(), onsets.end(), t, [] (const Onset& o, double v) { return o.time < v; });

    if (it == onsets.end() || (it != onsets.begin() && t - std::prev (it)->time < it->time - t))
        --it;

    return &*it;
}

/*  Minimises  sum w_i (t_i - onset_i)^2 + stiffness * sum (second difference of t)^2.
    A constant rate of tempo change costs nothing extra in bias, sudden jitter does. */
std::vector<double> smoothBeats (const std::vector<double>& beats, const std::vector<Onset>& onsets, std::size_t numFixed)
{
    constexpr double stiffness = 2.0;
    const auto n = beats.size();
    if (n < 4) return beats;

    std::vector<double> d0 (n), d1 (n, 0.0), d2 (n, 0.0), rhs (n);

    for (std::size_t i = 0; i < n; ++i)
    {
        const auto period = i + 1 < n ? beats[i + 1] - beats[i] : beats[i] - beats[i - 1];
        const auto* onset = nearestOnset (onsets, beats[i]);
        const auto fixed = i < numFixed;
        const auto matched = ! fixed && std::abs (onset->time - beats[i]) <= std::min (0.07, 0.18 * period);
        const auto w = fixed ? 1.0e6 : matched ? onset->salience : 0.01;
        d0[i] = w;
        rhs[i] = w * (matched ? onset->time : beats[i]);
    }

    for (std::size_t i = 1; i + 1 < n; ++i)
    {
        d0[i - 1] += stiffness;        d0[i] += 4.0 * stiffness;   d0[i + 1] += stiffness;
        d1[i - 1] -= 2.0 * stiffness;  d1[i] -= 2.0 * stiffness;
        d2[i - 1] += stiffness;
    }

    // Banded LDL^T; the matrix is symmetric positive definite because every w > 0.
    std::vector<double> l1 (n, 0.0), l2 (n, 0.0);

    for (std::size_t i = 0; i < n; ++i)
    {
        if (i >= 1) d0[i] -= l1[i - 1] * l1[i - 1] * d0[i - 1];
        if (i >= 2) d0[i] -= l2[i - 2] * l2[i - 2] * d0[i - 2];
        if (i + 1 < n) l1[i] = (d1[i] - (i >= 1 ? l2[i - 1] * l1[i - 1] * d0[i - 1] : 0.0)) / d0[i];
        if (i + 2 < n) l2[i] = d2[i] / d0[i];
        if (i >= 1) rhs[i] -= l1[i - 1] * rhs[i - 1];
        if (i >= 2) rhs[i] -= l2[i - 2] * rhs[i - 2];
    }

    for (std::size_t i = 0; i < n; ++i) rhs[i] /= d0[i];

    for (std::size_t i = n; i-- > 0;)
    {
        if (i + 1 < n) rhs[i] -= l1[i] * rhs[i + 1];
        if (i + 2 < n) rhs[i] -= l2[i] * rhs[i + 2];
    }

    return rhs;
}

std::vector<double> beatConfidences (const std::vector<double>& beats, const std::vector<Onset>& onsets, int gridPerBeat)
{
    constexpr double tolerance = 0.030;
    constexpr std::ptrdiff_t reach = 4;
    const auto n = static_cast<std::ptrdiff_t> (beats.size());
    std::vector<double> hits (beats.size(), 0.0), chance (hits), wobble (hits), counts (hits);

    for (const auto& o : onsets)
    {
        const auto it = std::upper_bound (beats.begin(), beats.end(), o.time);
        const auto i = static_cast<std::size_t> (std::clamp<std::ptrdiff_t> (it - beats.begin() - 1, 0, n - 2));
        const auto period = beats[i + 1] - beats[i];
        const auto step = period / gridPerBeat;
        const auto steps = (o.time - beats[i]) / step;

        counts[i] += 1.0;
        hits[i] += std::abs (steps - std::round (steps)) * step <= tolerance ? 1.0 : 0.0;
        chance[i] += std::min (0.9, 2.0 * tolerance / step);
    }

    // Judged by changes in the tempo trend: an even ritardando is steady, erratic tempo is not.
    const auto change = [&] (std::size_t i) { return std::log ((beats[i] - beats[i - 1]) / (beats[i - 1] - beats[i - 2])); };

    for (std::size_t i = 3; i < beats.size(); ++i)
        wobble[i] = std::abs (change (i) - change (i - 1));

    std::vector<double> result;

    for (std::ptrdiff_t i = 0; i < n; ++i)
    {
        const auto from = std::max<std::ptrdiff_t> (0, i - reach), to = std::min (n, i + reach + 1);
        const auto total = [&] (const std::vector<double>& v) { return std::accumulate (v.begin() + from, v.begin() + to, 0.0); };

        // Share of onsets on the grid, corrected for what random timing would hit anyway.
        const auto count = total (counts);
        const auto above = count > 0.0 ? (total (hits) - total (chance)) / std::max (1.0e-9, count - total (chance)) : 0.0;
        const auto evidence = 1.0 - std::exp (-count / 3.0);
        const auto steadiness = std::exp (-total (wobble) / static_cast<double> (to - from) / 0.08);
        result.push_back (std::clamp (above, 0.0, 1.0) * evidence * steadiness);
    }

    return result;
}

std::pair<int, double> findDownbeat (const std::vector<double>& beats, const std::vector<Onset>& onsets, int beatsPerBar, double minConfidence)
{
    std::vector<double> sum (static_cast<std::size_t> (beatsPerBar), 0.0), count (sum);

    for (std::size_t i = 0; i < beats.size() && beats[i] < onsets.back().time + 0.07; ++i)
    {
        const auto* o = nearestOnset (onsets, beats[i]);
        const auto phase = i % static_cast<std::size_t> (beatsPerBar);
        count[phase] += 1.0;

        if (std::abs (o->time - beats[i]) < 0.07)
            sum[phase] += o->accent + (60 - std::min (60, o->lowestPitch)) / 24.0;
    }

    for (std::size_t p = 0; p < sum.size(); ++p)
        sum[p] /= std::max (1.0, count[p]);

    const auto bestPhase = std::max_element (sum.begin(), sum.end()) - sum.begin();
    auto others = sum;
    others.erase (others.begin() + bestPhase);
    const auto second = *std::max_element (others.begin(), others.end());
    const auto best = sum[static_cast<std::size_t> (bestPhase)];
    const auto enoughBars = std::min (1.0, static_cast<double> (beats.size()) / (4.0 * beatsPerBar));
    const auto confidence = best > 0.0 ? std::min (1.0, 2.0 * (best - second) / best) * enoughBars : 0.0;

    // Without a clear accent the first played beat is the least surprising bar start.
    if (confidence < minConfidence)
    {
        const auto firstPlayed = std::abs (beats.front() - onsets.front().time) < std::abs (beats[1] - onsets.front().time) ? 0 : 1;
        return { firstPlayed, confidence };
    }

    return { static_cast<int> (bestPhase), confidence };
}

} // namespace flow::beat_model
