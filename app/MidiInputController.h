#pragma once

#include "MidiGate.h"

#include <juce_audio_devices/juce_audio_devices.h>

/** Owns the open MIDI input and passes its messages through the gate. */
class MidiInputController final : public MidiGate, private juce::MidiInputCallback
{
public:
    MidiInputController (flow::MidiRecorder&, std::function<void (const juce::MidiMessage&)> heard);
    ~MidiInputController() override;

    /** Called on the message thread when devices come and go. */
    std::function<void()> onDevicesChanged;

    juce::Array<juce::MidiDeviceInfo> devices() const { return available; }
    juce::String currentIdentifier() const            { return input != nullptr ? input->getIdentifier() : juce::String(); }
    juce::String currentName() const                  { return input != nullptr ? input->getName() : juce::String(); }
    bool open (const juce::String& identifier);

    /** The clock used for message timestamps. */
    static std::int64_t nowNs();

private:
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m) override { receive (m); }
    void refresh();

    juce::Array<juce::MidiDeviceInfo> available;
    juce::String preferred;
    std::unique_ptr<juce::MidiInput> input;
    juce::MidiDeviceListConnection connection;
};
