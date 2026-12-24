#pragma once

#include "flow/MidiRecorder.h"
#include "flow/PadTrigger.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <bitset>

/** Every message from the keyboard comes in here. It goes on to the recorder and to the sound,
    except what the pad or key for new parts sends: that is neither recorded nor heard. */
class MidiGate
{
public:
    /** `heard` gets everything that is recorded as well, on the MIDI thread. */
    MidiGate (flow::MidiRecorder&, std::function<void (const juce::MidiMessage&)> heard);

    /** For the MIDI thread. */
    void receive (const juce::MidiMessage&);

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

protected:
    ~MidiGate() = default;

    /** The device is gone: ends what it was still holding, because it can no longer do so itself.
        Only when nothing calls `receive` any more. */
    void letGo (std::int64_t clockNs);

private:
    void pass (const juce::MidiMessage&, std::int64_t clockNs);

    flow::MidiRecorder& recorder;
    const std::function<void (const juce::MidiMessage&)> heard;

    std::array<std::bitset<128>, 16> keysDown;          ///< MIDI thread. Never contains the pad for new parts.
    std::bitset<16> pedalsDown;
    std::atomic<juce::uint32> received { 0 };

    std::atomic<Pedal> sustain { Pedal::neverSeen };
    std::atomic<std::uint32_t> partPadCode { 0 };
    std::atomic<bool> learning { false };
    std::atomic<std::uint64_t> press { 0 };             ///< A running number in the high half, the pad code in the low half.
    std::atomic<std::int64_t> pressNs { 0 };
    std::uint64_t pressTaken = 0;
};
