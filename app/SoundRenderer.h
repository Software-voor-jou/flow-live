#pragma once

#include "flow/Playback.h"

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_processors/juce_audio_processors.h>

/** Turns the keyboard, a take and the beats into sound. Knows no audio device, settings or files,
    so that every sample it makes can be tested.

    `render` is for the audio thread and `play` for the MIDI thread; the rest is for the message thread. */
class SoundRenderer final
{
public:
    SoundRenderer();
    ~SoundRenderer();

    /** Only while nothing is being rendered. */
    void prepare (double sampleRate, int blockSize);
    void release();
    bool isReady() const { return ready.load (std::memory_order_acquire); }
    double rate() const { return sampleRate; }
    int maxBlock() const { return blockSize; }

    /** Slot 0 is what layer 1 sounds like, the others are for layers. A slot that is still empty sounds like slot 0. */
    static constexpr std::size_t numSlots = 9;

    /** An instrument replaces the piano and the other way round; neither is silence. */
    void setInstrument (std::unique_ptr<juce::AudioProcessor>, std::size_t slot = 0);
    void setPiano (std::unique_ptr<juce::Synthesiser>, std::size_t slot = 0);
    void clear (std::size_t slot);
    juce::AudioProcessor* currentInstrument (std::size_t slot = 0) const { return slots[slot].instrument.get(); }

    /** Where the keyboard sounds from now on. Keys that are down stay where they are. */
    void setLiveSlot (std::size_t slot) { liveSlot = slot; }

    /** Sounds a message from the keyboard. Never call it for the part pad. */
    void play (const juce::MidiMessage&);

    void start (flow::Playback, flow::PerformanceTime from);

    /** Something else from the same place on, for corrections and the mix. Notes go on if only the clicks differ. */
    void change (flow::Playback);

    /** The same music with notes added to it: nothing that sounds is interrupted. */
    void extend (flow::Playback);
    void stop();
    bool isPlaying() const { return playing.load(); }
    flow::PerformanceTime position() const { return { positionNs.load() }; }

    /** When playback would have begun at the start of its loop, had it never been cut short: the
        clock on which a layer is recorded. */
    std::int64_t loopBeganNs() const { return beganNs.load(); }

    /** Called on the audio thread when a take has played to its end. */
    std::function<void()> onEnd;

    /** The next beat of the player, on the clock of the MIDI messages. */
    void expectBeat (flow::LiveClick::Beat);
    void forgetBeats();

    /** `heardAtNs`: when this block will be heard, on the same clock. */
    void render (float* const* out, int numOut, int numSamples, std::int64_t heardAtNs);

    std::atomic<bool> clickOn { true };
    std::atomic<float> clickGain { 0.5f }, soundGain { 0.8f };

private:
    void replace (flow::Playback, bool mayInterrupt);
    void prepareInstrument (juce::AudioProcessor&) const;
    void collectPlayback (int numSamples, std::int64_t heardAtNs);
    void renderSound (int numSamples);
    void startClick (int offset, bool accent);
    void renderClick (float* const* out, int numOut, int numSamples);
    void fill (std::size_t slot, std::unique_ptr<juce::AudioProcessor>, std::unique_ptr<juce::Synthesiser>, bool filled);
    void releaseNotes (std::size_t slot);
    void collectKeyboard (int numSamples);

    // Shared with the audio thread. The message thread only holds this lock to exchange pointers.
    juce::SpinLock exchange;
    struct Slot
    {
        std::unique_ptr<juce::AudioProcessor> instrument;
        std::unique_ptr<juce::Synthesiser> piano;
        bool filled = false;

        // Audio thread only.
        juce::MidiBuffer messages;
        std::array<std::array<bool, 128>, 16> sounding {};  ///< Of the playback for this slot, wherever it sounds.
        std::size_t target = 0;                             ///< Where it sounds: here, or in slot 0 while this one is empty.
    };
    std::array<Slot, numSlots> slots;
    std::unique_ptr<flow::Playback> score;
    flow::LiveClick liveClick;
    std::int64_t playNs = 0, passes = 0;
    bool shouldRelease = false;

    std::atomic<std::size_t> liveSlot { 0 };
    std::atomic<bool> ready { false }, playing { false };
    std::atomic<std::int64_t> positionNs { 0 }, beganNs { 0 };

    // Audio thread only.
    juce::MidiMessageCollector keyboard;
    juce::MidiBuffer played;
    juce::AudioBuffer<float> buffer, mix;
    std::array<std::array<std::size_t, 128>, 16> keyIn {};  ///< The slot in which a key went down.
    std::array<bool, 16> pedalDown {};
    std::size_t keyboardIn = 0;
    double sampleRate = 44100.0;
    int blockSize = 512;
    struct Tick { int wait = 0, left = 0; double phase = 0.0, step = 0.0; float level = 0.0f, fade = 0.0f; } tick;

    JUCE_DECLARE_NON_COPYABLE (SoundRenderer)
};
