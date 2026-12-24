#pragma once

#include "SoundRenderer.h"

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_processors/juce_audio_processors.h>

/** Makes what is played audible: a piano or an Audio Unit, a click, and playback of a take.

    Chooses the sound and the output; SoundRenderer makes the sound itself.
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

    bool hasEditor() const { return renderer.currentInstrument() != nullptr; }
    void showEditor();

    //==============================================================================
    // Layers have instruments of their own. They are loaded as soon as playback or `playLive` asks for
    // them; until then the layer sounds like layer 1.

    /** Where the keyboard sounds: for a layer that is about to be recorded, or nothing for layer 1. */
    void playLive (std::optional<flow::Voice>);

    /** Loads what this needs, so that it is there when playback begins, and lets go of the rest. */
    void prepareFor (flow::Playback);

    bool hasEditor (const flow::Voice&) const;

    /** `done` gets the sound with its new settings, if they were changed. */
    void showEditor (const flow::Voice&, std::function<void (flow::LayerSound)> done);

    /** Reports what was changed so far in an editor that is still open, before saving for example. */
    void commitEditor() { if (editor != nullptr && editorCommit) editorCommit(); }

    juce::String nameOf (const flow::LayerSound&) const;

    /** A sound of a layer could not be loaded. */
    std::function<void (const juce::String& problem)> onLayerProblem;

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

    bool isRunning() const { return renderer.isReady(); }

    //==============================================================================
    // What sounds; see SoundRenderer.
    void play (const juce::MidiMessage& m) { renderer.play (m); }
    void start (flow::Playback p, flow::PerformanceTime from) { assign (p); renderer.start (std::move (p), from); }
    void change (flow::Playback p) { assign (p); renderer.change (std::move (p)); }
    void extend (flow::Playback p) { assign (p); renderer.extend (std::move (p)); }
    std::int64_t loopBeganNs() const { return renderer.loopBeganNs(); }
    void stop() { renderer.stop(); }
    bool isPlaying() const { return renderer.isPlaying(); }
    flow::PerformanceTime position() const { return renderer.position(); }
    void expectBeat (flow::LiveClick::Beat beat) { renderer.expectBeat (beat); }
    void forgetBeats() { renderer.forgetBeats(); }

    //==============================================================================
    bool clickIsOn() const { return renderer.clickOn.load(); }
    void setClickOn (bool);
    float clickLevel() const { return renderer.clickGain.load(); }
    void setClickLevel (float level) { renderer.clickGain = level; }
    float soundLevel() const { return renderer.soundGain.load(); }
    void setSoundLevel (float level) { renderer.soundGain = level; }
    void saveLevels() const;

private:
    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const*, int, int, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void handleAsyncUpdate() override;

    juce::String apply (juce::AudioDeviceManager::AudioDeviceSetup);
    void useBuiltIn (const juce::String& id);

    using Created = std::function<void (std::unique_ptr<juce::AudioPluginInstance>, const juce::String& error)>;
    void create (const juce::String& id, Created);

    /** Finds or makes room for every instrument that the playback needs. */
    void assign (flow::Playback&);
    std::size_t find (const flow::Voice&) const;
    void load (std::size_t slot);
    void clearSlot (std::size_t slot);
    void renewCopies();
    void openEditor (std::size_t slot, std::function<void()> closed);
    juce::File stateFile (const juce::String& id) const;
    void saveState();

    SoundRenderer renderer;                 ///< First, so that it outlives the device that calls it.
    juce::AudioPluginFormatManager formats;
    juce::AudioDeviceManager devices;
    juce::String soundId;
    int loadRequest = 0;                    ///< Results of older requests are ignored.
    int loading = 0;
    juce::String crashed;                   ///< Brought the app down while loading; not tried again until the next launch.

    struct Slot { flow::LayerSound sound; int copy = 0; int request = 0; };     ///< Empty when `copy` is 0.
    std::array<Slot, SoundRenderer::numSlots> layerSlots;                       ///< The first is layer 1 and not used here.
    std::array<bool, SoundRenderer::numSlots> needed {};                        ///< By the latest playback.
    std::size_t liveSlot = 0;

    std::unique_ptr<juce::DocumentWindow> editor;
    std::size_t editorSlot = 0;
    std::function<void()> editorCommit;

    JUCE_DECLARE_WEAK_REFERENCEABLE (AudioEngine)
};
