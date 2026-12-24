#include "flow/PadTrigger.h"

namespace flow
{

namespace
{
    /** Modulation, breath, foot, portamento, volume, balance, pan, expression, and the pedals. */
    bool isForPlaying (int controller)
    {
        return (controller >= 1 && controller <= 11) || (controller >= 64 && controller <= 69) || controller >= 120;
    }
}

std::optional<PadId> PadId::fromCode (std::uint32_t code)
{
    PadId id { static_cast<Type> ((code >> 12) & 1u), static_cast<std::uint8_t> ((code >> 8) & 0xfu), static_cast<std::uint8_t> (code & 0x7fu) };
    return id.code() == code ? std::optional (id) : std::nullopt;
}

std::optional<PadId> pressedPad (const std::uint8_t* data, std::size_t size)
{
    if (size != 3 || ! isValidChannelMessage (data, size))
        return {};

    const auto channel = static_cast<std::uint8_t> (data[0] & 0x0f);

    if ((data[0] & 0xf0) == 0x90 && data[2] > 0)
        return PadId { PadId::Type::note, channel, data[1] };

    if ((data[0] & 0xf0) == 0xb0 && data[2] >= 64 && ! isForPlaying (data[1]))
        return PadId { PadId::Type::controller, channel, data[1] };

    return {};
}

bool isSentBy (PadId pad, const std::uint8_t* data, std::size_t size)
{
    if (size != 3 || (data[0] & 0x0f) != pad.channel || data[1] != pad.number)
        return false;

    const auto type = data[0] & 0xf0;
    return pad.type == PadId::Type::controller ? type == 0xb0 : type == 0x80 || type == 0x90 || type == 0xa0;
}

} // namespace flow
