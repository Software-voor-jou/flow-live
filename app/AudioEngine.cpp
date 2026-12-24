#include "AudioEngine.h"

#include "Language.h"
#include "Piano.h"
#include "Settings.h"
#include "Theme.h"

namespace
{
    const char* const noSound = "none";
    const char* const builtInPiano = "piano";
    const char* const instrumentPrefix = "AudioUnit:Synths/";
    const char* const macPiano = "aumu,dls ,appl";              // the General MIDI synth of macOS, which starts as a piano
    constexpr int liveBuffer = 128;

    class EditorWindow final : public juce::DocumentWindow
    {
    public:
        EditorWindow (juce::AudioProcessor& p, std::function<void()> close)
            : juce::DocumentWindow (p.getName(), theme::deep, juce::DocumentWindow::closeButton), onClose (std::move (close))
        {
            setUsingNativeTitleBar (true);
            std::unique_ptr<juce::AudioProcessorEditor> view (p.createEditorAndMakeActive());
            if (view == nullptr) view = std::make_unique<juce::GenericAudioProcessorEditor> (p);
            const auto canResize = view->isResizable();
            setContentOwned (view.release(), true);
            setResizable (canResize, false);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
        }

        ~EditorWindow() override { clearContentComponent(); }
        void closeButtonPressed() override { juce::MessageManager::callAsync (onClose); }

    private:
        std::function<void()> onClose;
    };
}

AudioEngine::AudioEngine()
{
    juce::addDefaultFormatsToManager (formats);
    renderer.onEnd = [this] { triggerAsyncUpdate(); };

    if (const auto s = settings::get ("clickOn"); s.isNotEmpty()) renderer.clickOn = s == "1";
    if (const auto s = settings::get ("clickLevel"); s.isNotEmpty()) renderer.clickGain = s.getFloatValue();
    if (const auto s = settings::get ("soundLevel"); s.isNotEmpty()) renderer.soundGain = s.getFloatValue();

    // A small buffer, because this is played live. What the player chose wins.
    const auto chosenBuffer = settings::get ("audioBuffer").getIntValue();
    const auto chosenRate = settings::get ("audioRate").getDoubleValue();
    juce::AudioDeviceManager::AudioDeviceSetup wanted;
    wanted.bufferSize = chosenBuffer > 0 ? chosenBuffer : liveBuffer;
    wanted.sampleRate = chosenRate;
    wanted.outputDeviceName = settings::get ("audioOutput");
    devices.initialise (0, 2, nullptr, true, {}, wanted.outputDeviceName.isEmpty() ? nullptr : &wanted);

    if (auto* device = devices.getCurrentAudioDevice(); device != nullptr)
    {
        auto setup = devices.getAudioDeviceSetup();
        if (chosenBuffer > 0) setup.bufferSize = chosenBuffer;
        else if (device->getCurrentBufferSizeSamples() > 256) setup.bufferSize = liveBuffer;
        if (chosenRate > 0.0 && device->getAvailableSampleRates().contains (chosenRate)) setup.sampleRate = chosenRate;
        devices.setAudioDeviceSetup (setup, true);
    }

    devices.addAudioCallback (this);

    // A plug-in that brought the app down while loading is not tried again by itself.
    crashed = settings::get ("soundLoading");
    settings::set ("soundLoading", {});
    auto id = settings::get ("sound");
    if (crashed.isNotEmpty() && id == crashed) id = builtInPiano;

    const auto available = sounds();
    const auto exists = [&] (const juce::String& wantedId) { return std::any_of (available.begin(), available.end(), [&] (const auto& s) { return s.id == wantedId; }); };

    if (! exists (id))
    {
        // First use: a modelled grand if there is one, then what every Mac has.
        id = exists (instrumentPrefix + juce::String (macPiano)) ? instrumentPrefix + juce::String (macPiano) : juce::String (builtInPiano);
        for (const auto& s : available)
            if (s.name.containsIgnoreCase ("Pianoteq")) id = s.id;
    }

    selectSound (id);
}

AudioEngine::~AudioEngine()
{
    ++loadRequest;
    saveState();
    editor.reset();
    devices.removeAudioCallback (this);
    devices.closeAudioDevice();
    cancelPendingUpdate();
    for (std::size_t i = 0; i < SoundRenderer::numSlots; ++i) renderer.clear (i);
}

//==============================================================================
std::vector<AudioEngine::Sound> AudioEngine::sounds() const
{
    std::vector<Sound> units;

    for (auto* format : formats.getFormats())
        for (const auto& id : format->searchPathsForPlugins ({}, false, true))
            if (id.startsWith (instrumentPrefix))
                units.push_back ({ id, id.endsWith (macPiano) ? tr ("Piano of macOS") : format->getNameOfPluginFromIdentifier (id) });

    std::sort (units.begin(), units.end(), [] (const auto& a, const auto& b) { return a.name.compareNatural (b.name) < 0; });
    units.insert (units.begin(), { { noSound, tr ("No sound") }, { builtInPiano, tr ("Simple piano") } });
    return units;
}

void AudioEngine::selectSound (const juce::String& id)
{
    saveState();
    if (editorSlot == 0) editor.reset();
    renderer.setPiano (nullptr);
    soundId = id;
    settings::set ("sound", id);
    const auto request = ++loadRequest;

    if (id == noSound || id == builtInPiano)
    {
        useBuiltIn (id);
        return;
    }

    if (id == crashed) crashed.clear();     // the player asks for it again

    create (id, [this, request, id] (std::unique_ptr<juce::AudioPluginInstance> loaded, const juce::String& error)
    {
        if (loadRequest != request) return;

        if (loaded == nullptr)
        {
            soundId = builtInPiano;
            useBuiltIn (builtInPiano);
            if (onSoundChanged) onSoundChanged (tr ("This sound could not be loaded, so you hear the simple piano:") + " " + error);
            return;
        }

        if (juce::MemoryBlock state; stateFile (id).loadFileAsData (state) && ! state.isEmpty())
            loaded->setStateInformation (state.getData(), static_cast<int> (state.getSize()));

        renderer.setInstrument (std::move (loaded));
        renewCopies();
        if (onSoundChanged) onSoundChanged ({});
    });
}

/** The callback is not called any more once this engine is gone. */
void AudioEngine::create (const juce::String& id, Created created)
{
    juce::PluginDescription description;
    description.fileOrIdentifier = id;

    for (auto* format : formats.getFormats())
        if (format->fileMightContainThisPluginType (id)) description.pluginFormatName = format->getName();

    ++loading;
    settings::set ("soundLoading", id);

    formats.createPluginInstanceAsync (description, renderer.rate(), renderer.maxBlock(), [weak = juce::WeakReference<AudioEngine> (this), done = std::move (created)] (std::unique_ptr<juce::AudioPluginInstance> loaded, const juce::String& error)
    {
        if (weak == nullptr) return settings::set ("soundLoading", {});
        if (--weak->loading == 0) settings::set ("soundLoading", {});
        done (std::move (loaded), error);
    });
}

void AudioEngine::useBuiltIn (const juce::String& id)
{
    renderer.setPiano (id == builtInPiano ? makePiano() : nullptr);
    renewCopies();
    if (onSoundChanged) onSoundChanged ({});
}

//==============================================================================
std::size_t AudioEngine::find (const flow::Voice& voice) const
{
    for (std::size_t i = 1; i < layerSlots.size(); ++i)
        if (layerSlots[i].copy == voice.copy && layerSlots[i].sound == voice.sound) return i;
    return 0;
}

void AudioEngine::assign (flow::Playback& playback)
{
    needed = {};
    needed[liveSlot] = true;
    for (const auto& v : playback.voices) needed[find (v)] = true;

    for (auto& v : playback.voices)
    {
        v.slot = find (v);
        if (v.slot != 0) continue;

        // The same sound may be there already as the instrument of a layer that has gone.
        for (std::size_t i = 1; i < layerSlots.size() && v.slot == 0; ++i)
            if (! needed[i] && layerSlots[i].copy > 0 && layerSlots[i].sound == v.sound) v.slot = i;

        if (v.slot != 0)
        {
            needed[v.slot] = true;
            layerSlots[v.slot].copy = v.copy;
            continue;
        }

        // An empty slot, or else one that nothing here uses. With none left it sounds like layer 1.
        for (const auto mayReplace : { false, true })
            for (std::size_t i = 1; i < layerSlots.size() && v.slot == 0; ++i)
                if (! needed[i] && (mayReplace || layerSlots[i].copy == 0)) v.slot = i;

        if (v.slot == 0) continue;
        needed[v.slot] = true;
        layerSlots[v.slot].sound = v.sound;
        layerSlots[v.slot].copy = v.copy;
        load (v.slot);
    }
}

void AudioEngine::prepareFor (flow::Playback playback)
{
    assign (playback);

    for (std::size_t i = 1; i < layerSlots.size(); ++i)
        if (! needed[i] && layerSlots[i].copy > 0)
        {
            clearSlot (i);
            layerSlots[i].copy = 0;
        }
}

void AudioEngine::playLive (std::optional<flow::Voice> voice)
{
    liveSlot = 0;

    if (voice)
    {
        // What is playing keeps its instruments.
        liveSlot = find (*voice);
        for (std::size_t i = 1; i < layerSlots.size() && liveSlot == 0; ++i)
            if (layerSlots[i].copy == 0 || ! needed[i])
            {
                layerSlots[i].sound = voice->sound;
                layerSlots[i].copy = voice->copy;
                load (i);
                liveSlot = i;
            }
    }

    renderer.setLiveSlot (liveSlot);
}

void AudioEngine::clearSlot (std::size_t slot)
{
    if (editorSlot == slot) editor.reset();
    ++layerSlots[slot].request;
    renderer.clear (slot);
}

void AudioEngine::load (std::size_t slot)
{
    clearSlot (slot);
    const auto sound = layerSlots[slot].sound;
    const auto id = sound.id.empty() ? soundId : juce::String (sound.id);

    if (id == noSound) return renderer.setPiano (nullptr, slot);
    if (id == builtInPiano) return renderer.setPiano (makePiano(), slot);
    if (sound.id.empty() && renderer.currentInstrument() == nullptr) return;    // layer 1 is still loading; see renewCopies

    const auto fail = [this, id] (const juce::String& error)
    {
        if (onLayerProblem) onLayerProblem (tr ("The sound of a layer could not be loaded, so it sounds like layer 1:") + " " + nameOf ({ id.toStdString(), {} }) + ". " + error);
    };

    if (id == crashed) return fail (tr ("It closed FlowLive the last time. Choose it under Sound to try again."));

    create (id, [this, slot, sound, id, fail, request = layerSlots[slot].request] (std::unique_ptr<juce::AudioPluginInstance> loaded, const juce::String& error)
    {
        if (layerSlots[slot].request != request) return;
        if (loaded == nullptr) return fail (error);

        juce::MemoryBlock state;
        if (! sound.state.empty())
        {
            juce::MemoryOutputStream decoded (state, false);
            juce::Base64::convertFromBase64 (decoded, juce::String (sound.state));
        }
        else if (auto* first = renderer.currentInstrument(); first != nullptr && id == soundId)
            first->getStateInformation (state);
        else
            stateFile (id).loadFileAsData (state);

        if (! state.isEmpty()) loaded->setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        renderer.setInstrument (std::move (loaded), slot);
    });
}

/** Layers that sound like layer 1 follow it to another instrument. */
void AudioEngine::renewCopies()
{
    for (std::size_t i = 1; i < layerSlots.size(); ++i)
        if (layerSlots[i].copy > 0 && layerSlots[i].sound.id.empty()) load (i);
}

juce::String AudioEngine::nameOf (const flow::LayerSound& sound) const
{
    if (sound.id.empty()) return tr ("Same as layer 1");
    const juce::String id (sound.id);
    if (id == noSound) return tr ("No sound");
    if (id == builtInPiano) return tr ("Simple piano");
    if (id.endsWith (macPiano)) return tr ("Piano of macOS");

    for (auto* format : formats.getFormats())
        if (format->fileMightContainThisPluginType (id))
            if (const auto name = format->getNameOfPluginFromIdentifier (id); name.isNotEmpty()) return name;
    return id.fromLastOccurrenceOf ("/", false, false);
}

bool AudioEngine::hasEditor (const flow::Voice& voice) const
{
    const auto slot = find (voice);
    return slot != 0 && renderer.currentInstrument (slot) != nullptr;
}

void AudioEngine::showEditor (const flow::Voice& voice, std::function<void (flow::LayerSound)> done)
{
    const auto slot = find (voice);
    auto* instrument = renderer.currentInstrument (slot);
    if (slot == 0 || instrument == nullptr) return;

    const auto encoded = [] (juce::AudioProcessor& p)
    {
        juce::MemoryBlock state;
        p.getStateInformation (state);
        return juce::Base64::toBase64 (state.getData(), state.getSize()).toStdString();
    };

    openEditor (slot, [this, slot, encoded, done = std::move (done), before = encoded (*instrument)]
    {
        auto* edited = renderer.currentInstrument (slot);
        if (edited == nullptr) return;
        auto after = encoded (*edited);
        if (after == before) return;

        // From now on this layer has a sound of its own. The instrument already sounds that way.
        flow::LayerSound sound { layerSlots[slot].sound.id.empty() ? soundId.toStdString() : layerSlots[slot].sound.id, std::move (after) };
        layerSlots[slot].sound = sound;
        layerSlots[slot].copy = 1;
        done (std::move (sound));
    });
}

//==============================================================================
void AudioEngine::showEditor()
{
    openEditor (0, [this]
    {
        saveState();

        // Copies take over the new settings without being loaded again.
        juce::MemoryBlock state;
        if (auto* first = renderer.currentInstrument()) first->getStateInformation (state);
        for (std::size_t i = 1; i < layerSlots.size(); ++i)
            if (auto* copy = renderer.currentInstrument (i); copy != nullptr && layerSlots[i].sound.id.empty() && ! state.isEmpty())
                copy->setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    });
}

void AudioEngine::openEditor (std::size_t slot, std::function<void()> closed)
{
    auto* instrument = renderer.currentInstrument (slot);
    if (instrument == nullptr) return;
    if (editor != nullptr && editorSlot == slot) return editor->toFront (true);
    if (editor != nullptr) editor->closeButtonPressed();        // keeps what was changed in the other one

    // Closing happens later, so the other window may still be there for a moment.
    juce::MessageManager::callAsync ([weak = juce::WeakReference<AudioEngine> (this), slot, closed = std::move (closed)]
    {
        if (weak == nullptr || weak->renderer.currentInstrument (slot) == nullptr) return;
        weak->editorSlot = slot;
        weak->editorCommit = closed;
        weak->editor = std::make_unique<EditorWindow> (*weak->renderer.currentInstrument (slot), [weak, closed]
        {
            if (weak == nullptr || weak->editor == nullptr) return;
            weak->editor.reset();
            closed();
        });
    });
}

juce::File AudioEngine::stateFile (const juce::String& id) const
{
    return settings::folder().getChildFile ("Sounds").getChildFile (juce::String::toHexString (id.hashCode64()) + ".state");
}

void AudioEngine::saveState()
{
    auto* instrument = renderer.currentInstrument();
    if (instrument == nullptr) return;
    juce::MemoryBlock state;
    instrument->getStateInformation (state);
    const auto file = stateFile (soundId);
    if (! state.isEmpty() && file.getParentDirectory().createDirectory()) file.replaceWithData (state.getData(), state.getSize());
}

//==============================================================================
juce::StringArray AudioEngine::outputs() const
{
    auto* type = devices.getCurrentDeviceTypeObject();
    return type != nullptr ? type->getDeviceNames (false) : juce::StringArray();
}

juce::String AudioEngine::currentOutput() const { return devices.getAudioDeviceSetup().outputDeviceName; }

juce::String AudioEngine::selectOutput (const juce::String& name)
{
    auto setup = devices.getAudioDeviceSetup();
    setup.outputDeviceName = name;
    setup.sampleRate = 0.0;     // Whatever the new output is set to.
    const auto error = apply (setup);
    if (error.isEmpty()) settings::set ("audioOutput", name);
    return error;
}

/** Leaves the old choice in place when the output refuses the new one. */
juce::String AudioEngine::apply (juce::AudioDeviceManager::AudioDeviceSetup setup)
{
    const auto old = devices.getAudioDeviceSetup();
    const auto error = devices.setAudioDeviceSetup (setup, true);
    if (error.isNotEmpty()) devices.setAudioDeviceSetup (old, true);
    return error;
}

juce::Array<int> AudioEngine::bufferSizes() const
{
    juce::Array<int> sizes;
    if (auto* device = devices.getCurrentAudioDevice())
    {
        for (const auto size : device->getAvailableBufferSizes())
            if (size >= 32 && size <= 2048 && juce::isPowerOfTwo (size)) sizes.addUsingDefaultSort (size);
        if (! sizes.contains (currentBufferSize())) sizes.addUsingDefaultSort (currentBufferSize());
    }
    return sizes;
}

int AudioEngine::currentBufferSize() const
{
    auto* device = devices.getCurrentAudioDevice();
    return device != nullptr ? device->getCurrentBufferSizeSamples() : 0;
}

juce::String AudioEngine::selectBufferSize (int samples)
{
    auto setup = devices.getAudioDeviceSetup();
    setup.bufferSize = samples;
    const auto error = apply (setup);
    if (error.isEmpty()) settings::set ("audioBuffer", juce::String (samples));
    return error;
}

juce::Array<double> AudioEngine::sampleRates() const
{
    auto* device = devices.getCurrentAudioDevice();
    return device != nullptr ? device->getAvailableSampleRates() : juce::Array<double>();
}

double AudioEngine::currentSampleRate() const
{
    auto* device = devices.getCurrentAudioDevice();
    return device != nullptr ? device->getCurrentSampleRate() : 0.0;
}

juce::String AudioEngine::selectSampleRate (double rate)
{
    auto setup = devices.getAudioDeviceSetup();
    setup.sampleRate = rate;
    const auto error = apply (setup);
    if (error.isEmpty()) settings::set ("audioRate", juce::String (rate));
    return error;
}

double AudioEngine::outputDelayMs() const
{
    auto* device = devices.getCurrentAudioDevice();
    if (device == nullptr || device->getCurrentSampleRate() <= 0.0) return 0.0;
    return 1000.0 * (device->getCurrentBufferSizeSamples() + device->getOutputLatencyInSamples()) / device->getCurrentSampleRate();
}

void AudioEngine::setClickOn (bool on) { renderer.clickOn = on; settings::set ("clickOn", on ? "1" : "0"); }

void AudioEngine::saveLevels() const
{
    settings::set ("clickLevel", juce::String (clickLevel()));
    settings::set ("soundLevel", juce::String (soundLevel()));
}

//==============================================================================
void AudioEngine::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    renderer.prepare (device->getCurrentSampleRate(), device->getCurrentBufferSizeSamples());
}

void AudioEngine::audioDeviceStopped() { renderer.release(); }

/** The end of the take was reached: let go of the score outside the audio thread. */
void AudioEngine::handleAsyncUpdate() { if (! isPlaying()) stop(); }

void AudioEngine::audioDeviceIOCallbackWithContext (const float* const*, int, float* const* out, int numOut, int numSamples, const juce::AudioIODeviceCallbackContext& context)
{
    // The moment at which this block will be heard, where the system tells; otherwise now.
    const auto heardAt = context.hostTimeNs != nullptr ? static_cast<std::int64_t> (*context.hostTimeNs) : static_cast<std::int64_t> (juce::Time::getMillisecondCounterHiRes() * 1.0e6);
    renderer.render (out, numOut, numSamples, heardAt);
}
