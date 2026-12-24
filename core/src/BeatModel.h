#pragma once

#include "flow/Midi.h"

#include <array>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

/*  The model shared by the analysis afterwards (TempoAnalysis) and while playing (LiveTracker).

    Every onset is explained as noise around a beat or a subdivision of a beat (a Poisson process
    whose rate peaks at those positions). Dynamic programming finds the most likely sequence of
    beats, where the period may drift a little from beat to beat. The beats are then fitted to the
    notes with a smoothness constraint on tempo, so that ritardandi end up in the tempo map while
    small timing deviations remain visible as deviations from it. */
namespace flow::beat_model
{

inline constexpr double frame = 0.010;                          // s, time resolution of the search
inline constexpr int minPeriod = 27, maxPeriod = 150;           // frames: 222 .. 40 BPM
inline constexpr int numPeriods = maxPeriod - minPeriod + 1;
inline constexpr double chordWindow = 0.045;                    // s, notes that count as one onset
inline constexpr double knownThreshold = 0.48;                  // random notes stay below this
inline constexpr std::size_t minOnsets = 6;

struct Peak { double position, rate; };

/** Where notes are expected within a beat, and how many. */
struct Pulse
{
    std::array<Peak, 9> peaks;
    double ratePerBeat;         ///< Sum of the rates; the two on-beat peaks are shared with the neighbours.
    double preferredPeriod;     ///< s
    int gridPerBeat;            ///< Finest subdivision that counts as "on the grid".
};

const Pulse& pulseFor (bool compound);

/** The same pulse once the tempo is known. Triplets and sextuplets are then expected as well; while
    searching for a tempo they would only invite confusion. */
const Pulse& knownPulseFor (const Pulse&);

/** `salience` steers the beat search, `accent` the search for the start of the bar. */
struct Onset { double time, salience, accent; int lowestPitch; };

/** Loudness and depth of a group of notes, before comparison with its surroundings. */
double rawAccent (double velocityWeight, int lowestPitch);
Onset makeOnset (double time, double raw, double medianRaw, int lowestPitch);
std::vector<Onset> findOnsets (const std::vector<Note>&);

/** Forward search over beat position and period. Works through time once, so onsets can be added
    while they are being played. Memory grows with about 12 kB per second of music. */
class BeatLattice
{
public:
    /** A beat at `frame` that ended a period of `state + minPeriod` frames. */
    struct Cell { int frame = -1, state = 0; };

    BeatLattice (const Pulse&, double firstOnsetTime);

    int frameAtOrAfter (double time) const;
    double timeOf (int f) const { return origin + f * frame; }

    /** Onsets must arrive in order, before the frames that follow them are processed. */
    void add (const Onset&);
    void advanceTo (int endFrame);

    /** From here on, the player is expected to breathe around this period. Long notes and halftime
        then keep the pulse, while clear notes can still pull it along. Loosely: another tempo is
        quite possible, as at the start of a new part. */
    void expectPeriod (double seconds, bool loosely = false);

    /** The best path whose last beat is the first one after `lastOnsetTime`. */
    Cell bestEnd (double lastOnsetTime) const;

    /** The best path up to now, counting the notes played since its last beat. */
    Cell bestCurrent() const;

    /** Beat times of the path ending in a cell, oldest first. */
    std::vector<double> beatsUpTo (Cell, std::size_t maxBeats = static_cast<std::size_t> (-1)) const;

private:
    using Scores = std::array<float, numPeriods>;
    const Scores& scoresAt (int f) const { return ring[static_cast<std::size_t> (f % (maxPeriod + 1))]; }

    const Pulse* pulse;
    double origin;
    int firstFrame, processed = 0;
    std::vector<Onset> onsets;
    std::vector<std::size_t> onsetsBefore;      ///< Per frame, the number of onsets earlier than it.
    std::vector<Scores> ring;                   ///< Scores only look back one period.
    std::vector<std::uint8_t> back;             ///< Previous state, for every frame and state.
    std::array<double, numPeriods> prior {};
    std::array<Scores, numPeriods> change {};
    std::array<std::pair<int, int>, numPeriods> reachable {};
};

/** The pulse at this moment, judged by what was played up to now. */
struct CurrentPulse
{
    std::vector<double> beats, confidences;
    std::vector<Onset> onsets;              ///< The ones these beats were fitted to.
    double confidence = 0.0;                ///< Of the last six beats.
    double period = 0.0, average = 0.0;     ///< Of the last beat, and over the last six.
    bool isFresh = false;                   ///< Notes were played just now; otherwise there is nothing new to learn.
};

std::optional<CurrentPulse> currentPulse (const BeatLattice&, const std::vector<Onset>&, double now, int gridPerBeat);

/** The tempo the player breathes around. It follows slowing down and speeding up, but not a change
    of note value, and stays put when there is little to go by. */
class HomeTempo
{
public:
    /** Zero while unknown. */
    double seconds() const { return period; }
    void follow (const CurrentPulse&, double elapsed);
    void forget() { period = 0.0; }

private:
    double period = 0.0;
};

/** How well the notes fit the beats and their usual divisions, triplets included, 0..1. */
double shareOnGrid (const std::vector<double>& beats, const std::vector<Onset>&, bool compound);

const Onset* nearestOnset (const std::vector<Onset>&, double time);

/** Fits beats to the notes with a preference for even tempo. The first `numFixed` stay where they are. */
std::vector<double> smoothBeats (const std::vector<double>& beats, const std::vector<Onset>&, std::size_t numFixed = 0);
std::vector<double> beatConfidences (const std::vector<double>& beats, const std::vector<Onset>&, int gridPerBeat);

/** Which beat of the bar comes first? Returns the index of the first downbeat, and a confidence.
    Below `minConfidence` the first played beat is taken, the least surprising choice. */
std::pair<int, double> findDownbeat (const std::vector<double>& beats, const std::vector<Onset>&, int beatsPerBar, double minConfidence = 0.1);

} // namespace flow::beat_model
