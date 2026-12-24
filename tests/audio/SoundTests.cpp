#include "../Performance.h"
#include "../TestFramework.h"
#include "MidiGate.h"
#include "Piano.h"
#include "ProjectFile.h"
#include "SoundRenderer.h"

#include <set>
#include <thread>

using namespace flow;

namespace
{
    PerformanceTime at (double s) { return PerformanceTime::fromSeconds (s); }

    MidiEvent event (double seconds, int a, int b, int c) { return { at (seconds), { static_cast<std::uint8_t> (a), static_cast<std::uint8_t> (b), static_cast<std::uint8_t> (c) }, 3 }; }

    /** What an instrument was told, and how loud it would be: a constant level while a key is down. */
    struct Log
    {
        struct Heard { std::int64_t sample; juce::MidiMessage message; };
        std::vector<Heard> heard;
        std::int64_t samples = 0;
        std::set<int> down;
        int prepared = 0, released = 0, alive = 0;
        double rate = 0.0;
    };

    class Probe final : public juce::AudioProcessor
    {
    public:
        explicit Probe (Log& l, int channels = 2)
            : AudioProcessor (BusesProperties().withOutput ("Out", juce::AudioChannelSet::canonicalChannelSet (channels))), log (l) { ++log.alive; }
        ~Probe() override { --log.alive; }

        void prepareToPlay (double rate, int) override { ++log.prepared; log.rate = rate; }
        void releaseResources() override { ++log.released; }

        void processBlock (juce::AudioBuffer<float>& out, juce::MidiBuffer& midi) override
        {
            for (const auto m : midi)
            {
                const auto message = m.getMessage();
                log.heard.push_back ({ log.samples + m.samplePosition, message });
                if (message.isNoteOn()) log.down.insert (message.getNoteNumber());
                if (message.isNoteOff()) log.down.erase (message.getNoteNumber());
            }

            log.samples += out.getNumSamples();
            for (int c = 0; c < getTotalNumOutputChannels(); ++c)
                juce::FloatVectorOperations::fill (out.getWritePointer (c), log.down.empty() ? 0.0f : 0.1f, out.getNumSamples());
        }

        const juce::String getName() const override { return "Probe"; }
        double getTailLengthSeconds() const override { return 0.0; }
        bool acceptsMidi() const override { return true; }
        bool producesMidi() const override { return false; }
        bool hasEditor() const override { return false; }
        juce::AudioProcessorEditor* createEditor() override { return nullptr; }
        int getNumPrograms() override { return 1; }
        int getCurrentProgram() override { return 0; }
        void setCurrentProgram (int) override {}
        const juce::String getProgramName (int) override { return {}; }
        void changeProgramName (int, const juce::String&) override {}
        void getStateInformation (juce::MemoryBlock&) override {}
        void setStateInformation (const void*, int) override {}

    private:
        Log& log;
    };

    /** Renders in blocks, as a sound card would. */
    juce::AudioBuffer<float> render (SoundRenderer& r, double seconds, int channels = 2, std::int64_t clockNs = 0)
    {
        const auto blocks = juce::roundToInt (std::ceil (seconds * r.rate() / r.maxBlock()));
        juce::AudioBuffer<float> all (channels, blocks * r.maxBlock());

        for (int b = 0; b < blocks; ++b)
        {
            std::vector<float*> out;
            for (int c = 0; c < channels; ++c) out.push_back (all.getWritePointer (c, b * r.maxBlock()));
            r.render (out.data(), channels, r.maxBlock(), clockNs + static_cast<std::int64_t> (b * r.maxBlock() * 1.0e9 / r.rate()));
        }

        return all;
    }

    struct Hit { double seconds; float level; };

    /** Where a sound starts after silence. */
    std::vector<Hit> hits (const juce::AudioBuffer<float>& audio, double rate)
    {
        std::vector<Hit> found;
        const auto* x = audio.getReadPointer (0);
        int quiet = 1'000'000;

        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            if (std::abs (x[i]) < 0.002f) { ++quiet; continue; }
            if (quiet > static_cast<int> (0.02 * rate)) found.push_back ({ i / rate, 0.0f });
            quiet = 0;
            if (i / rate - found.back().seconds < 0.005) found.back().level = std::max (found.back().level, std::abs (x[i]));
        }

        return found;
    }

    Playback once (std::vector<MidiEvent> events, std::vector<Click> clicks = {})
    {
        const auto end = events.back().time;
        return { std::move (events), std::move (clicks), {}, end, false };
    }

    juce::MidiMessage now (juce::MidiMessage m) { m.setTimeStamp (juce::Time::getMillisecondCounterHiRes() * 0.001); return m; }

    Project recording (const char* name)
    {
        Project p;
        const auto result = storage::load (juce::File (FLOW_SOURCE_DIR).getChildFile ("tests/data").getChildFile (name), p);
        CHECK_MSG (result.wasOk(), result.getErrorMessage().toStdString());
        return p;
    }
}

TEST ("sound: the click is heard on the beat, at any rate and block size")
{
    std::vector<Click> clicks;
    for (int i = 0; i < 12; ++i) clicks.push_back ({ at (0.25 + i * 0.41237), i % 4 == 0 });

    for (const auto rate : { 44100.0, 48000.0, 96000.0 })
        for (const auto block : { 32, 128, 441, 2048 })
        {
            SoundRenderer r;
            r.prepare (rate, block);
            r.start (once ({ event (0.0, 0x90, 60, 80), event (5.0, 0x80, 60, 0) }, clicks), at (0.0));
            const auto found = hits (render (r, 5.5), rate);
            CHECK_MSG (found.size() == clicks.size(), found.size());

            for (std::size_t i = 0; i < std::min (found.size(), clicks.size()); ++i)
            {
                CHECK_MSG (std::abs (found[i].seconds - clicks[i].time.seconds()) < 0.0003, found[i].seconds);
                CHECK ((found[i].level > 0.35f) == clicks[i].startsBar);
            }
        }
}

TEST ("sound: the live click follows the clock of the keyboard, and can be switched off")
{
    SoundRenderer r;
    r.prepare (48000.0, 256);
    const auto start = std::int64_t { 7'000'000'000'000 };
    r.expectBeat ({ start + 300'000'000, 500'000'000, 1, 4 });

    const auto found = hits (render (r, 2.0, 2, start), 48000.0);
    CHECK_MSG (found.size() == 4, found.size());
    for (std::size_t i = 0; i < found.size(); ++i) CHECK_MSG (std::abs (found[i].seconds - (0.3 + 0.5 * static_cast<double> (i))) < 0.0003, found[i].seconds);

    r.clickOn = false;
    CHECK (hits (render (r, 1.0, 2, start + 2'000'000'000), 48000.0).empty());
    r.clickOn = true;
    r.forgetBeats();
    CHECK (hits (render (r, 1.0, 2, start + 3'000'000'000), 48000.0).empty());
}

TEST ("sound: the keyboard sounds without recording or playing back")
{
    Log log;
    SoundRenderer r;
    r.play (now (juce::MidiMessage::noteOn (1, 60, 0.8f)));                 // no output yet: nothing may pile up
    r.prepare (48000.0, 128);
    r.setInstrument (std::make_unique<Probe> (log));
    CHECK (! r.isPlaying());
    CHECK (render (r, 0.05).getMagnitude (0, 2400) == 0.0f);

    r.play (now (juce::MidiMessage::noteOn (1, 64, 0.8f)));
    CHECK (render (r, 0.05).getMagnitude (0, 2400) > 0.05f);
    CHECK (log.heard.size() == 1 && log.down.contains (64));

    r.play (now (juce::MidiMessage::controllerEvent (1, 64, 127)));
    r.play (now (juce::MidiMessage::noteOff (1, 64)));
    render (r, 0.05);
    CHECK (log.heard.size() == 3 && log.heard[1].message.isSustainPedalOn() && log.down.empty());

    // The built-in piano as well.
    r.setPiano (makePiano());
    r.play (now (juce::MidiMessage::noteOn (1, 64, 0.8f)));
    CHECK (render (r, 0.2).getMagnitude (0, 9600) > 0.02f);
}

TEST ("sound: the pad or key for new parts is never heard or recorded")
{
    Log log;
    SoundRenderer sound;
    sound.prepare (48000.0, 128);
    sound.setInstrument (std::make_unique<Probe> (log));

    MidiRecorder recorder;
    recorder.start (static_cast<std::int64_t> (juce::Time::getMillisecondCounterHiRes() * 1.0e6));
    struct Gate final : MidiGate { using MidiGate::MidiGate; } gate (recorder, [&] (const juce::MidiMessage& m) { sound.play (m); });

    const auto send = [&] (juce::MidiMessage m) { gate.receive (now (std::move (m))); render (sound, 0.003); };
    const auto press = [&] (int channel, int key)
    {
        send (juce::MidiMessage::noteOn (channel, key, 0.9f));
        send (juce::MidiMessage::aftertouchChange (channel, key, 80));
        send (juce::MidiMessage::noteOff (channel, key));
    };

    // A drum pad, and an ordinary key at the bottom of the keyboard.
    for (const auto& pad : { PadId { PadId::Type::note, 9, 36 }, PadId { PadId::Type::note, 0, 36 } })
    {
        log.heard.clear();
        gate.setPartPad (pad);
        press (pad.channel + 1, pad.number);
        CHECK_MSG (log.heard.empty(), log.heard.size());
        const auto pressed = gate.takePress();
        CHECK (pressed.has_value() && pressed->pad == pad);
        CHECK (! gate.takePress().has_value());

        // The same key elsewhere and its neighbour are for playing.
        press (pad.channel == 9 ? 1 : 10, 36);
        press (pad.channel + 1, 37);
        CHECK_MSG (log.heard.size() == 6, log.heard.size());
        CHECK (! gate.takePress().has_value());
    }

    // A pad that sends a controller.
    log.heard.clear();
    gate.setPartPad (PadId { PadId::Type::controller, 0, 20 });
    send (juce::MidiMessage::controllerEvent (1, 20, 127));
    send (juce::MidiMessage::controllerEvent (1, 20, 0));
    CHECK (log.heard.empty());

    // While choosing a pad, nothing sounds at all.
    gate.setPartPad ({});
    gate.setLearning (true);
    press (1, 60);
    CHECK (log.heard.empty() && gate.takePress().has_value());
    gate.setLearning (false);
    press (1, 60);
    CHECK (log.heard.size() == 3);

    std::vector<MidiEvent> recorded;
    recorder.drain (recorded);
    CHECK_MSG (recorded.size() == 15, recorded.size());
}

TEST ("sound: a take is played back exactly, down to the sample")
{
    for (const auto* name : { "recording-3.flow", "recording-4.flow" })
    {
        const auto project = recording (name);
        const auto& events = project.events();
        Log log;
        SoundRenderer r;
        int ends = 0;
        r.onEnd = [&] { ++ends; };
        r.prepare (48000.0, 256);
        r.setInstrument (std::make_unique<Probe> (log));
        r.start (once (events), at (0.0));
        CHECK (r.isPlaying());
        render (r, events.back().time.seconds() + 3.0);

        // First the pedal is lifted, once; the same happens at the end.
        CHECK_MSG (log.heard.size() >= events.size() + 2, log.heard.size());
        std::size_t wrong = 0;
        for (std::size_t i = 0; i < events.size() && i + 1 < log.heard.size(); ++i)
        {
            const auto& h = log.heard[i + 1];
            const auto same = h.message.getRawDataSize() == events[i].size && std::equal (events[i].bytes.begin(), events[i].bytes.begin() + events[i].size, h.message.getRawData());
            if (! same || std::abs (static_cast<double> (h.sample) - events[i].time.seconds() * 48000.0) > 1.5) ++wrong;
        }

        CHECK_MSG (wrong == 0, wrong);
        CHECK (log.down.empty());
        CHECK (ends == 1 && ! r.isPlaying());
    }
}

TEST ("sound: stopping, seeking and the end leave no note hanging")
{
    const std::vector<MidiEvent> held { event (0.0, 0xb0, 64, 127), event (0.1, 0x90, 60, 90), event (0.1, 0x93, 67, 90), event (1.0, 0x90, 72, 90) };
    const auto isPedalUp = [] (const Log::Heard& h) { return h.message.isSustainPedalOff(); };

    // 0: stop, 1: jump back, 2: play to the end.
    for (int how = 0; how < 3; ++how)
    {
        Log log;
        SoundRenderer r;
        r.prepare (44100.0, 512);
        r.setInstrument (std::make_unique<Probe> (log));
        r.start (once (held), at (0.0));
        render (r, 0.5);
        CHECK (log.down == (std::set<int> { 60, 67 }));

        // This key is held by the player, not by the take.
        r.play (now (juce::MidiMessage::noteOn (1, 48, 0.5f)));
        render (r, 0.05);
        log.heard.clear();

        if (how == 0) r.stop();
        if (how == 1) r.start (once (held), at (0.05));
        render (r, how == 2 ? 3.0 : 0.02);
        CHECK (log.down == (std::set<int> { 48 }));
        CHECK (std::any_of (log.heard.begin(), log.heard.end(), isPedalUp));
        CHECK (r.isPlaying() == (how == 1));
    }

    // The piano itself falls silent too.
    SoundRenderer r;
    r.prepare (44100.0, 512);
    r.setPiano (makePiano());
    r.start (once (held), at (0.0));
    CHECK (render (r, 0.5).getMagnitude (0, 22050) > 0.02f);
    r.stop();
    render (r, 1.0);
    CHECK (render (r, 0.5).getMagnitude (0, 22050) < 0.0001f);
}

TEST ("sound: changing the instrument or the output cleans up and goes on")
{
    Log first, second;
    {
        SoundRenderer r;
        r.setInstrument (std::make_unique<Probe> (first));                  // before there is an output
        r.prepare (44100.0, 512);
        CHECK (first.rate == 44100.0);
        r.start (once ({ event (0.0, 0x90, 60, 90), event (9.0, 0x80, 60, 0) }), at (0.0));
        render (r, 0.1);

        r.release();                                                        // another output, rate and buffer
        CHECK (! r.isReady() && ! r.isPlaying());
        r.prepare (96000.0, 64);
        CHECK (first.rate == 96000.0 && first.prepared == 3);

        r.setInstrument (std::make_unique<Probe> (second, 1));              // mono comes out on both sides
        CHECK (first.alive == 0 && first.released == 1 && second.rate == 96000.0);
        r.play (now (juce::MidiMessage::noteOn (1, 60, 0.9f)));
        const auto audio = render (r, 0.05);
        CHECK (audio.getMagnitude (0, 0, 4800) > 0.05f && audio.getMagnitude (1, 0, 4800) > 0.05f);

        r.setPiano (nullptr);
        CHECK (r.currentInstrument() == nullptr && render (r, 0.05).getMagnitude (0, 4800) == 0.0f);
    }
    CHECK (first.alive == 0 && second.alive == 0);
}

TEST ("sound: any number of loud notes stays within bounds, on one to eight outputs")
{
    perf::Random random (4);

    for (const auto channels : { 1, 2, 8 })
    {
        SoundRenderer r;
        r.soundGain = 1.0f;
        r.clickGain = 1.0f;
        r.prepare (48000.0, 128);
        r.setPiano (makePiano());
        std::vector<MidiEvent> events;
        std::vector<Click> clicks;
        for (int i = 0; i < 400; ++i) events.push_back (event (i * 0.004, i % 5 == 0 ? 0x80 : 0x90, static_cast<int> (random.between (0.0, 127.9)), 127));
        for (int i = 0; i < 40; ++i) clicks.push_back ({ at (i * 0.03), true });
        r.start (once (events, clicks), at (0.0));

        const auto audio = render (r, 2.0, channels);
        auto good = true;
        for (int c = 0; c < channels; ++c)
            for (int i = 0; i < audio.getNumSamples(); ++i)
                good = good && std::isfinite (audio.getSample (c, i)) && std::abs (audio.getSample (c, i)) <= 1.0f;
        CHECK (good);
        CHECK (audio.getMagnitude (0, audio.getNumSamples()) > 0.3f);
    }
}

TEST ("sound: playing, seeking and changing sounds while audio runs is safe")
{
    SoundRenderer r;
    r.prepare (48000.0, 128);
    std::atomic<bool> done { false };
    std::thread audio ([&] { while (! done) render (r, 0.01); });
    std::thread keys ([&] { for (int i = 0; ! done; ++i) { r.play (now (juce::MidiMessage::noteOn (1, 40 + i % 40, 0.5f))); std::this_thread::sleep_for (std::chrono::microseconds (300)); } });

    Log log[2];
    for (int i = 0; i < 150; ++i)
    {
        if (i % 3 == 0) r.setInstrument (std::make_unique<Probe> (log[(i / 3) % 2]));
        if (i % 3 == 1) r.setPiano (makePiano());
        if (i % 5 == 0) r.setPiano (makePiano(), 1 + static_cast<std::size_t> (i) % 4);
        if (i % 7 == 0) r.clear (1 + static_cast<std::size_t> (i) % 4);
        r.setLiveSlot (static_cast<std::size_t> (i) % 5);
        auto p = once ({ event (0.0, 0x90, 60, 90), event (0.05, 0x80, 60, 0) }, { { at (0.01), true } });
        p.loops = i % 2 == 0;
        p.voices.push_back ({ {}, 1, p.events, static_cast<std::size_t> (i) % 5 });
        r.start (p, at (0.0));
        p.clicks.clear();
        r.change (p);
        r.expectBeat ({ i * 1'000'000LL, 500'000'000, 1, 4 });
        std::this_thread::sleep_for (std::chrono::milliseconds (1));
        if (i % 4 == 0) r.stop();
    }

    done = true;
    audio.join();
    keys.join();
    r.setPiano (nullptr);
    CHECK (log[0].alive == 0 && log[1].alive == 0);
}

TEST ("sound: a loop repeats without a gap, and tells when its first pass began")
{
    for (const auto block : { 64, 441, 4096 })                              // the last is longer than some beats
    {
        Log log;
        SoundRenderer r;
        r.prepare (44100.0, block);
        r.setInstrument (std::make_unique<Probe> (log));

        // Starts inside the loop. The note at the end wraps around, so the first pass opens with its note-off.
        const Playback loop { { event (1.0, 0x80, 72, 0), event (1.1, 0x90, 60, 90), event (1.2, 0x80, 60, 0), event (1.65, 0x90, 72, 90) },
                              { { at (1.05), true }, { at (1.4), false } }, at (1.0), at (1.7003), true };
        r.start (loop, at (1.5));
        constexpr std::int64_t clock = 5'000'000'000'000;
        const auto audio = render (r, 7.2, 2, clock);
        CHECK (r.isPlaying());
        CHECK_MSG (std::abs (r.loopBeganNs() - (clock - 500'000'000)) < 100'000, r.loopBeganNs() - clock);

        std::vector<double> struck, clicks;
        for (const auto& h : log.heard) if (h.message.isNoteOn() && h.message.getNoteNumber() == 60) struck.push_back (static_cast<double> (h.sample) / 44100.0);
        CHECK_MSG (struck.size() == 10, struck.size());
        for (std::size_t i = 0; i < struck.size(); ++i) CHECK_MSG (std::abs (struck[i] - (0.2003 + 0.1 + 0.7003 * static_cast<double> (i))) < 0.0001, struck[i]);
        CHECK (r.position() >= loop.start && r.position() < loop.end);

        // A correction of the clicks leaves the notes alone; other music lets go of them.
        log.heard.clear();
        auto other = loop;
        other.clicks.clear();
        r.change (other);
        render (r, block / 44100.0);
        CHECK (std::none_of (log.heard.begin(), log.heard.end(), [] (const auto& h) { return h.message.isSustainPedalOff(); }));
        other.events.clear();
        other.end = at (1.3);
        r.change (other);
        render (r, 0.5);
        CHECK (log.down.empty() && r.isPlaying() && r.position() < other.end);
    }
}

TEST ("sound: a keyboard that is unplugged with keys down leaves no note hanging")
{
    Log log;
    SoundRenderer sound;
    sound.prepare (48000.0, 128);
    sound.setInstrument (std::make_unique<Probe> (log));

    MidiRecorder recorder;
    struct Gate final : MidiGate { using MidiGate::MidiGate; using MidiGate::letGo; } gate (recorder, [&] (const juce::MidiMessage& m) { sound.play (m); });
    gate.setPartPad (PadId { PadId::Type::note, 9, 36 });
    recorder.startAtFirstNote();

    const auto send = [&] (double seconds, juce::MidiMessage m) { m.setTimeStamp (1000.0 + seconds); gate.receive (m); };
    send (0.0, juce::MidiMessage::noteOn (1, 60, 0.8f));
    send (0.1, juce::MidiMessage::noteOn (2, 64, 0.8f));
    send (0.2, juce::MidiMessage::noteOn (1, 67, 0.8f));
    send (0.3, juce::MidiMessage::controllerEvent (1, 64, 127));
    send (0.4, juce::MidiMessage::noteOff (1, 67));
    send (0.5, juce::MidiMessage::noteOn (10, 36, 0.8f));                   // the pad is no note, held or not
    render (sound, 0.05);
    CHECK (log.down == (std::set<int> { 60, 64 }) && gate.pedal() == MidiGate::Pedal::down);

    gate.letGo (at (1002.0).ns);
    render (sound, 0.05);
    CHECK (log.down.empty() && std::any_of (log.heard.end() - 3, log.heard.end(), [] (const auto& h) { return h.message.isSustainPedalOff(); }) && gate.pedal() == MidiGate::Pedal::neverSeen);

    // In the take they end at that moment, and afterwards everything works as before.
    const auto count = log.heard.size();
    gate.letGo (at (1003.0).ns);
    render (sound, 0.05);
    CHECK (log.heard.size() == count);
    send (5.0, juce::MidiMessage::noteOn (1, 60, 0.8f));
    send (5.5, juce::MidiMessage::noteOff (1, 60));

    std::vector<MidiEvent> take;
    recorder.drain (take);
    CHECK_MSG (take.size() == 10, take.size());
    const auto notes = extractNotes (take);
    CHECK (notes.size() == 4);
    for (const auto& n : notes) CHECK_MSG (std::abs (n.end.seconds() - (n.start.seconds() > 4.0 ? 5.5 : 2.0)) < 1e-6, n.end.seconds());
}

TEST ("sound: a layer repeats while it is still being recorded, without disturbing what sounds")
{
    Log log;
    SoundRenderer r;
    r.prepare (48000.0, 128);
    r.setInstrument (std::make_unique<Probe> (log));

    // One second; the take holds a key over most of it.
    Part part;
    part.interpretation.tempoKnown = true;
    part.interpretation.tempoMap = *TempoMap::create (0, { at (0.0), at (0.25), at (0.5), at (0.75), at (1.0) }, { 4 });
    const Parts parts { part };
    const std::vector<MidiEvent> take { event (0.0, 0x90, 40, 90), event (0.9, 0x80, 40, 0) };
    const Loop loop { at (0.0), at (1.0), 1 };
    r.start (playbackOfLoop (take, parts, 0, loop), at (0.0));

    // In pass 0 a short note at 0.5 and one that is still down.
    constexpr std::int64_t clock = 9'000'000'000'000;
    render (r, 0.5, 2, clock);
    r.play (now (juce::MidiMessage::noteOn (1, 72, 0.7f)));
    render (r, 0.2, 2, clock + 500'000'000);
    std::vector<MidiEvent> played { event (0.5, 0x90, 70, 100), event (0.55, 0x80, 70, 0), event (0.6, 0x90, 72, 100) };
    for (auto& e : played) e.time.ns += clock;
    log.heard.clear();
    r.extend (playbackOfLoop (take, withLayer (parts, 0, *makeLayerSoFar (played, r.loopBeganNs(), loop)), 0, loop));

    const auto strikes = [&] (int pitch) { return std::count_if (log.heard.begin(), log.heard.end(), [&] (const auto& h) { return h.message.isNoteOn() && h.message.getNoteNumber() == pitch; }); };
    render (r, 0.15, 2, clock + 700'000'000);
    CHECK (log.heard.empty());                                              // not a second time in this pass, nothing cut off
    CHECK (log.down == (std::set<int> { 40, 72 }));
    render (r, 1.0, 2, clock + 850'000'000);
    CHECK_MSG (strikes (70) == 1, strikes (70));
    render (r, 1.0, 2, clock + 1'850'000'000);
    CHECK (strikes (70) == 2 && strikes (72) == 0 && log.down.contains (72));
}

TEST ("sound: layers have their own instrument, and use that of layer 1 until it is there")
{
    Log main, second;
    SoundRenderer r;
    r.prepare (48000.0, 128);
    r.setInstrument (std::make_unique<Probe> (main));

    // The same key in both: down in layer 2 while it goes up in the take.
    Playback p { { event (0.0, 0x90, 60, 90), event (0.4, 0x80, 60, 0) }, {}, at (0.0), at (1.0), true };
    p.voices.push_back ({ {}, 1, { event (0.2, 0x90, 60, 90), event (0.8, 0x80, 60, 0) }, 3 });
    r.start (p, at (0.0));
    render (r, 0.3);
    CHECK (main.heard.size() >= 3 && second.heard.empty());

    // It arrives in the middle of a note: that one ends where it was playing.
    r.setInstrument (std::make_unique<Probe> (second), 3);
    render (r, 0.3);
    CHECK (main.down.empty() && second.down.empty());
    render (r, 0.65);                                                       // 1.25 s: 0.25 s into the second pass
    CHECK (main.down.contains (60) && second.down.contains (60));
    render (r, 0.25);                                                       // the take lets go, the layer goes on
    CHECK (main.down.empty() && second.down.contains (60));

    // Both are in the mix, and stopping silences both.
    CHECK (render (r, 0.05).getMagnitude (0, 2400) > 0.05f);
    r.stop();
    CHECK (render (r, 0.05).getMagnitude (0, 1000, 1400) == 0.0f);
    CHECK (second.down.empty());
    r.clear (3);
    CHECK (second.alive == 0);
}

TEST ("sound: moving the keyboard to another layer keeps held keys and the pedal right")
{
    Log main, second;
    SoundRenderer r;
    r.prepare (48000.0, 128);
    r.setInstrument (std::make_unique<Probe> (main));
    r.setInstrument (std::make_unique<Probe> (second), 1);

    r.play (now (juce::MidiMessage::controllerEvent (1, 64, 127)));
    r.play (now (juce::MidiMessage::noteOn (1, 60, 0.8f)));
    render (r, 0.02);
    r.setLiveSlot (1);
    r.play (now (juce::MidiMessage::noteOn (1, 64, 0.8f)));
    render (r, 0.02);
    CHECK (main.down == (std::set<int> { 60 }) && second.down == (std::set<int> { 64 }));
    CHECK (main.heard.back().message.isSustainPedalOff() && second.heard.front().message.isSustainPedalOn());

    r.play (now (juce::MidiMessage::noteOff (1, 60)));
    r.play (now (juce::MidiMessage::noteOff (1, 64)));
    render (r, 0.02);
    CHECK (main.down.empty() && second.down.empty());

    // The instrument goes away while a key is down: later keys sound like layer 1.
    r.play (now (juce::MidiMessage::noteOn (1, 65, 0.8f)));
    render (r, 0.02);
    r.clear (1);
    r.play (now (juce::MidiMessage::noteOff (1, 65)));
    r.play (now (juce::MidiMessage::noteOn (1, 67, 0.8f)));
    render (r, 0.02);
    CHECK (main.down == (std::set<int> { 67 }));
}
