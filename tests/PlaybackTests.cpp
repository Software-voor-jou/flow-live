#include "Performance.h"
#include "TestFramework.h"
#include "flow/MidiFileExport.h"
#include "flow/Playback.h"

#include <set>

using namespace flow;

namespace
{
    PerformanceTime at (double s) { return PerformanceTime::fromSeconds (s); }

    MidiEvent event (double seconds, int a, int b, int c) { return { at (seconds), { static_cast<std::uint8_t> (a), static_cast<std::uint8_t> (b), static_cast<std::uint8_t> (c) }, 3 }; }

    /** Two parts of four bars, at 120 and at 90 BPM, a chord on every beat. The tempo breathes. */
    struct Song
    {
        std::vector<MidiEvent> take;
        Parts parts;

        Song()
        {
            perf::Player p ([] (double b) { return (b < 16.0 ? 120.0 : 90.0) + 3.0 * std::sin (b); }, 0.0, 0.0, 3);
            for (int b = 0; b < 32; ++b) p.chord (b, 1, { 48, 60, 64 }, 90);
            take = p.events();

            const auto map = [&] (int first, int count)
            {
                std::vector<PerformanceTime> beats;
                for (int b = first; b < first + count; ++b) beats.push_back (at (p.timeOf (b)));
                return *TempoMap::create (0, beats, { 4 });
            };

            parts.resize (2);
            parts[0].interpretation.tempoMap = map (0, 17);
            parts[1].interpretation.tempoMap = map (16, 17);
            parts[1].start = at (p.timeOf (16));
            for (auto& part : parts) part.interpretation.tempoKnown = true;
        }

        std::vector<Note> notes() const { return extractNotes (take); }
    };

    /** Played over a loop: one note for each `beat` of `passes`, counted through all of them. */
    Layer layerOn (const Loop& loop, const TempoMap& map, std::vector<double> beats, int pitch, double length = 0.25)
    {
        std::vector<MidiEvent> events;
        const auto perLoop = loop.bars * map.meter().beatsPerBar();
        const auto timeOf = [&] (double beat)
        {
            const auto pass = std::floor (beat / perLoop);
            return map.timeAt ({ beat - pass * perLoop }).seconds() + pass * static_cast<double> (loop.lengthNs()) * 1.0e-9 - loop.start.seconds() + 1000.0;
        };

        for (const auto b : beats)
        {
            events.push_back (event (timeOf (b), 0x90, pitch, 100));
            events.push_back (event (timeOf (b + length), 0x80, pitch, 0));
        }

        return *makeLayer (events, at (1000.0).ns, loop);
    }

    std::vector<double> strikes (const Playback& p, int pitch)
    {
        std::vector<double> t;
        const auto add = [&] (const std::vector<MidiEvent>& events) { for (const auto& e : events) if (e.isNoteOn() && e.bytes[1] == pitch) t.push_back (e.time.seconds()); };
        add (p.events);
        for (const auto& v : p.voices) add (v.events);
        std::sort (t.begin(), t.end());
        return t;
    }

    /** Whatever the loop does, a key never goes down twice, and after a pass exactly as many are down as at its start. */
    bool isPlayable (const Playback& p)
    {
        for (const auto& v : p.voices)
            if (! isPlayable ({ v.events, {}, p.start, p.end, p.loops })) return false;

        std::set<std::pair<int, int>> down;
        for (int pass = 0; pass < 3; ++pass)
        {
            auto previous = p.start;
            for (const auto& e : p.events)
            {
                const auto key = std::pair { static_cast<int> (e.channel()), static_cast<int> (e.bytes[1]) };
                if (e.time < previous || e.time < p.start || (p.loops && e.time >= p.end)) return false;
                previous = e.time;
                if (e.isNoteOn() && ! down.insert (key).second) return false;
                if (e.isNoteOff()) down.erase (key);
            }
            if (! p.loops) return down.empty();
        }
        return true;
    }
}

TEST ("loop: whole bars, up to where the part was played")
{
    Song song;
    const auto first = loopOf (song.notes(), song.parts, 0);
    CHECK (first && first->bars == 4);
    const auto& map = song.parts[0].interpretation.tempoMap;
    CHECK (std::abs (first->start.seconds() - map.timeAt ({ -0.125 }).seconds()) < 1e-6);
    CHECK (std::abs (first->end.seconds() - map.timeAt ({ 15.875 }).seconds()) < 1e-6);

    const auto second = loopOf (song.notes(), song.parts, 1);
    CHECK (second && second->bars == 4);

    // Ending on the one of the next bar does not add a bar; playing on in it does.
    const auto end = song.parts[1].interpretation.tempoMap;
    song.take.push_back (event (end.timeAt ({ 16.0 }).seconds(), 0x90, 48, 90));
    song.take.push_back (event (end.timeAt ({ 19.0 }).seconds(), 0x80, 48, 0));
    CHECK (loopOf (song.notes(), song.parts, 1)->bars == 4);
    song.take.push_back (event (end.timeAt ({ 19.1 }).seconds(), 0x90, 50, 90));
    song.take.push_back (event (end.timeAt ({ 19.2 }).seconds(), 0x80, 50, 0));
    CHECK (loopOf (song.notes(), song.parts, 1)->bars == 5);

    song.parts[0].loopBars = 2;
    CHECK (loopOf (song.notes(), song.parts, 0)->bars == 2);
    song.parts[0].interpretation.tempoKnown = false;
    CHECK (! loopOf (song.notes(), song.parts, 0).has_value());
    CHECK (! loopOf (song.notes(), song.parts, 7).has_value());
}

TEST ("layers: what was played in any pass lands on the beat it was played on")
{
    const Song song;
    const auto loop = *loopOf (song.notes(), song.parts, 0);
    const auto& map = song.parts[0].interpretation.tempoMap;
    const auto layer = layerOn (loop, map, { 1.5, 16.0, 16.0 + 7.25, 64.0 + 15.5 }, 80);

    // The recording itself keeps all its passes.
    CHECK (layer.events->back().time.seconds() - layer.events->front().time.seconds() > 30.0);

    const auto notes = notesOf (layer);
    CHECK (notes.size() == 4);
    const double expected[] { 0.0, 1.5, 7.25, 15.5 };
    for (std::size_t i = 0; i < 4; ++i) CHECK_MSG (std::abs (map.beatAt (notes[i].start).beats - expected[i]) < 1e-3, map.beatAt (notes[i].start).beats);

    // Nothing played, or only the release of an earlier key: no layer.
    CHECK (! makeLayer ({}, 0, loop).has_value());
    CHECK (! makeLayer ({ event (1.0, 0x80, 60, 0) }, 0, loop).has_value());
    CHECK (! makeLayer ({ event (1.0, 0x90, 60, 90) }, at (2.0).ns, loop).has_value());
}

TEST ("layers: they never change the tempo, the take or another part")
{
    Song song;
    const auto loop = *loopOf (song.notes(), song.parts, 0);
    const auto before = song.parts;
    song.parts[0].layers.push_back (layerOn (loop, song.parts[0].interpretation.tempoMap, { 0.33, 1.7, 2.9, 5.1 }, 80));

    const auto with = analyseParts (song.notes(), song.parts);
    const auto without = analyseParts (song.notes(), before);
    CHECK (with[0].interpretation == without[0].interpretation && with[1] == without[1]);
    CHECK (with[0].layers == song.parts[0].layers);

    const auto second = playbackOfLoop (song.take, song.parts, 1, *loopOf (song.notes(), song.parts, 1));
    CHECK (strikes (second, 80).empty() && strikes (second, 60).size() == 16);
}

TEST ("loop: all layers sound together, with the breathing tempo of the first")
{
    Song song;
    const auto loop = *loopOf (song.notes(), song.parts, 0);
    const auto& map = song.parts[0].interpretation.tempoMap;
    for (int i = 0; i < 3; ++i) song.parts[0].layers.push_back (layerOn (loop, map, { 1.0 + i, 24.0 + i }, 80 + i));

    const auto p = playbackOfLoop (song.take, song.parts, 0, loop);
    CHECK (p.loops && p.start == loop.start && p.end == loop.end && isPlayable (p));
    CHECK (strikes (p, 60).size() == 16);
    CHECK (p.clicks.size() == 16 && p.clicks[4].startsBar && ! p.clicks[5].startsBar);

    for (int i = 0; i < 3; ++i)
    {
        const auto t = strikes (p, 80 + i);
        CHECK (t.size() == 2);
        CHECK (std::abs (t[0] - p.clicks[static_cast<std::size_t> (1 + i)].time.seconds()) < 1e-4);
        CHECK (std::abs (t[1] - p.clicks[static_cast<std::size_t> (8 + i)].time.seconds()) < 1e-4);
    }
}

TEST ("loop: mute, solo and volume do what they say")
{
    Song song;
    const auto loop = *loopOf (song.notes(), song.parts, 0);
    for (int i = 0; i < 2; ++i) song.parts[0].layers.push_back (layerOn (loop, song.parts[0].interpretation.tempoMap, { 1.0 }, 80 + i));
    auto& part = song.parts[0];
    const auto heard = [&]
    {
        const auto p = playbackOfLoop (song.take, song.parts, 0, loop);
        const auto whole = playbackOfTake (song.take, song.parts);
        std::string s;
        for (const auto pitch : { 60, 80, 81 })
        {
            CHECK (strikes (p, pitch).empty() == (strikes (whole, pitch).size() < (pitch == 60 ? 17u : 1u)));
            s += strikes (p, pitch).empty() ? '-' : '+';
        }
        return s;
    };

    CHECK (heard() == "+++");
    part.layers[0].mix.muted = true;    CHECK (heard() == "+-+");
    part.layers[0].mix = {};
    part.layers[1].mix.solo = true;     CHECK (heard() == "--+");
    part.mix.solo = true;               CHECK (heard() == "+-+");
    part.layers[1].mix.muted = true;    CHECK (heard() == "+--");
    part.mix = {};
    part.layers[1].mix = {};
    part.mix.muted = true;              CHECK (heard() == "-++");
    part.layers[0].mix.volume = 0.0;    CHECK (heard() == "--+");

    part.layers[0].mix.volume = 0.5;
    const auto quiet = playbackOfLoop (song.take, song.parts, 0, loop);
    CHECK (quiet.voices.size() == 2);
    for (const auto& e : quiet.voices[0].events) if (e.isNoteOn()) CHECK (e.bytes[2] == 50);
    for (const auto& e : quiet.voices[1].events) if (e.isNoteOn()) CHECK (e.bytes[2] == 100);
}

TEST ("loop: notes ring over the end, and the same key in two layers never sticks")
{
    Song song;
    const auto loop = *loopOf (song.notes(), song.parts, 0);
    const auto& map = song.parts[0].interpretation.tempoMap;
    song.parts[0].layers.push_back (layerOn (loop, map, { 15.0 }, 80, 2.0));
    auto p = playbackOfLoop (song.take, song.parts, 0, loop);
    CHECK (isPlayable (p));
    const auto off = std::find_if (p.voices[0].events.begin(), p.voices[0].events.end(), [] (const auto& e) { return e.isNoteOff() && e.bytes[1] == 80; });
    CHECK (off != p.voices[0].events.end() && std::abs (map.beatAt (off->time).beats - 1.0) < 0.02);

    // Longer than the loop itself, and on top of a key of the take.
    song.parts[0].layers.push_back (layerOn (loop, map, { 3.0 }, 81, 40.0));
    song.parts[0].layers.push_back (layerOn (loop, map, { 0.5, 4.0, 20.0 }, 60, 1.5));
    CHECK (isPlayable (playbackOfLoop (song.take, song.parts, 0, loop)));
    CHECK (isPlayable (playbackOfTake (song.take, song.parts)));

    perf::Random random (11);
    for (int round = 0; round < 60; ++round)
    {
        std::vector<MidiEvent> played;
        double t = 0.0;
        for (int i = 0; i < 300; ++i)
        {
            t += random.between (0.0, 0.2);
            const auto kind = random.below (5);
            played.push_back (kind == 0 ? event (t, 0xb0, 64, random.below (2) * 127) : event (t, kind < 3 ? 0x90 : 0x80, 58 + random.below (6), 1 + random.below (127)));
        }

        const auto layer = makeLayer (played, at (random.between (0.0, 3.0)).ns, loop);
        CHECK (layer.has_value());
        song.parts[0].layers = { *layer, *layer };
        song.parts[0].loopBars = random.below (7);
        const auto changed = *loopOf (song.notes(), song.parts, 0);
        CHECK (isPlayable (playbackOfLoop (song.take, song.parts, 0, changed)));
        CHECK (isPlayable (playbackOfTake (song.take, song.parts)));
    }
}

TEST ("playback: a take without layers is played exactly as it was recorded")
{
    const Song song;
    const auto p = playbackOfTake (song.take, song.parts);
    CHECK (p.events == song.take && ! p.loops && p.end == song.take.back().time);
    CHECK (playbackOfTake ({}, Parts (1)).events.empty());
}

TEST ("layers: splitting and joining parts loses none")
{
    Song song;
    const auto notes = song.notes();
    const auto loop = *loopOf (notes, song.parts, 0);
    const auto layer = layerOn (loop, song.parts[0].interpretation.tempoMap, { 1.0, 9.0 }, 80);
    song.parts[0].layers.push_back (layer);

    const auto split = *part_edit::startAt (song.parts, notes, song.parts[0].interpretation.tempoMap.timeAt ({ 8.0 }));
    CHECK (split.size() == 3);
    CHECK (strikes (playbackOfTake (song.take, split), 80).size() == 2);
    const auto joined = *part_edit::joinWithPrevious (split, 1);
    CHECK (joined[0].layers.size() == 1 && joined[0].layers[0] == layer);
    CHECK (strikes (playbackOfTake (song.take, joined), 80).size() == 2);
}

TEST ("layers: the exported file has a track for each of them")
{
    Song song;
    const auto without = exportMidiFile (song.take, song.parts);
    const auto loop = *loopOf (song.notes(), song.parts, 0);
    song.parts[0].layers.push_back (layerOn (loop, song.parts[0].interpretation.tempoMap, { 1.0, 25.0 }, 80));
    const auto with = exportMidiFile (song.take, song.parts);
    const std::string text (with.begin(), with.end());
    CHECK (with[11] == without[11] + 1);
    CHECK (text.find ("Layer 2") != std::string::npos);
    CHECK (std::count (text.begin(), text.end(), 'P') >= 4);                // pitch 80: on and off, twice
    CHECK (std::equal (without.begin() + 12, without.end(), with.begin() + 12));
}

TEST ("layers: while recording, notes repeat once they have ended, and held ones wait")
{
    const Song song;
    const auto loop = *loopOf (song.notes(), song.parts, 0);
    const auto began = at (2.0).ns;
    std::vector<MidiEvent> played { event (3.0, 0x90, 80, 90) };
    CHECK (! makeLayerSoFar (played, began, loop).has_value());             // still down

    played.push_back (event (3.5, 0x80, 80, 0));
    played.push_back (event (4.0, 0xb0, 64, 127));
    played.push_back (event (4.1, 0x90, 81, 90));
    played.push_back (event (4.2, 0x80, 81, 0));
    CHECK (notesOf (*makeLayerSoFar (played, began, loop)).size() == 1);    // the pedal holds the second

    played.push_back (event (5.0, 0xb0, 64, 0));
    played.push_back (event (5.5, 0x90, 82, 90));
    const auto notes = notesOf (*makeLayerSoFar (played, began, loop));
    CHECK (notes.size() == 2);
    CHECK (std::abs (notes[1].end.seconds() - loop.start.seconds() - 3.0) < 1e-6);

    // Stopping with a key down gives that note its full length.
    played.push_back (event (5.6, 0xb0, 64, 127));
    releaseAll (played, at (7.0));
    const auto all = notesOf (*makeLayer (played, began, loop));
    CHECK (all.size() == 3 && std::abs (all[2].end.seconds() - all[2].start.seconds() - 1.5) < 1e-6);
    const auto count = played.size();
    releaseAll (played, at (8.0));
    CHECK (played.size() == count);
}

TEST ("layers: a new layer is audible, also when another one is soloed")
{
    Song song;
    const auto loop = *loopOf (song.notes(), song.parts, 0);
    const auto map = song.parts[0].interpretation.tempoMap;
    song.parts = withLayer (song.parts, 0, layerOn (loop, map, { 1.0 }, 80));
    CHECK (! song.parts[0].layers[0].mix.solo);
    song.parts[0].mix.solo = true;
    song.parts = withLayer (song.parts, 0, layerOn (loop, map, { 2.0 }, 81));
    const auto p = playbackOfLoop (song.take, song.parts, 0, loop);
    CHECK (! strikes (p, 60).empty() && strikes (p, 80).empty() && ! strikes (p, 81).empty());
}

TEST ("layers: each has an instrument of its own, so the same key never cuts another layer off")
{
    Song song;
    const auto map = song.parts[0].interpretation.tempoMap;
    const auto loop = *loopOf (song.notes(), song.parts, 0);

    // Key 60 is also struck on every beat of the take.
    for (int i = 0; i < 4; ++i) song.parts = withLayer (song.parts, 0, layerOn (loop, map, { 0.5 }, 60, 6.0));
    song.parts[0].layers[1].sound = { "bass", {} };
    song.parts[0].layers[3].sound = { "bass", {} };

    const auto p = playbackOfLoop (song.take, song.parts, 0, loop);
    CHECK (p.voices.size() == 4);
    for (const auto& v : p.voices)
    {
        CHECK (v.events.size() == 2 && v.events[0].isNoteOn());
        CHECK (std::abs (map.beatAt (v.events[1].time).beats - map.beatAt (v.events[0].time).beats - 6.0) < 0.05);
    }
    CHECK (p.voices[0].copy == 1 && p.voices[2].copy == 2 && p.voices[1].sound.id == "bass" && p.voices[3].copy == 2);
    CHECK (nextVoice (song.parts[0], {}).copy == 3 && nextVoice (song.parts[0], { "organ", {} }).copy == 1);

    // Muting changes nothing about who plays what; other parts use the same instruments.
    song.parts[0].layers[0].mix.muted = true;
    CHECK (voiceFor (song.parts[0], 2).copy == 2);
    const auto second = *loopOf (song.notes(), song.parts, 1);
    song.parts = withLayer (song.parts, 1, layerOn (second, song.parts[1].interpretation.tempoMap, { 1.0 }, 70));
    song.parts[0].layers[0].mix.muted = false;
    CHECK (playbackOfTake (song.take, song.parts).voices.size() == 4);
}
