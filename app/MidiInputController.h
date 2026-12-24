#pragma once

#include "flow/MidiRecorder.h"
#include "flow/PadTrigger.h"

#include <juce_audio_devices/juce_audio_devices.h>

/** Owns the open MIDI input and forwards its messages to the recorder,
    except those of the pad that starts a new part. */
class MidiInputController final : private juce::MidiInputCallback
{
public:
    /** `heard` gets everything that is recorded as well, on the MIDI thread. */
    MidiInputController (flow::MidiRecorder&, std::function<void (const juce::MidiMessage&)> heard);
    ~MidiInputController() override;

    /** Called on the message thread when devices come and go. */
    std::function<void()> onDevicesChanged;

    juce::Array<juce::MidiDeviceInfo> devices() const { return available; }
    juce::String currentIdentifier() const            { return input != nullptr ? input->getIdentifier() : juce::String(); }
    juce::String currentName() const                  { return input != nullptr ? input->getName() : juce::String(); }
    bool open (const juce::String& identifier);

    /** The pad for new parts. Nothing it sends is recorded. */
    void setPartPad (std::optional<flow::PadId> pad)  { partPadCode.store (pad ? pad->code() : 0, std::memory_order_release); }
    std::optional<flow::PadId> partPad() const        { return flow::PadId::fromCode (partPadCode.load (std::memory_order_acquire)); }

    /** While learning, every pad and key counts as a press. */
    void setLearning (bool shouldLearn)               { learning.store (shouldLearn, std::memory_order_release); }

    struct Press { flow::PadId pad; std::int64_t clockNs; };

    /** The latest press since the previous call. Message thread. */
    std::optional<Press> takePress();

    /** Number of channel messages received since launch, for the activity light. */
    juce::uint32 activity() const { return received.load (std::memory_order_relaxed); }

    /** What this device has sent for the sustain pedal so far. */
    enum class Pedal { neverSeen, up, down };
    Pedal pedal() const { return sustain.load (std::memory_order_relaxed); }

    /** The clock used for message timestamps. */
    static std::int64_t nowNs();

private:
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
    void refresh();

    flow::MidiRecorder& recorder;
    const std::function<void (const juce::MidiMessage&)> heard;
    juce::Array<juce::MidiDeviceInfo> available;
    juce::String preferred;
    std::unique_ptr<juce::MidiInput> input;
    std::atomic<juce::uint32> received { 0 };

    std::atomic<Pedal> sustain { Pedal::neverSeen };
    std::atomic<std::uint32_t> partPadCode { 0 };
    std::atomic<bool> learning { false };
    std::atomic<std::uint64_t> press { 0 };             ///< A running number in the high half, the pad code in the low half.
    std::atomic<std::int64_t> pressNs { 0 };
    std::uint64_t pressTaken = 0;
    juce::MidiDeviceListConnection connection;
};
