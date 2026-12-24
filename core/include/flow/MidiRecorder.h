#pragma once

#include "flow/Midi.h"

#include <atomic>
#include <cstddef>
#include <memory>
#include <optional>

namespace flow
{

/** Moves MIDI events from one driver thread to the owner thread without locks or allocation.

    `push` may be called from exactly one producer thread at a time; everything else belongs to
    the owner thread. Nothing is lost silently: whatever cannot be stored is counted. */
class MidiRecorder
{
public:
    static constexpr std::size_t capacity = 1u << 16;

    struct Counters
    {
        std::uint64_t overflowed = 0;   ///< Channel messages lost because the queue was full.
        std::uint64_t unsupported = 0;  ///< SysEx and malformed messages, outside phase 1.
        std::uint64_t adjusted = 0;     ///< Timestamps that ran backwards and were clamped.
    };

    MidiRecorder();

    void start (std::int64_t clockNs);

    /** Accepts events now, but lets time zero be the first note that starts.

        Pedals, controllers, bends and program changes from before that note are stored at zero
        with their last value, so a pedal already held down still counts. Releases of notes that
        were pressed before recording are left out. */
    void startAtFirstNote();

    /** The clock at time zero, or nothing while waiting for the first note. Owner thread. */
    std::optional<std::int64_t> startedAt() const { return waiting ? std::nullopt : std::optional (startNs); }

    /** Stops accepting events. Call `drain` once more afterwards: a push may be in flight. */
    void stop();
    bool isRecording() const { return recording.load (std::memory_order_acquire); }

    /** Producer thread. `clockNs` is an absolute monotonic timestamp. */
    void push (std::int64_t clockNs, const std::uint8_t* data, std::size_t size) noexcept;

    /** Appends pending events to `destination` in arrival order. */
    void drain (std::vector<MidiEvent>& destination);

    Counters counters() const;

private:
    struct Slot { std::int64_t clockNs; std::array<std::uint8_t, 3> bytes; std::uint8_t size; };

    void begin();
    void keepSetting (const Slot&);

    std::unique_ptr<Slot[]> slots;
    std::atomic<std::size_t> writeIndex { 0 }, readIndex { 0 };
    std::atomic<bool> recording { false };
    std::atomic<std::uint64_t> overflowed { 0 }, unsupported { 0 };
    std::uint64_t adjusted = 0;
    std::int64_t startNs = 0, lastNs = 0;
    bool waiting = false;
    std::vector<MidiEvent> settings;    ///< Controller state from before the first note.
};

} // namespace flow
