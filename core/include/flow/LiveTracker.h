#pragma once

#include "flow/Interpretation.h"

#include <memory>

namespace flow
{

/** What is known while playing. This is the contract for everything that follows the player:
    later phases use this struct, never the tracker itself. */
struct LiveState
{
    PerformanceTime now;                ///< Everything played before this moment has been considered.

    bool tempoKnown = false;            ///< Stays true once found; watch `confidence` for doubt.
    double bpm = 0.0;                   ///< Felt beats per minute over the last bars, see Meter.

    /** `bpm` as it was when each beat began. What is in here never changes again. */
    struct TempoPoint { PerformanceTime time; double bpm = 0.0; };
    std::vector<TempoPoint> tempoLine;

    double confidence = 0.0;            ///< Of tempo and beat, 0..1. Falls during rests and unclear playing.
    PerformanceTime nextBeat;           ///< Predicted, always later than `now`.
    BarPosition position;               ///< Of `now`.

    std::string chord;                  ///< Sounding now; empty means unknown.
    double chordConfidence = 0.0;

    /** The take so far, in the same form as the analysis afterwards. */
    Interpretation interpretation;

    /** Beats and chords before this no longer change while playing. */
    PerformanceTime settledUntil;
};

/** Follows tempo, beat and chords during a performance, using only what has already been played.

    Works in fixed steps of musical-clock time, so the same events give the same result however
    the calls are spread out. Not for realtime threads: use one worker thread. */
class LiveTracker
{
public:
    static constexpr std::int64_t stepNs = 100'000'000;

    explicit LiveTracker (Meter);
    ~LiveTracker();

    /** Events in order of time. An event must be added before `advance` passes its time. */
    void add (const MidiEvent&);

    /** A new part begins, so the tempo may be another one. Without this it is held: within a part
        the player only breathes, and halftime, double time or triplets are other note values. */
    void allowNewTempo();

    /** Considers everything up to `now`, in whole steps. */
    const LiveState& advance (PerformanceTime now);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace flow
