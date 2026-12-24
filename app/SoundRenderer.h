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

    /** An instrument replaces the piano and the other way round; neither is silence. */
    void setInstrument (std::unique_ptr<juce::AudioProcessor>);
    void setPiano (std::unique_ptr<juce::Synthesiser>);
    juce::AudioProcessor* currentInstrument() const { return instrument.get(); }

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
    void releaseNotes();

    // Shared with the audio thread. The message thread only holds this lock to exchange pointers.
    juce::SpinLock exchange;
    std::unique_ptr<juce::AudioProcessor> instrument;
    std::unique_ptr<juce::Synthesiser> piano;
    std::unique_ptr<flow::Playback> score;
    flow::LiveClick liveClick;
    std::int64_t playNs = 0, passes = 0;
    bool shouldRelease = false;

    std::atomic<bool> ready { false }, playing { false };
    std::atomic<std::int64_t> positionNs { 0 }, beganNs { 0 };

    // Audio thread only.
    juce::MidiMessageCollector keyboard;
    juce::MidiBuffer messages;
    juce::AudioBuffer<float> buffer;
    std::array<std::array<bool, 128>, 16> sounding {};
    double sampleRate = 44100.0;
    int blockSize = 512;
    struct Tick { int wait = 0, left = 0; double phase = 0.0, step = 0.0; float level = 0.0f, fade = 0.0f; } tick;

    JUCE_DECLARE_NON_COPYABLE (SoundRenderer)
};
