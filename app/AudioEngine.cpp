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
    const auto crashed = settings::get ("soundLoading");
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
    renderer.setPiano (nullptr);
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
    editor.reset();
    renderer.setPiano (nullptr);
    soundId = id;
    settings::set ("sound", id);
    const auto request = ++loadRequest;

    if (id == noSound || id == builtInPiano)
    {
        useBuiltIn (id);
        return;
    }

    juce::PluginDescription description;
    description.fileOrIdentifier = id;

    for (auto* format : formats.getFormats())
        if (format->fileMightContainThisPluginType (id)) description.pluginFormatName = format->getName();

    settings::set ("soundLoading", id);

    formats.createPluginInstanceAsync (description, renderer.rate(), renderer.maxBlock(), [weak = juce::WeakReference<AudioEngine> (this), request, id] (std::unique_ptr<juce::AudioPluginInstance> loaded, const juce::String& error)
    {
        settings::set ("soundLoading", {});
        if (weak == nullptr || weak->loadRequest != request) return;

        if (loaded == nullptr)
        {
            weak->soundId = builtInPiano;
            weak->useBuiltIn (builtInPiano);
            if (weak->onSoundChanged) weak->onSoundChanged (tr ("This sound could not be loaded, so you hear the simple piano:") + " " + error);
            return;
        }

        if (juce::MemoryBlock state; weak->stateFile (id).loadFileAsData (state) && ! state.isEmpty())
            loaded->setStateInformation (state.getData(), static_cast<int> (state.getSize()));

        weak->renderer.setInstrument (std::move (loaded));
        if (weak->onSoundChanged) weak->onSoundChanged ({});
    });
}

void AudioEngine::useBuiltIn (const juce::String& id)
{
    renderer.setPiano (id == builtInPiano ? makePiano() : nullptr);
    if (onSoundChanged) onSoundChanged ({});
}

void AudioEngine::showEditor()
{
    auto* instrument = renderer.currentInstrument();
    if (instrument == nullptr) return;

    if (editor != nullptr) editor->toFront (true);
    else editor = std::make_unique<EditorWindow> (*instrument, [weak = juce::WeakReference<AudioEngine> (this)]
    {
        if (weak == nullptr) return;
        weak->editor.reset();
        weak->saveState();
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
