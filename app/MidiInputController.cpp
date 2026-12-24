#include "MidiInputController.h"

MidiInputController::MidiInputController (flow::MidiRecorder& r, std::function<void (const juce::MidiMessage&)> h) : MidiGate (r, std::move (h))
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
    letGo (nowNs());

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
    {
        input.reset();
        letGo (nowNs());
    }

    // Reconnecting the same keyboard resumes it; a different one is only chosen on first use.
    if (input == nullptr && ! available.isEmpty())
    {
        if (preferred.isEmpty())
            open (available.getFirst().identifier);
        else if (present (preferred))
            open (juce::String (preferred));
    }
}
