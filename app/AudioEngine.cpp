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
    constexpr std::int64_t tailNs = 2'000'000'000;
    constexpr int liveBuffer = 128;

    std::int64_t samplesToNs (double samples, double rate) { return static_cast<std::int64_t> (samples * 1.0e9 / rate); }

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
    keyboard.reset (sampleRate);
    messages.ensureSize (8192);

    if (const auto s = settings::get ("clickOn"); s.isNotEmpty()) clickOn = s == "1";
    if (const auto s = settings::get ("clickLevel"); s.isNotEmpty()) clickGain = s.getFloatValue();
    if (const auto s = settings::get ("soundLevel"); s.isNotEmpty()) soundGain = s.getFloatValue();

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
    instrument.reset();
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
    install (nullptr);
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

    formats.createPluginInstanceAsync (description, sampleRate, blockSize, [weak = juce::WeakReference<AudioEngine> (this), request, id] (std::unique_ptr<juce::AudioPluginInstance> loaded, const juce::String& error)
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

        weak->prepare (*loaded);
        weak->install (std::move (loaded));
        if (weak->onSoundChanged) weak->onSoundChanged ({});
    });
}

void AudioEngine::useBuiltIn (const juce::String& id)
{
    auto next = id == builtInPiano ? makePiano() : nullptr;
    if (next != nullptr) next->setCurrentPlaybackSampleRate (sampleRate);

    {
        const juce::SpinLock::ScopedLockType lock (exchange);
        std::swap (piano, next);
    }

    if (onSoundChanged) onSoundChanged ({});
}

/** The old one is destroyed here, on the message thread and outside the lock. */
void AudioEngine::install (std::unique_ptr<juce::AudioPluginInstance> next)
{
    std::unique_ptr<juce::Synthesiser> oldPiano;
    {
        const juce::SpinLock::ScopedLockType lock (exchange);
        std::swap (instrument, next);
        std::swap (piano, oldPiano);
    }

    if (next != nullptr) next->releaseResources();
}

void AudioEngine::prepare (juce::AudioProcessor& p) const
{
    p.setRateAndBufferSizeDetails (sampleRate, blockSize);
    p.prepareToPlay (sampleRate, blockSize);
}

void AudioEngine::showEditor()
{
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

void AudioEngine::setClickOn (bool on) { clickOn = on; settings::set ("clickOn", on ? "1" : "0"); }

void AudioEngine::saveLevels() const
{
    settings::set ("clickLevel", juce::String (clickLevel()));
    settings::set ("soundLevel", juce::String (soundLevel()));
}

//==============================================================================
void AudioEngine::play (const juce::MidiMessage& message)
{
    if (running.load (std::memory_order_acquire)) keyboard.addMessageToQueue (message);
}

void AudioEngine::start (std::vector<flow::MidiEvent> events, std::vector<flow::Click> clicks, flow::PerformanceTime from)
{
    if (! isRunning()) return;

    auto next = std::make_unique<Score>();
    next->endNs = events.empty() ? 0 : events.back().time.ns + tailNs;
    next->events = std::move (events);
    next->clicks = std::move (clicks);

    {
        const juce::SpinLock::ScopedLockType lock (exchange);
        std::swap (score, next);
        playNs = std::max<std::int64_t> (0, from.ns);
        shouldRelease = true;
        playing = true;
    }

    positionNs = std::max<std::int64_t> (0, from.ns);
}

void AudioEngine::setClicks (std::vector<flow::Click> clicks)
{
    const juce::SpinLock::ScopedLockType lock (exchange);
    if (score != nullptr) std::swap (score->clicks, clicks);
}

void AudioEngine::stop()
{
    std::unique_ptr<Score> old;
    const juce::SpinLock::ScopedLockType lock (exchange);
    if (playing.exchange (false)) shouldRelease = true;
    std::swap (score, old);
}

void AudioEngine::expectBeat (flow::LiveClick::Beat beat)
{
    const juce::SpinLock::ScopedLockType lock (exchange);
    liveClick.expect (beat);
}

void AudioEngine::forgetBeats()
{
    const juce::SpinLock::ScopedLockType lock (exchange);
    liveClick.stop();
}

//==============================================================================
void AudioEngine::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    sampleRate = device->getCurrentSampleRate();
    blockSize = device->getCurrentBufferSizeSamples();
    keyboard.reset (sampleRate);
    buffer.setSize (2, blockSize);
    tick = {};

    // The callback is not running yet, so nothing else uses these now.
    if (piano != nullptr) piano->setCurrentPlaybackSampleRate (sampleRate);
    if (instrument != nullptr) prepare (*instrument);
    running.store (true, std::memory_order_release);
}

void AudioEngine::audioDeviceStopped()
{
    running = false;
    playing = false;
}

/** The end of the take was reached: let go of the score outside the audio thread. */
void AudioEngine::handleAsyncUpdate() { if (! isPlaying()) stop(); }

void AudioEngine::audioDeviceIOCallbackWithContext (const float* const*, int, float* const* out, int numOut, int numSamples, const juce::AudioIODeviceCallbackContext& context)
{
    const juce::ScopedNoDenormals noDenormals;
    for (int c = 0; c < numOut; ++c) juce::FloatVectorOperations::clear (out[c], numSamples);

    const juce::SpinLock::ScopedLockType lock (exchange);
    messages.clear();
    keyboard.removeNextBlockOfMessages (messages, numSamples);
    if (std::exchange (shouldRelease, false)) releaseNotes();

    if (playing.load())
        collectPlayback (numSamples);
    else
    {
        // The moment at which this block will be heard, where the system tells; otherwise now.
        const auto from = context.hostTimeNs != nullptr ? static_cast<std::int64_t> (*context.hostTimeNs) : static_cast<std::int64_t> (juce::Time::getMillisecondCounterHiRes() * 1.0e6);
        if (const auto s = liveClick.between (from, from + samplesToNs (numSamples, sampleRate)))
            startClick (juce::jlimit (0, numSamples - 1, static_cast<int> (static_cast<double> (s->timeNs - from) * 1.0e-9 * sampleRate)), s->startsBar);
    }

    renderSound (numSamples);

    for (int c = 0; c < numOut; ++c)
        juce::FloatVectorOperations::addWithMultiply (out[c], buffer.getReadPointer (std::min (c, 1)), soundGain.load(), numSamples);

    renderClick (out, numOut, numSamples);

    for (int c = 0; c < numOut; ++c)
        juce::FloatVectorOperations::clip (out[c], out[c], -1.0f, 1.0f, numSamples);
}

void AudioEngine::collectPlayback (int numSamples)
{
    const auto end = playNs + samplesToNs (numSamples, sampleRate);
    const auto offset = [&] (flow::PerformanceTime t) { return juce::jlimit (0, numSamples - 1, static_cast<int> (static_cast<double> (t.ns - playNs) * 1.0e-9 * sampleRate)); };
    const auto isBefore = [] (const auto& e, std::int64_t t) { return e.time.ns < t; };

    for (auto e = std::lower_bound (score->events.begin(), score->events.end(), playNs, isBefore); e != score->events.end() && e->time.ns < end; ++e)
    {
        messages.addEvent (e->bytes.data(), e->size, offset (e->time));
        const auto type = e->bytes[0] & 0xf0;
        if (type == 0x90 || type == 0x80) sounding[e->bytes[0] & 0x0f][e->bytes[1] & 0x7f] = type == 0x90 && e->bytes[2] > 0;
    }

    for (auto c = std::lower_bound (score->clicks.begin(), score->clicks.end(), playNs, isBefore); c != score->clicks.end() && c->time.ns < end; ++c)
        startClick (offset (c->time), c->startsBar);

    playNs = end;
    positionNs.store (end);

    if (playNs >= score->endNs)
    {
        playing = false;
        shouldRelease = true;
        triggerAsyncUpdate();
    }
}

/** Ends what the take left sounding, not what is being held on the keyboard. */
void AudioEngine::releaseNotes()
{
    for (int channel = 0; channel < 16; ++channel)
    {
        auto wasUsed = false;

        for (int key = 0; key < 128; ++key)
            if (std::exchange (sounding[static_cast<std::size_t> (channel)][static_cast<std::size_t> (key)], false))
            {
                messages.addEvent (juce::MidiMessage::noteOff (channel + 1, key), 0);
                wasUsed = true;
            }

        if (wasUsed || channel == 0) messages.addEvent (juce::MidiMessage::controllerEvent (channel + 1, 64, 0), 0);
    }
}

void AudioEngine::renderSound (int numSamples)
{
    const auto channels = instrument != nullptr ? std::max ({ 2, instrument->getTotalNumInputChannels(), instrument->getTotalNumOutputChannels() }) : 2;
    buffer.setSize (channels, numSamples, false, false, true);
    buffer.clear();

    if (instrument != nullptr)
    {
        const juce::ScopedLock busy (instrument->getCallbackLock());
        if (! instrument->isSuspended()) instrument->processBlock (buffer, messages);
        if (instrument->getTotalNumOutputChannels() == 1) buffer.copyFrom (1, 0, buffer, 0, 0, numSamples);
    }
    else if (piano != nullptr)
        piano->renderNextBlock (buffer, messages, 0, numSamples);
}

void AudioEngine::startClick (int offset, bool accent)
{
    if (! clickOn.load()) return;
    tick.wait = offset;
    tick.left = static_cast<int> (0.06 * sampleRate);
    tick.phase = 0.0;
    tick.step = juce::MathConstants<double>::twoPi * (accent ? 1760.0 : 1175.0) / sampleRate;
    tick.level = accent ? 0.9f : 0.55f;
    tick.fade = static_cast<float> (std::exp (-1.0 / (0.009 * sampleRate)));
}

void AudioEngine::renderClick (float* const* out, int numOut, int numSamples)
{
    const auto gain = clickGain.load();

    for (int i = std::exchange (tick.wait, 0); i < numSamples && tick.left > 0; ++i, --tick.left)
    {
        const auto v = gain * tick.level * static_cast<float> (std::sin (tick.phase));
        for (int c = 0; c < std::min (2, numOut); ++c) out[c][i] += v;
        tick.phase += tick.step;
        tick.level *= tick.fade;
    }
}
