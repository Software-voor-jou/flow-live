#include "flow/MidiFileExport.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>

namespace flow
{

namespace
{
    constexpr int ticksPerQuarter = 960;
    using Bytes = std::vector<std::uint8_t>;

    std::int64_t floorMod (std::int64_t a, std::int64_t b) { return (a % b + b) % b; }

    void appendNumber (Bytes& out, std::uint32_t value, int numBytes)
    {
        for (int shift = (numBytes - 1) * 8; shift >= 0; shift -= 8)
            out.push_back (static_cast<std::uint8_t> (value >> shift));
    }

    void appendVariableLength (Bytes& out, std::uint32_t value)
    {
        for (int shift = 21; shift > 0; shift -= 7)
            if (value >= (1u << shift))
                out.push_back (static_cast<std::uint8_t> (0x80u | ((value >> shift) & 0x7fu)));

        out.push_back (static_cast<std::uint8_t> (value & 0x7fu));
    }

    void appendChunk (Bytes& out, const char* type, const Bytes& body)
    {
        out.insert (out.end(), type, type + 4);
        appendNumber (out, static_cast<std::uint32_t> (body.size()), 4);
        out.insert (out.end(), body.begin(), body.end());
    }

    Bytes metaEvent (std::uint8_t type, const std::string& text)
    {
        Bytes b { 0xff, type };
        appendVariableLength (b, static_cast<std::uint32_t> (text.size()));
        b.insert (b.end(), text.begin(), text.end());
        return b;
    }

    /** Collects events in any order; equal ticks keep insertion order. */
    class Track
    {
    public:
        void add (std::int64_t tick, Bytes bytes) { events.emplace_back (std::max<std::int64_t> (0, tick), std::move (bytes)); }

        Bytes body()
        {
            std::stable_sort (events.begin(), events.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });
            Bytes out;
            std::int64_t previous = 0;

            for (const auto& [tick, bytes] : events)
            {
                appendVariableLength (out, static_cast<std::uint32_t> (tick - previous));
                out.insert (out.end(), bytes.begin(), bytes.end());
                previous = tick;
            }

            out.insert (out.end(), { 0x00, 0xff, 0x2f, 0x00 });
            return out;
        }

    private:
        std::vector<std::pair<std::int64_t, Bytes>> events;
    };

    std::string markerText (const AnalysisMarker& m)
    {
        const auto* prefix = m.kind == MarkerKind::chord ? "" : m.kind == MarkerKind::phrase ? "Phrase" : "Section";
        const auto label = m.kind == MarkerKind::chord && m.label.empty() ? std::string ("?") : m.label;
        return std::string (prefix) + (*prefix != 0 && ! label.empty() ? ": " : "") + label;
    }

    /** MIDI stores whole microseconds per beat. Rounding every beat on its own would drift, so the
        written tempo is corrected as soon as the file runs more than 20 us away from the map. */
    void addTempo (Track& track, const TempoMap& map, std::int64_t numBeats, std::int64_t startTick, int ticksPerBeat)
    {
        const auto origin = map.timeAt ({ 0.0 }).ns;
        const auto quarters = map.meter().quartersPerBeat();
        std::int64_t written = 0, current = 0;      // us, and us per quarter note

        for (std::int64_t beat = 0; beat < numBeats; ++beat)
        {
            const auto target = (map.timeAt ({ static_cast<double> (beat + 1) }).ns - origin + 500) / 1000;

            if (current == 0 || std::abs (written + std::llround (static_cast<double> (current) * quarters) - target) > 20)
            {
                current = std::clamp<std::int64_t> (std::llround (static_cast<double> (target - written) / quarters), 1, 0xffffff);
                Bytes b { 0xff, 0x51, 0x03 };
                appendNumber (b, static_cast<std::uint32_t> (current), 3);
                track.add (startTick + beat * ticksPerBeat, std::move (b));
            }

            written += std::llround (static_cast<double> (current) * quarters);
        }
    }

    /** One part on the ruler of the file. `map` counts from zero at `startTick`. */
    struct Stretch
    {
        TempoMap map;
        std::int64_t firstBeat = 0;         ///< The beat of the part that became beat zero.
        std::int64_t numBeats = 0, startTick = 0;

        int ticksPerBeat() const { return static_cast<int> (ticksPerQuarter * map.meter().quartersPerBeat()); }
        std::int64_t tickAt (PerformanceTime t) const { return startTick + static_cast<std::int64_t> (std::llround (map.beatAt (t).beats * ticksPerBeat())); }
    };

    /** The last beat of a part is stretched a little, so that it ends where the next part begins. */
    std::vector<Stretch> layOut (const Parts& parts, PerformanceTime firstEvent, PerformanceTime lastEvent)
    {
        std::vector<Stretch> result;
        const auto firstBeatOf = [&] (std::size_t i)
        {
            const auto& map = parts[i].interpretation.tempoMap;
            return i == 0 ? (map.barPositionOf ({ map.beatAt (firstEvent).beats + 1.0e-6 }).bar - 1) * map.meter().beatsPerBar()
                          : static_cast<std::int64_t> (std::llround (map.beatAt (parts[i].start).beats));
        };

        for (std::size_t i = 0; i < parts.size(); ++i)
        {
            const auto& map = parts[i].interpretation.tempoMap;
            const auto first = firstBeatOf (i);
            const auto isLast = i + 1 == parts.size();
            const auto endBeat = map.beatAt (isLast ? lastEvent : parts[i + 1].start).beats;
            const auto end = std::max (first + 1, static_cast<std::int64_t> (isLast ? std::ceil (endBeat) : std::round (endBeat)));

            std::vector<PerformanceTime> times;
            for (auto b = first; b <= end; ++b) times.push_back (map.timeAt ({ static_cast<double> (b) }));

            if (! isLast)
            {
                times.back() = parts[i + 1].interpretation.tempoMap.timeAt ({ static_cast<double> (firstBeatOf (i + 1)) });
                const auto tooShort = [&] { return static_cast<double> (times.back().ns - times[times.size() - 2].ns) < 30.0e9 / map.bpmAt (times.back()); };
                while (times.size() > 2 && tooShort()) times.erase (times.end() - 2);
            }

            const auto numBeats = static_cast<std::int64_t> (times.size()) - 1;
            const auto startTick = result.empty() ? 0 : result.back().startTick + result.back().numBeats * result.back().ticksPerBeat();
            auto own = TempoMap::create (0, std::move (times), map.meter());
            result.push_back ({ own ? std::move (*own) : TempoMap::constant (map.bpmAt (parts[i].start), map.timeAt ({ static_cast<double> (first) }), map.meter()),
                                first, numBeats, startTick });
        }

        return result;
    }

    /** A bar that a part leaves unfinished gets a time signature of its own, so the next part starts on a bar line. */
    void addMeters (Track& track, const Stretch& s)
    {
        const auto meter = s.map.meter();
        const auto bar = static_cast<std::int64_t> (meter.beatsPerBar());
        const auto add = [&] (std::int64_t beat, std::int64_t beats)
        {
            track.add (s.startTick + beat * s.ticksPerBeat(), { 0xff, 0x58, 0x04, static_cast<std::uint8_t> (beats * (meter.isCompound() ? 3 : 1)),
                                                                static_cast<std::uint8_t> (meter.isCompound() ? 3 : 2),
                                                                static_cast<std::uint8_t> (24 * meter.quartersPerBeat()), 0x08 });
        };

        const auto pickup = std::min (s.numBeats, floorMod (-s.firstBeat, bar));
        const auto rest = (s.numBeats - pickup) % bar;
        if (pickup > 0) add (0, pickup);
        if (s.numBeats - pickup >= bar) add (pickup, bar);
        if (rest > 0) add (s.numBeats - rest, rest);
    }

} // namespace

std::vector<std::uint8_t> exportMidiFile (const std::vector<MidiEvent>& events, const Parts& parts)
{
    if (events.empty())
        return {};

    const auto [first, last] = std::minmax_element (events.begin(), events.end(), [] (const auto& a, const auto& b) { return a.time < b.time; });
    auto stretches = layOut (parts, first->time, last->time);

    const auto tickAt = [&] (PerformanceTime t)
    {
        const auto next = std::upper_bound (stretches.begin() + 1, stretches.end(), t, [] (PerformanceTime time, const Stretch& s) { return time < s.map.timeAt ({ 0.0 }); });
        return (next - 1)->tickAt (t);
    };

    Track conductor;
    conductor.add (0, metaEvent (0x03, "FlowLive"));

    for (std::size_t i = 0; i < parts.size(); ++i)
    {
        // The last part ends with a whole bar: there is nothing after it to line up with.
        auto s = stretches[i];
        if (i + 1 == parts.size()) s.numBeats += floorMod (-(s.numBeats + s.firstBeat), s.map.meter().beatsPerBar());
        addMeters (conductor, s);
        addTempo (conductor, stretches[i].map, stretches[i].numBeats, stretches[i].startTick, stretches[i].ticksPerBeat());

        if (parts.size() > 1)
            conductor.add (stretches[i].startTick, metaEvent (0x06, parts[i].name.empty() ? "Part " + std::to_string (i + 1) : parts[i].name));

        for (const auto& m : parts[i].interpretation.markers)
            conductor.add (tickAt (m.time), metaEvent (0x06, markerText (m)));
    }

    std::map<int, Track> tracks;
    std::map<std::pair<int, int>, int> held;

    for (const auto& e : events)
    {
        auto [it, isNew] = tracks.try_emplace (e.channel());

        if (isNew)
            it->second.add (0, metaEvent (0x03, "FlowLive MIDI " + std::to_string (e.channel() + 1)));

        it->second.add (tickAt (e.time), Bytes (e.bytes.begin(), e.bytes.begin() + e.size));

        if (e.isNoteOn())
            ++held[{ e.channel(), e.bytes[1] }];
        else if (e.isNoteOff())
            held[{ e.channel(), e.bytes[1] }] = 0;
    }

    for (const auto& [key, count] : held)
        if (count > 0)
            tracks[key.first].add (std::max (tickAt (last->time), tickAt (first->time) + 1),
                                   { static_cast<std::uint8_t> (0x80 | key.first), static_cast<std::uint8_t> (key.second), 0x40 });

    // Layer 2 of every part shares a track, and so on.
    std::vector<Track> layerTracks;

    for (std::size_t i = 0; i < parts.size(); ++i)
        for (std::size_t j = 0; j < parts[i].layers.size(); ++j)
        {
            if (j == layerTracks.size()) layerTracks.emplace_back().add (0, metaEvent (0x03, parts[i].layers[j].name.empty() ? "Layer " + std::to_string (j + 2) : parts[i].layers[j].name));

            for (const auto& n : notesOf (parts[i].layers[j]))
            {
                const auto isLast = i + 1 == parts.size();
                if (partAt (parts, n.start) != i) continue;
                const auto on = tickAt (n.start);
                const auto off = std::max (on + 1, tickAt (isLast ? n.end : std::min (n.end, parts[i + 1].start)));
                layerTracks[j].add (on, { static_cast<std::uint8_t> (0x90 | n.channel), static_cast<std::uint8_t> (n.pitch), static_cast<std::uint8_t> (n.velocity) });
                layerTracks[j].add (off, { static_cast<std::uint8_t> (0x80 | n.channel), static_cast<std::uint8_t> (n.pitch), 0x40 });
            }
        }

    Bytes header, file;
    appendNumber (header, 1, 2);
    appendNumber (header, static_cast<std::uint32_t> (tracks.size() + layerTracks.size() + 1), 2);
    appendNumber (header, ticksPerQuarter, 2);
    appendChunk (file, "MThd", header);
    appendChunk (file, "MTrk", conductor.body());

    for (auto& [channel, track] : tracks)
        appendChunk (file, "MTrk", track.body());

    for (auto& track : layerTracks)
        appendChunk (file, "MTrk", track.body());

    return file;
}

} // namespace flow
