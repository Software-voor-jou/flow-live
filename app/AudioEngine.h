#pragma once

#include "flow/Click.h"

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_processors/juce_audio_processors.h>

/** Makes what is played audible: a piano or an Audio Unit, a click, and playback of a take.

    All public functions are for the message thread, except `play`. */
class AudioEngine final : private juce::AudioIODeviceCallback, private juce::AsyncUpdater
{
public:
    AudioEngine();
    ~AudioEngine() override;

    //==============================================================================
    struct Sound { juce::String id, name; };

    /** No sound, the built-in piano, and every Audio Unit instrument on this Mac. */
    std::vector<Sound> sounds() const;
    juce::String currentSound() const { return soundId; }

    /** Loading an Audio Unit takes a moment; until then the previous sound is gone and nothing sounds. */
    void selectSound (const juce::String& id);

    /** Called when a sound is ready or could not be loaded; the text is empty when all is well. */
    std::function<void (const juce::String& problem)> onSoundChanged;

    bool hasEditor() const { return instrument != nullptr; }
    void showEditor();

    juce::StringArray outputs() const;
    juce::String currentOutput() const;
    juce::String selectOutput (const juce::String& name);       ///< Returns what went wrong, or nothing.

    juce::Array<int> bufferSizes() const;                       ///< In samples; what this output supports.
    int currentBufferSize() const;
    juce::String selectBufferSize (int samples);
    juce::Array<double> sampleRates() const;
    double currentSampleRate() const;
    juce::String selectSampleRate (double);
    double outputDelayMs() const;                               ///< From a key to the output, as the output reports it.

    bool isRunning() const { return running.load(); }

    //==============================================================================
    /** Sounds a message from the keyboard. For the MIDI thread; never call it for the part pad. */
    void play (const juce::MidiMessage&);

    void start (std::vector<flow::MidiEvent>, std::vector<flow::Click>, flow::PerformanceTime from);
    void setClicks (std::vector<flow::Click>);
    void stop();
    bool isPlaying() const { return playing.load(); }
    flow::PerformanceTime position() const { return { positionNs.load() }; }

    /** The next beat of the player, on the clock of the MIDI messages. */
    void expectBeat (flow::LiveClick::Beat);
    void forgetBeats();

    //==============================================================================
    bool clickIsOn() const { return clickOn.load(); }
    void setClickOn (bool);
    float clickLevel() const { return clickGain.load(); }
    void setClickLevel (float level) { clickGain = level; }
    float soundLevel() const { return soundGain.load(); }
    void setSoundLevel (float level) { soundGain = level; }
    void saveLevels() const;

private:
    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const*, int, int, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void handleAsyncUpdate() override;

    void collectPlayback (int numSamples);
    void renderSound (int numSamples);
    void startClick (int offset, bool accent);
    void renderClick (float* const* out, int numOut, int numSamples);
    void releaseNotes();

    juce::String apply (juce::AudioDeviceManager::AudioDeviceSetup);
    void prepare (juce::AudioProcessor&) const;
    void install (std::unique_ptr<juce::AudioPluginInstance>);
    void useBuiltIn (const juce::String& id);
    juce::File stateFile (const juce::String& id) const;
    void saveState();

    juce::AudioPluginFormatManager formats;
    juce::AudioDeviceManager devices;
    juce::String soundId;
    int loadRequest = 0;                    ///< Results of older requests are ignored.
    std::unique_ptr<juce::DocumentWindow> editor;

    // Shared with the audio thread. The message thread only holds this lock to exchange pointers.
    juce::SpinLock exchange;
    std::unique_ptr<juce::AudioPluginInstance> instrument;
    std::unique_ptr<juce::Synthesiser> piano;
    struct Score { std::vector<flow::MidiEvent> events; std::vector<flow::Click> clicks; std::int64_t endNs = 0; };
    std::unique_ptr<Score> score;
    flow::LiveClick liveClick;
    std::int64_t playNs = 0;
    bool shouldRelease = false;

    std::atomic<bool> running { false }, playing { false }, clickOn { true };
    std::atomic<std::int64_t> positionNs { 0 };
    std::atomic<float> clickGain { 0.5f }, soundGain { 0.8f };

    // Audio thread only.
    juce::MidiMessageCollector keyboard;
    juce::MidiBuffer messages;
    juce::AudioBuffer<float> buffer;
    std::array<std::array<bool, 128>, 16> sounding {};
    double sampleRate = 44100.0;
    int blockSize = 512;
    struct Tick { int wait = 0, left = 0; double phase = 0.0, step = 0.0; float level = 0.0f, fade = 0.0f; } tick;

    JUCE_DECLARE_WEAK_REFERENCEABLE (AudioEngine)
};
