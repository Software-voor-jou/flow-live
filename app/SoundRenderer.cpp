#include "SoundRenderer.h"

namespace
{
    constexpr std::int64_t tailNs = 2'000'000'000;

    std::int64_t samplesToNs (double samples, double rate) { return static_cast<std::int64_t> (samples * 1.0e9 / rate); }
}

SoundRenderer::SoundRenderer()
{
    keyboard.reset (sampleRate);
    played.ensureSize (8192);
    for (auto& slot : slots) slot.messages.ensureSize (8192);
    slots[0].filled = true;
}

SoundRenderer::~SoundRenderer() = default;

void SoundRenderer::prepare (double newRate, int newBlock)
{
    sampleRate = newRate;
    blockSize = newBlock;
    keyboard.reset (sampleRate);
    buffer.setSize (2, blockSize);
    tick = {};

    // Nothing is being rendered now, so nothing else uses these.
    mix.setSize (2, blockSize);

    for (auto& slot : slots)
    {
        if (slot.piano != nullptr) slot.piano->setCurrentPlaybackSampleRate (sampleRate);
        if (slot.instrument != nullptr) prepareInstrument (*slot.instrument);
    }

    ready.store (true, std::memory_order_release);
}

void SoundRenderer::release()
{
    ready = false;
    playing = false;
}

void SoundRenderer::prepareInstrument (juce::AudioProcessor& p) const
{
    p.setRateAndBufferSizeDetails (sampleRate, blockSize);
    p.prepareToPlay (sampleRate, blockSize);
}

void SoundRenderer::setInstrument (std::unique_ptr<juce::AudioProcessor> next, std::size_t slot)
{
    if (next != nullptr) prepareInstrument (*next);
    fill (slot, std::move (next), nullptr, true);
}

void SoundRenderer::setPiano (std::unique_ptr<juce::Synthesiser> next, std::size_t slot)
{
    if (next != nullptr) next->setCurrentPlaybackSampleRate (sampleRate);
    fill (slot, nullptr, std::move (next), true);
}

void SoundRenderer::clear (std::size_t slot) { fill (slot, nullptr, nullptr, slot == 0); }

/** The old ones are destroyed here, outside the lock. */
void SoundRenderer::fill (std::size_t index, std::unique_ptr<juce::AudioProcessor> instrument, std::unique_ptr<juce::Synthesiser> piano, bool filled)
{
    {
        const juce::SpinLock::ScopedLockType lock (exchange);
        auto& slot = slots[index];
        std::swap (slot.instrument, instrument);
        std::swap (slot.piano, piano);
        slot.filled = filled;
    }

    if (instrument != nullptr) instrument->releaseResources();
}

//==============================================================================
void SoundRenderer::play (const juce::MidiMessage& message)
{
    if (isReady()) keyboard.addMessageToQueue (message);
}

void SoundRenderer::start (flow::Playback playback, flow::PerformanceTime from)
{
    if (! isReady()) return;

    auto next = std::make_unique<flow::Playback> (std::move (playback));
    const auto outside = from < next->start || from >= next->end;
    const auto at = next->loops && outside ? next->start.ns : std::max<std::int64_t> (0, from.ns);

    {
        const juce::SpinLock::ScopedLockType lock (exchange);
        std::swap (score, next);
        playNs = at;
        passes = 0;
        shouldRelease = true;
        playing = true;
    }

    positionNs = at;
}

void SoundRenderer::change (flow::Playback playback) { replace (std::move (playback), true); }
void SoundRenderer::extend (flow::Playback playback) { replace (std::move (playback), false); }

void SoundRenderer::replace (flow::Playback playback, bool mayInterrupt)
{
    auto next = std::make_unique<flow::Playback> (std::move (playback));
    const juce::SpinLock::ScopedLockType lock (exchange);
    if (score == nullptr) return;
    const auto isSameMusic = score->events == next->events && score->voices == next->voices && score->start == next->start && score->end == next->end;
    std::swap (score, next);
    if (mayInterrupt && ! isSameMusic) shouldRelease = true;
}

void SoundRenderer::stop()
{
    std::unique_ptr<flow::Playback> old;
    const juce::SpinLock::ScopedLockType lock (exchange);
    if (playing.exchange (false)) shouldRelease = true;
    std::swap (score, old);
}

void SoundRenderer::expectBeat (flow::LiveClick::Beat beat)
{
    const juce::SpinLock::ScopedLockType lock (exchange);
    liveClick.expect (beat);
}

void SoundRenderer::forgetBeats()
{
    const juce::SpinLock::ScopedLockType lock (exchange);
    liveClick.stop();
}

//==============================================================================
void SoundRenderer::render (float* const* out, int numOut, int numSamples, std::int64_t heardAtNs)
{
    const juce::ScopedNoDenormals noDenormals;
    for (int c = 0; c < numOut; ++c) juce::FloatVectorOperations::clear (out[c], numSamples);

    const juce::SpinLock::ScopedLockType lock (exchange);
    for (auto& slot : slots) slot.messages.clear();
    collectKeyboard (numSamples);

    const auto releasesAll = std::exchange (shouldRelease, false);

    for (std::size_t i = 0; i < numSlots; ++i)
    {
        // An instrument has come or gone: what it takes over starts with the next note.
        const auto target = slots[i].filled ? i : 0;
        if (releasesAll || target != slots[i].target) releaseNotes (i);
        slots[i].target = target;
    }

    if (playing.load())
        collectPlayback (numSamples, heardAtNs);
    else
    {
        if (const auto s = liveClick.between (heardAtNs, heardAtNs + samplesToNs (numSamples, sampleRate)))
            startClick (juce::jlimit (0, numSamples - 1, static_cast<int> (static_cast<double> (s->timeNs - heardAtNs) * 1.0e-9 * sampleRate)), s->startsBar);
    }

    renderSound (numSamples);

    for (int c = 0; c < numOut; ++c)
        juce::FloatVectorOperations::addWithMultiply (out[c], mix.getReadPointer (std::min (c, 1)), soundGain.load(), numSamples);

    renderClick (out, numOut, numSamples);

    for (int c = 0; c < numOut; ++c)
        juce::FloatVectorOperations::clip (out[c], out[c], -1.0f, 1.0f, numSamples);
}

void SoundRenderer::collectPlayback (int numSamples, std::int64_t heardAtNs)
{
    const auto toSample = [&] (std::int64_t ns) { return juce::jlimit (0, numSamples - 1, static_cast<int> (static_cast<double> (ns) * 1.0e-9 * sampleRate)); };
    const auto isBefore = [] (const auto& e, std::int64_t t) { return e.time.ns < t; };
    const auto length = score->end.ns - score->start.ns;
    const auto repeats = score->loops && length > 0;

    // Another loop may have been put in place that ends earlier.
    if (repeats && (playNs >= score->end.ns || playNs < score->start.ns)) playNs = score->start.ns;
    beganNs.store (heardAtNs - (playNs - score->start.ns) - passes * length);

    // A block runs across the end of the loop in pieces.
    const auto blockNs = samplesToNs (numSamples, sampleRate);
    auto done = std::int64_t { 0 };

    while (done < blockNs)
    {
        const auto end = repeats ? std::min (score->end.ns, playNs + blockNs - done) : playNs + blockNs - done;
        const auto offset = [&] (flow::PerformanceTime t) { return toSample (t.ns - playNs + done); };

        const auto collect = [&] (const std::vector<flow::MidiEvent>& events, Slot& slot)
        {
            for (auto e = std::lower_bound (events.begin(), events.end(), playNs, isBefore); e != events.end() && e->time.ns < end; ++e)
            {
                slots[slot.target].messages.addEvent (e->bytes.data(), e->size, offset (e->time));
                if (e->isNoteOn() || e->isNoteOff()) slot.sounding[e->channel()][e->bytes[1] & 0x7f] = e->isNoteOn();
            }
        };

        collect (score->events, slots[0]);
        for (const auto& voice : score->voices) collect (voice.events, slots[std::min (voice.slot, numSlots - 1)]);

        for (auto c = std::lower_bound (score->clicks.begin(), score->clicks.end(), playNs, isBefore); c != score->clicks.end() && c->time.ns < end; ++c)
            startClick (offset (c->time), c->startsBar);

        done += end - playNs;
        playNs = end;

        if (repeats && playNs >= score->end.ns)
        {
            playNs = score->start.ns;
            ++passes;
        }
    }

    positionNs.store (playNs);

    if (! repeats && playNs >= score->end.ns + tailNs)
    {
        playing = false;
        shouldRelease = true;
        if (onEnd) onEnd();
    }
}

/** Divides the keyboard over the slots. A key goes up in the slot in which it went down, also when the
    player has moved on to another layer, and a pedal that is down moves along. */
void SoundRenderer::collectKeyboard (int numSamples)
{
    played.clear();
    keyboard.removeNextBlockOfMessages (played, numSamples);

    const auto wanted = std::min (liveSlot.load(), numSlots - 1);
    const auto now = slots[wanted].filled ? wanted : 0;

    if (now != keyboardIn)
        for (int channel = 0; channel < 16; ++channel)
            if (pedalDown[static_cast<std::size_t> (channel)])
            {
                slots[keyboardIn].messages.addEvent (juce::MidiMessage::controllerEvent (channel + 1, 64, 0), 0);
                slots[now].messages.addEvent (juce::MidiMessage::controllerEvent (channel + 1, 64, 127), 0);
            }

    keyboardIn = now;

    for (const auto m : played)
    {
        const auto message = m.getMessage();
        auto slot = keyboardIn;

        if (const auto channel = message.getChannel(); channel > 0)
        {
            const auto c = static_cast<std::size_t> (channel - 1);
            if (message.isNoteOn()) keyIn[c][static_cast<std::size_t> (message.getNoteNumber())] = slot;
            if (message.isNoteOff() || message.isAftertouch()) slot = keyIn[c][static_cast<std::size_t> (message.getNoteNumber())];
            if (message.isSustainPedalOn() || message.isSustainPedalOff()) pedalDown[c] = message.isSustainPedalOn();
        }

        slots[slot].messages.addEvent (message, m.samplePosition);
    }
}

/** Ends what playback left sounding, not what is being held on the keyboard. */
void SoundRenderer::releaseNotes (std::size_t index)
{
    auto& slot = slots[index];
    auto& messages = slots[slot.target].messages;

    for (int channel = 0; channel < 16; ++channel)
    {
        auto wasUsed = false;

        for (int key = 0; key < 128; ++key)
            if (std::exchange (slot.sounding[static_cast<std::size_t> (channel)][static_cast<std::size_t> (key)], false))
            {
                messages.addEvent (juce::MidiMessage::noteOff (channel + 1, key), 0);
                wasUsed = true;
            }

        // Only the take itself has a pedal; in layers it is part of the length of the notes.
        if (index == 0 && (wasUsed || channel == 0)) messages.addEvent (juce::MidiMessage::controllerEvent (channel + 1, 64, 0), 0);
    }
}

void SoundRenderer::renderSound (int numSamples)
{
    mix.setSize (2, numSamples, false, false, true);
    mix.clear();

    for (auto& [instrument, piano, filled, messages, sounding, target] : slots)
    {
        if (instrument == nullptr && piano == nullptr) continue;

        const auto channels = instrument != nullptr ? std::max ({ 2, instrument->getTotalNumInputChannels(), instrument->getTotalNumOutputChannels() }) : 2;
        buffer.setSize (channels, numSamples, false, false, true);
        buffer.clear();

        if (instrument != nullptr)
        {
            const juce::ScopedLock busy (instrument->getCallbackLock());
            if (! instrument->isSuspended()) instrument->processBlock (buffer, messages);
            if (instrument->getTotalNumOutputChannels() == 1) buffer.copyFrom (1, 0, buffer, 0, 0, numSamples);
        }
        else
            piano->renderNextBlock (buffer, messages, 0, numSamples);

        for (int c = 0; c < 2; ++c) mix.addFrom (c, 0, buffer, c, 0, numSamples);
    }
}

void SoundRenderer::startClick (int offset, bool accent)
{
    if (! clickOn.load()) return;
    tick.wait = offset;
    tick.left = static_cast<int> (0.06 * sampleRate);
    tick.phase = 0.0;
    tick.step = juce::MathConstants<double>::twoPi * (accent ? 1760.0 : 1175.0) / sampleRate;
    tick.level = accent ? 0.9f : 0.55f;
    tick.fade = static_cast<float> (std::exp (-1.0 / (0.009 * sampleRate)));
}

void SoundRenderer::renderClick (float* const* out, int numOut, int numSamples)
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
