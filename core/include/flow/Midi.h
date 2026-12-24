#pragma once

#include "flow/Time.h"

#include <array>
#include <cstdint>
#include <vector>

namespace flow
{

/** A recorded channel message, exactly as received. */
struct MidiEvent
{
    PerformanceTime time;
    std::array<std::uint8_t, 3> bytes {};
    std::uint8_t size = 0;

    std::uint8_t status() const  { return static_cast<std::uint8_t> (bytes[0] & 0xf0); }
    std::uint8_t channel() const { return static_cast<std::uint8_t> (bytes[0] & 0x0f); }
    bool isNoteOn() const        { return size == 3 && status() == 0x90 && bytes[2] > 0; }
    bool isNoteOff() const       { return size == 3 && (status() == 0x80 || (status() == 0x90 && bytes[2] == 0)); }
    bool isSustain() const       { return size == 3 && status() == 0xb0 && bytes[1] == 64; }

    bool operator== (const MidiEvent&) const = default;
};

/** True for a complete, well-formed channel message: the only kind phase 1 records. */
bool isValidChannelMessage (const std::uint8_t* data, std::size_t size);

/** Derived view of a note. `end` includes sustain-pedal ringing. */
struct Note
{
    PerformanceTime start;
    PerformanceTime end;
    int pitch = 0;
    int velocity = 0;
    int channel = 0;
};

/** Pairs note-ons and note-offs. Notes still held at the end of the take end at the last event.
    The result is ordered by start time; the source events are not modified. */
std::vector<Note> extractNotes (const std::vector<MidiEvent>& events);

/** The same while still playing: notes that are held now end at `now`. */
std::vector<Note> extractNotes (const std::vector<MidiEvent>& events, PerformanceTime now);

} // namespace flow
