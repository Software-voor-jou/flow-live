#include "MidiInputController.h"

MidiInputController::MidiInputController (flow::MidiRecorder& r, std::function<void (const juce::MidiMessage&)> h) : recorder (r), heard (std::move (h))
{
    refresh();
    connection = juce::MidiDeviceListConnection::make ([this]
    {
        refresh();
        if (onDevicesChanged) onDevicesChanged();
    });
}

MidiInputController::~MidiInputController()
{
    connection.reset();
    input.reset();
}

std::int64_t MidiInputController::nowNs()
{
    return static_cast<std::int64_t> (juce::Time::getMillisecondCounterHiRes() * 1.0e6);
}

bool MidiInputController::open (const juce::String& identifier)
{
    input.reset();
    preferred = identifier;
    sustain = Pedal::neverSeen;

    if (identifier.isNotEmpty())
        input = juce::MidiInput::openDevice (identifier, this);

    if (input != nullptr)
        input->start();

    return input != nullptr;
}

void MidiInputController::refresh()
{
    available = juce::MidiInput::getAvailableDevices();

    const auto present = [this] (const juce::String& id)
    {
        return std::any_of (available.begin(), available.end(), [&] (const auto& d) { return d.identifier == id; });
    };

    if (input != nullptr && ! present (input->getIdentifier()))
        input.reset();

    // Reconnecting the same keyboard resumes it; a different one is only chosen on first use.
    if (input == nullptr && ! available.isEmpty())
    {
        if (preferred.isEmpty())
            open (available.getFirst().identifier);
        else if (present (preferred))
            open (juce::String (preferred));
    }
}

std::optional<MidiInputController::Press> MidiInputController::takePress()
{
    const auto latest = press.load (std::memory_order_acquire);
    if (latest == pressTaken) return {};

    pressTaken = latest;
    const auto pad = flow::PadId::fromCode (static_cast<std::uint32_t> (latest));
    return pad ? std::optional (Press { *pad, pressNs.load (std::memory_order_relaxed) }) : std::nullopt;
}

void MidiInputController::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& message)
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

    recorder.push (clockNs, message.getRawData(), size);
    if (! message.isSysEx()) heard (message);
}
