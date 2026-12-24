#include "MidiGate.h"

MidiGate::MidiGate (flow::MidiRecorder& r, std::function<void (const juce::MidiMessage&)> h) : recorder (r), heard (std::move (h)) {}

std::optional<MidiGate::Press> MidiGate::takePress()
{
    const auto latest = press.load (std::memory_order_acquire);
    if (latest == pressTaken) return {};

    pressTaken = latest;
    const auto pad = flow::PadId::fromCode (static_cast<std::uint32_t> (latest));
    return pad ? std::optional (Press { *pad, pressNs.load (std::memory_order_relaxed) }) : std::nullopt;
}

void MidiGate::receive (const juce::MidiMessage& message)
{
    const auto size = static_cast<std::size_t> (message.getRawDataSize());

    if (flow::isValidChannelMessage (message.getRawData(), size))
        received.fetch_add (1, std::memory_order_relaxed);

    if (message.isSustainPedalOn()) sustain.store (Pedal::down, std::memory_order_relaxed);
    if (message.isSustainPedalOff()) sustain.store (Pedal::up, std::memory_order_relaxed);

    const auto clockNs = static_cast<std::int64_t> (message.getTimeStamp() * 1.0e9);
    const auto pad = partPad();
    const auto isLearning = learning.load (std::memory_order_acquire);
    const auto isPartPad = pad && flow::isSentBy (*pad, message.getRawData(), size);

    // The only place where MIDI comes in. Whatever uses it, the audio engine included, must be fed
    // below this block: the pad or key for new parts never sounds.
    if (isLearning || isPartPad)
    {
        if (const auto pressed = flow::pressedPad (message.getRawData(), size))
        {
            pressNs.store (clockNs, std::memory_order_relaxed);
            const auto number = (press.load (std::memory_order_relaxed) >> 32) + 1;
            press.store (number << 32 | pressed->code(), std::memory_order_release);
        }

        return;
    }

    pass (message, clockNs);
}

void MidiGate::pass (const juce::MidiMessage& message, std::int64_t clockNs)
{
    if (const auto channel = message.getChannel(); channel > 0)
    {
        const auto c = static_cast<std::size_t> (channel - 1);
        if (message.isNoteOnOrOff()) keysDown[c].set (static_cast<std::size_t> (message.getNoteNumber()), message.isNoteOn());
        if (message.isSustainPedalOn() || message.isSustainPedalOff()) pedalsDown.set (c, message.isSustainPedalOn());
    }

    recorder.push (clockNs, message.getRawData(), static_cast<std::size_t> (message.getRawDataSize()));
    if (! message.isSysEx()) heard (message);
}

void MidiGate::letGo (std::int64_t clockNs)
{
    const auto send = [&] (juce::MidiMessage message)
    {
        message.setTimeStamp (static_cast<double> (clockNs) * 1.0e-9);
        pass (message, clockNs);
    };

    for (int channel = 1; channel <= 16; ++channel)
    {
        const auto c = static_cast<std::size_t> (channel - 1);
        for (int key = 0; key < 128; ++key)
            if (keysDown[c].test (static_cast<std::size_t> (key))) send (juce::MidiMessage::noteOff (channel, key));
        if (pedalsDown.test (c)) send (juce::MidiMessage::controllerEvent (channel, 64, 0));
    }

    sustain = Pedal::neverSeen;
}
