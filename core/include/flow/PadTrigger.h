#pragma once

#include "flow/Midi.h"

#include <optional>

namespace flow
{

/** One pad, button or key on a MIDI device. */
struct PadId
{
    enum class Type : std::uint8_t { note, controller };

    Type type = Type::note;
    std::uint8_t channel = 0;               ///< 0-based.
    std::uint8_t number = 0;

    /** For settings files and atomics; never zero. */
    std::uint32_t code() const { return 0x10000u | static_cast<std::uint32_t> (type) << 12 | static_cast<std::uint32_t> (channel) << 8 | number; }
    static std::optional<PadId> fromCode (std::uint32_t);

    /** Pads normally send on channel 10. A note on another channel is probably an ordinary key,
        which could then no longer be used for playing. */
    bool isProbablyKey() const { return type == Type::note && channel != 9; }

    bool operator== (const PadId&) const = default;
};

/** The pad that this message presses, if it is one that can start a part. Wheels, pedals and
    volume are for playing and never count. */
std::optional<PadId> pressedPad (const std::uint8_t* data, std::size_t size);

/** True for everything a pad sends: pressing, releasing and pressure. */
bool isSentBy (PadId, const std::uint8_t* data, std::size_t size);

} // namespace flow
