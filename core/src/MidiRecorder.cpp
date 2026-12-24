#include "flow/MidiRecorder.h"

#include <algorithm>

namespace flow
{

MidiRecorder::MidiRecorder() : slots (std::make_unique<Slot[]> (capacity)) {}

void MidiRecorder::start (std::int64_t clockNs)
{
    startNs = clockNs;
    waiting = false;
    begin();
}

void MidiRecorder::startAtFirstNote()
{
    startNs = 0;
    waiting = true;
    begin();
}

void MidiRecorder::begin()
{
    readIndex.store (writeIndex.load (std::memory_order_acquire), std::memory_order_release);
    overflowed = 0;
    unsupported = 0;
    adjusted = 0;
    settings.clear();
    lastNs = 0;
    recording.store (true, std::memory_order_release);
}

void MidiRecorder::stop() { recording.store (false, std::memory_order_release); }

void MidiRecorder::push (std::int64_t clockNs, const std::uint8_t* data, std::size_t size) noexcept
{
    if (! recording.load (std::memory_order_acquire))
        return;

    // System realtime (clock, active sensing) is transport chatter, not performance data.
    if (size > 0 && data[0] >= 0xf8)
        return;

    if (! isValidChannelMessage (data, size))
    {
        unsupported.fetch_add (1, std::memory_order_relaxed);
        return;
    }

    const auto w = writeIndex.load (std::memory_order_relaxed);

    if (w - readIndex.load (std::memory_order_acquire) >= capacity)
    {
        overflowed.fetch_add (1, std::memory_order_relaxed);
        return;
    }

    auto& slot = slots[w % capacity];
    slot.clockNs = clockNs;
    slot.size = static_cast<std::uint8_t> (size);
    slot.bytes = { data[0], data[1], size == 3 ? data[2] : std::uint8_t { 0 } };
    writeIndex.store (w + 1, std::memory_order_release);
}

void MidiRecorder::keepSetting (const Slot& slot)
{
    const auto type = slot.bytes[0] & 0xf0;
    const auto isController = type == 0xb0;

    if (type < 0xb0)    // Note releases and key pressure belong to notes that are not in the take.
        return;

    std::erase_if (settings, [&] (const MidiEvent& e)
    {
        return e.bytes[0] == slot.bytes[0] && (! isController || e.bytes[1] == slot.bytes[1]);
    });

    settings.push_back ({ {}, slot.bytes, slot.size });
}

void MidiRecorder::drain (std::vector<MidiEvent>& destination)
{
    const auto end = writeIndex.load (std::memory_order_acquire);
    auto r = readIndex.load (std::memory_order_relaxed);

    for (; r != end; ++r)
    {
        const auto& slot = slots[r % capacity];

        if (waiting)
        {
            const auto startsNote = (slot.bytes[0] & 0xf0) == 0x90 && slot.bytes[2] > 0;

            if (! startsNote)
            {
                keepSetting (slot);
                continue;
            }

            waiting = false;
            startNs = slot.clockNs;
            destination.insert (destination.end(), settings.begin(), settings.end());
            settings.clear();
        }

        const auto raw = slot.clockNs - startNs;
        const auto ns = std::max (raw, lastNs);

        if (ns != raw)
            ++adjusted;

        lastNs = ns;
        destination.push_back ({ { ns }, slot.bytes, slot.size });
    }

    readIndex.store (r, std::memory_order_release);
}

MidiRecorder::Counters MidiRecorder::counters() const
{
    return { overflowed.load(), unsupported.load(), adjusted };
}

} // namespace flow
