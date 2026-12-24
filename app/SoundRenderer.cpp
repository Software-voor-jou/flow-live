#include "SoundRenderer.h"

namespace
{
    constexpr std::int64_t tailNs = 2'000'000'000;

    std::int64_t samplesToNs (double samples, double rate) { return static_cast<std::int64_t> (samples * 1.0e9 / rate); }
}

SoundRenderer::SoundRenderer()
{
    keyboard.reset (sampleRate);
    messages.ensureSize (8192);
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
    if (piano != nullptr) piano->setCurrentPlaybackSampleRate (sampleRate);
    if (instrument != nullptr) prepareInstrument (*instrument);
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

/** The old one is destroyed here, outside the lock. */
void SoundRenderer::setInstrument (std::unique_ptr<juce::AudioProcessor> next)
{
    if (next != nullptr) prepareInstrument (*next);

    std::unique_ptr<juce::Synthesiser> oldPiano;
    {
        const juce::SpinLock::ScopedLockType lock (exchange);
        std::swap (instrument, next);
        std::swap (piano, oldPiano);
    }

    if (next != nullptr) next->releaseResources();
}

void SoundRenderer::setPiano (std::unique_ptr<juce::Synthesiser> next)
{
    if (next != nullptr) next->setCurrentPlaybackSampleRate (sampleRate);

    std::unique_ptr<juce::AudioProcessor> oldInstrument;
    {
        const juce::SpinLock::ScopedLockType lock (exchange);
        std::swap (piano, next);
        std::swap (instrument, oldInstrument);
    }

    if (oldInstrument != nullptr) oldInstrument->releaseResources();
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
    const auto isSameMusic = score->events == next->events && score->start == next->start && score->end == next->end;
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
    messages.clear();
    keyboard.removeNextBlockOfMessages (messages, numSamples);
    if (std::exchange (shouldRelease, false)) releaseNotes();

    if (playing.load())
        collectPlayback (numSamples, heardAtNs);
    else
    {
        if (const auto s = liveClick.between (heardAtNs, heardAtNs + samplesToNs (numSamples, sampleRate)))
            startClick (juce::jlimit (0, numSamples - 1, static_cast<int> (static_cast<double> (s->timeNs - heardAtNs) * 1.0e-9 * sampleRate)), s->startsBar);
    }

    renderSound (numSamples);

    for (int c = 0; c < numOut; ++c)
        juce::FloatVectorOperations::addWithMultiply (out[c], buffer.getReadPointer (std::min (c, 1)), soundGain.load(), numSamples);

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

        for (auto e = std::lower_bound (score->events.begin(), score->events.end(), playNs, isBefore); e != score->events.end() && e->time.ns < end; ++e)
        {
            messages.addEvent (e->bytes.data(), e->size, offset (e->time));
            if (e->isNoteOn() || e->isNoteOff()) sounding[e->channel()][e->bytes[1] & 0x7f] = e->isNoteOn();
        }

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

/** Ends what the take left sounding, not what is being held on the keyboard. */
void SoundRenderer::releaseNotes()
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

void SoundRenderer::renderSound (int numSamples)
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
