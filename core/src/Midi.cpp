#include "flow/Midi.h"

#include <algorithm>
#include <optional>

namespace flow
{

bool isValidChannelMessage (const std::uint8_t* data, std::size_t size)
{
    if (data == nullptr || size < 2 || size > 3 || data[0] < 0x80 || data[0] >= 0xf0)
        return false;

    const auto status = data[0] & 0xf0;
    const std::size_t expected = (status == 0xc0 || status == 0xd0) ? 2 : 3;

    return size == expected && std::all_of (data + 1, data + size, [] (auto b) { return b < 0x80; });
}

std::vector<Note> extractNotes (const std::vector<MidiEvent>& events)
{
    return extractNotes (events, events.empty() ? PerformanceTime {} : events.back().time);
}

std::vector<Note> extractNotes (const std::vector<MidiEvent>& events, PerformanceTime now)
{
    struct Active { std::size_t index = 0; bool keyDown = false; };

    std::vector<Note> notes;
    std::array<std::array<std::optional<Active>, 128>, 16> active;
    std::array<bool, 16> pedal {};

    for (const auto& e : events)
    {
        const auto ch = static_cast<std::size_t> (e.channel());

        if (e.isNoteOn())
        {
            auto& slot = active[ch][e.bytes[1]];

            if (slot)
                notes[slot->index].end = e.time;

            slot = Active { notes.size(), true };
            notes.push_back ({ e.time, e.time, e.bytes[1], e.bytes[2], e.channel() });
        }
        else if (e.isNoteOff())
        {
            if (auto& slot = active[ch][e.bytes[1]])
            {
                slot->keyDown = false;

                if (! pedal[ch])
                {
                    notes[slot->index].end = e.time;
                    slot.reset();
                }
            }
        }
        else if (e.isSustain())
        {
            pedal[ch] = e.bytes[2] >= 64;

            if (! pedal[ch])
                for (auto& slot : active[ch])
                    if (slot && ! slot->keyDown)
                    {
                        notes[slot->index].end = e.time;
                        slot.reset();
                    }
        }
    }

    for (auto& channel : active)
        for (auto& slot : channel)
            if (slot)
                notes[slot->index].end = now;

    std::stable_sort (notes.begin(), notes.end(), [] (const auto& a, const auto& b) { return a.start < b.start; });
    return notes;
}

} // namespace flow
