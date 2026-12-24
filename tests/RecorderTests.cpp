#include "Performance.h"
#include "TestFramework.h"
#include "flow/MidiRecorder.h"

#include <atomic>
#include <thread>

using namespace flow;

TEST ("recorder: keeps every event in order across threads at high density")
{
    MidiRecorder recorder;
    recorder.start (1'000);
    constexpr int total = 500'000;
    std::vector<MidiEvent> received;
    std::atomic<int> drained { 0 };

    std::thread driver ([&]
    {
        for (int i = 0; i < total; ++i)
        {
            const std::uint8_t bytes[] { 0x90, static_cast<std::uint8_t> (i & 0x7f), static_cast<std::uint8_t> ((i >> 7) & 0x7f) };
            recorder.push (1'000 + i, bytes, 3);
            // Never more than half a buffer ahead: on a busy machine the reader may have to wait for its turn.
            while (i - drained.load() > static_cast<int> (MidiRecorder::capacity / 2)) std::this_thread::yield();
        }
        recorder.stop();
    });

    while (recorder.isRecording())
    {
        recorder.drain (received);
        drained = static_cast<int> (received.size());
    }
    driver.join();
    recorder.drain (received);

    const auto lost = recorder.counters().overflowed;
    CHECK_MSG (lost == 0, lost);
    CHECK (received.size() == total);

    bool ordered = true;
    for (std::size_t i = 0; i < received.size(); ++i)
        ordered = ordered && received[i].time.ns == static_cast<std::int64_t> (i)
                  && received[i].bytes[1] == (i & 0x7f) && received[i].bytes[2] == ((i >> 7) & 0x7f);
    CHECK (ordered);
}

TEST ("recorder: simultaneous events keep arrival order")
{
    MidiRecorder recorder;
    recorder.start (0);
    for (std::uint8_t p = 80; p > 60; --p)
    {
        const std::uint8_t bytes[] { 0x90, p, 100 };
        recorder.push (5, bytes, 3);
    }
    std::vector<MidiEvent> received;
    recorder.drain (received);
    CHECK (received.size() == 20);
    for (std::size_t i = 0; i < received.size(); ++i) CHECK (received[i].bytes[1] == 80 - i);
}

TEST ("recorder: anything not stored is counted")
{
    MidiRecorder recorder;
    const std::uint8_t note[] { 0x90, 60, 100 }, sysex[] { 0xf0, 1, 2, 0xf7 }, clock[] { 0xf8 }, broken[] { 0x90, 200, 1 };
    std::vector<MidiEvent> received;

    recorder.push (0, note, 3);
    recorder.start (0);
    recorder.push (1, sysex, 4);
    recorder.push (1, broken, 3);
    recorder.push (1, clock, 1);
    for (std::size_t i = 0; i < MidiRecorder::capacity + 7; ++i) recorder.push (2, note, 3);
    recorder.drain (received);

    CHECK (received.size() == MidiRecorder::capacity);
    CHECK (recorder.counters().overflowed == 7);
    CHECK (recorder.counters().unsupported == 2);
}

TEST ("recorder: a clock running backwards is clamped and reported")
{
    MidiRecorder recorder;
    recorder.start (100);
    const std::uint8_t note[] { 0x90, 60, 100 };
    for (const auto t : { 90, 200, 150, 300 }) recorder.push (t, note, 3);
    std::vector<MidiEvent> r;
    recorder.drain (r);
    CHECK (r[0].time.ns == 0 && r[1].time.ns == 100 && r[2].time.ns == 100 && r[3].time.ns == 200);
    CHECK (recorder.counters().adjusted == 2);
}

TEST ("recorder: time starts at the first note, with the pedal already down")
{
    MidiRecorder recorder;
    std::vector<MidiEvent> r;
    const std::uint8_t release[] { 0x80, 64, 0 }, silentRelease[] { 0x90, 65, 0 }, wheel1[] { 0xb0, 1, 10 }, wheel2[] { 0xb0, 1, 90 };
    const std::uint8_t pedal[] { 0xb0, 64, 127 }, bend[] { 0xe0, 0, 70 }, note[] { 0x90, 60, 100 }, off[] { 0x80, 60, 0 };

    recorder.startAtFirstNote();
    recorder.push (1'000, release, 3);
    recorder.push (1'100, silentRelease, 3);
    recorder.push (2'000, wheel1, 3);
    recorder.push (3'000, pedal, 3);
    recorder.drain (r);
    CHECK (r.empty() && ! recorder.startedAt().has_value());

    recorder.push (4'000, wheel2, 3);
    recorder.push (4'500, bend, 3);
    recorder.push (9'000, note, 3);
    recorder.push (9'400, off, 3);
    recorder.drain (r);

    CHECK (recorder.startedAt() == 9'000);
    CHECK (r.size() == 5);
    if (r.size() != 5) return;
    CHECK (r[0].bytes[1] == 64 && r[1].bytes[2] == 90 && r[2].bytes[0] == 0xe0);
    CHECK (r[2].time.ns == 0 && r[3].time.ns == 0 && r[4].time.ns == 400);
    CHECK (recorder.counters().adjusted == 0);

    // Nothing played: nothing recorded, and the next take starts clean.
    r.clear();
    recorder.startAtFirstNote();
    recorder.push (20'000, pedal, 3);
    recorder.stop();
    recorder.drain (r);
    CHECK (r.empty());
    recorder.startAtFirstNote();
    recorder.push (30'000, note, 3);
    recorder.drain (r);
    CHECK (r.size() == 1);
}

TEST ("notes: pedal, retrigger and hanging notes")
{
    const auto at = [] (double s, int a, int b, int c) { return MidiEvent { PerformanceTime::fromSeconds (s), { static_cast<std::uint8_t> (a), static_cast<std::uint8_t> (b), static_cast<std::uint8_t> (c) }, 3 }; };
    const auto notes = extractNotes ({ at (0, 0xb0, 64, 127), at (1, 0x90, 60, 90), at (2, 0x80, 60, 0), at (3, 0xb0, 64, 0),
                                       at (4, 0x90, 62, 90), at (5, 0x90, 62, 90), at (6, 0x90, 62, 0), at (7, 0x90, 64, 90), at (8, 0xb0, 1, 5) });
    CHECK (notes.size() == 4);
    CHECK (notes[0].end.seconds() == 3.0);
    CHECK (notes[1].end.seconds() == 5.0);
    CHECK (notes[2].end.seconds() == 6.0);
    CHECK (notes[3].end.seconds() == 8.0);
    CHECK (extractNotes ({}).empty());
}
