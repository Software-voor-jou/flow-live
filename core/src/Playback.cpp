#include "flow/Playback.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>

namespace flow
{

bool Layer::operator== (const Layer& other) const
{
    return name == other.name && loopStart == other.loopStart && loopNs == other.loopNs && mix == other.mix && sound == other.sound
           && (events == other.events || (events != nullptr && other.events != nullptr && *events == *other.events));
}

std::vector<Note> notesOf (const Layer& layer)
{
    if (layer.events == nullptr || layer.loopNs <= 0) return {};

    auto notes = extractNotes (*layer.events);

    for (auto& n : notes)
    {
        const auto passes = std::max<std::int64_t> (0, n.start.ns - layer.loopStart.ns) / layer.loopNs;
        n.start.ns -= passes * layer.loopNs;
        n.end.ns -= passes * layer.loopNs;
    }

    std::stable_sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b) { return a.start < b.start; });
    return notes;
}

std::optional<Loop> loopOf (const std::vector<Note>& take, const Parts& parts, std::size_t index)
{
    if (index >= parts.size() || ! parts[index].interpretation.tempoKnown) return {};

    const auto& map = parts[index].interpretation.tempoMap;
    const auto beatsPerBar = map.meter().beatsPerBar();
    constexpr double early = 0.125;         // of a beat
    auto bars = parts[index].loopBars;

    if (bars <= 0)
    {
        const auto isLast = index + 1 == parts.size();
        const auto notes = notesOfPart (take, parts, index);
        if (notes.empty()) return {};

        // The last bar counts when something begins in it, but a single final note on its first beat is a landing.
        bars = isLast ? static_cast<int> (std::ceil ((map.beatAt (notes.back().start).beats - 0.5) / beatsPerBar))
                      : static_cast<int> (std::llround (map.beatAt (parts[index + 1].start).beats / beatsPerBar));
    }

    bars = std::max (1, bars);
    const Loop loop { map.timeAt ({ -early }), map.timeAt ({ static_cast<double> (bars * beatsPerBar) - early }), bars };
    return loop.lengthNs() > 0 ? std::optional (loop) : std::nullopt;
}

std::optional<Layer> makeLayer (const std::vector<MidiEvent>& played, std::int64_t loopBeganNs, const Loop& loop)
{
    auto events = std::make_shared<std::vector<MidiEvent>>();

    for (auto e : played)
        if (e.time.ns >= loopBeganNs)
        {
            e.time.ns += loop.start.ns - loopBeganNs;
            events->push_back (e);
        }

    if (loop.lengthNs() <= 0 || std::none_of (events->begin(), events->end(), [] (const auto& e) { return e.isNoteOn(); })) return {};
    return Layer { {}, std::move (events), loop.start, loop.lengthNs(), {} };
}

namespace
{
    constexpr std::int64_t shortestNs = 1'000'000;

    struct Sounding { std::int64_t start, end; int pitch, channel, velocity; };

    MidiEvent noteEvent (std::int64_t ns, const Sounding& n, bool on)
    {
        return { { ns }, { static_cast<std::uint8_t> ((on ? 0x90 : 0x80) | n.channel), static_cast<std::uint8_t> (n.pitch), static_cast<std::uint8_t> (on ? n.velocity : 0) }, 3 };
    }

    bool isAudible (const Part& part, const Mix& mix)
    {
        const auto anySolo = part.mix.solo || std::any_of (part.layers.begin(), part.layers.end(), [] (const Layer& l) { return l.mix.solo; });
        return ! mix.muted && mix.volume > 0.0 && (mix.solo || ! anySolo);
    }

    int scaled (int velocity, double volume) { return std::clamp (static_cast<int> (std::lround (velocity * volume)), 1, 127); }

    /** Wheels and the like. Notes already contain the pedal, so that it holds only the notes of its own layer. */
    bool isExpression (const MidiEvent& e) { return ! e.isNoteOn() && ! e.isNoteOff() && ! e.isSustain(); }

    /** At the same moment a key goes up before it goes down again. */
    void sort (std::vector<MidiEvent>& events)
    {
        std::stable_sort (events.begin(), events.end(), [] (const auto& a, const auto& b)
        {
            return a.time != b.time ? a.time < b.time : ! a.isNoteOn() && b.isNoteOn();
        });
    }

    /** One key can only sound once, so a note that is struck again ends the earlier one and lasts for both. */
    std::vector<MidiEvent> toEvents (std::vector<Sounding> notes)
    {
        std::stable_sort (notes.begin(), notes.end(), [] (const auto& a, const auto& b) { return a.start < b.start; });
        std::map<std::pair<int, int>, Sounding> down;
        std::vector<MidiEvent> events;

        for (auto n : notes)
        {
            n.end = std::max (n.end, n.start + shortestNs);
            const auto key = std::pair { n.channel, n.pitch };

            if (const auto held = down.find (key); held != down.end())
            {
                // The same key at the same moment in two layers is one note.
                if (n.start - held->second.start < shortestNs)
                {
                    held->second.end = std::max (held->second.end, n.end);
                    continue;
                }

                events.push_back (noteEvent (std::min (held->second.end, n.start), held->second, false));
                n.end = std::max (n.end, held->second.end);
            }

            events.push_back (noteEvent (n.start, n, true));
            down.insert_or_assign (key, n);
        }

        for (const auto& [key, n] : down) events.push_back (noteEvent (n.end, n, false));
        return events;
    }
}

std::optional<Layer> makeLayerSoFar (const std::vector<MidiEvent>& played, std::int64_t loopBeganNs, const Loop& loop)
{
    constexpr PerformanceTime never { std::numeric_limits<std::int64_t>::max() };
    std::vector<MidiEvent> ended;

    for (const auto& n : extractNotes (played, never))
        if (n.end != never)
            for (const auto on : { true, false })
                ended.push_back (noteEvent (on ? n.start.ns : n.end.ns, { n.start.ns, n.end.ns, n.pitch, n.channel, n.velocity }, on));

    sort (ended);
    return makeLayer (ended, loopBeganNs, loop);
}

void releaseAll (std::vector<MidiEvent>& events, PerformanceTime at)
{
    std::array<std::array<bool, 128>, 16> down {};
    std::array<bool, 16> pedal {};

    for (const auto& e : events)
    {
        const auto channel = static_cast<std::size_t> (e.channel());
        if (e.isNoteOn() || e.isNoteOff()) down[channel][e.bytes[1] & 0x7f] = e.isNoteOn();
        if (e.isSustain()) pedal[channel] = e.bytes[2] >= 64;
    }

    if (! events.empty()) at = std::max (at, events.back().time);

    for (std::size_t c = 0; c < 16; ++c)
    {
        for (std::size_t key = 0; key < 128; ++key)
            if (down[c][key]) events.push_back ({ at, { static_cast<std::uint8_t> (0x80 | c), static_cast<std::uint8_t> (key), 0 }, 3 });
        if (pedal[c]) events.push_back ({ at, { static_cast<std::uint8_t> (0xb0 | c), 64, 0 }, 3 });
    }
}

Parts withLayer (Parts parts, std::size_t index, Layer layer)
{
    auto& part = parts[index];
    layer.mix.solo = part.mix.solo || std::any_of (part.layers.begin(), part.layers.end(), [] (const Layer& l) { return l.mix.solo; });
    part.layers.push_back (std::move (layer));
    return parts;
}

Voice nextVoice (const Part& part, const LayerSound& sound)
{
    const auto same = std::count_if (part.layers.begin(), part.layers.end(), [&] (const Layer& l) { return l.sound == sound; });
    return { sound, static_cast<int> (same) + 1 };
}

Voice voiceFor (const Part& part, std::size_t layer)
{
    const auto& sound = part.layers[layer].sound;
    const auto end = part.layers.begin() + static_cast<std::ptrdiff_t> (layer) + 1;
    return { sound, static_cast<int> (std::count_if (part.layers.begin(), end, [&] (const Layer& l) { return l.sound == sound; })) };
}

namespace
{
    /** Collects the notes per instrument. */
    struct VoiceNotes
    {
        std::vector<Voice> voices;
        std::vector<std::vector<Sounding>> notes;

        std::vector<Sounding>& of (const Voice& voice)
        {
            const auto found = std::find (voices.begin(), voices.end(), voice);
            const auto index = static_cast<std::size_t> (found - voices.begin());
            if (found == voices.end())
            {
                voices.push_back (voice);
                notes.emplace_back();
            }
            return notes[index];
        }
    };
}

Playback playbackOfTake (const std::vector<MidiEvent>& take, const Parts& parts)
{
    Playback p;
    if (take.empty()) return p;

    p.end = take.back().time;
    p.clicks = clicksFor (parts, p.end);

    if (std::all_of (parts.begin(), parts.end(), [] (const Part& part) { return part.layers.empty() && part.mix == Mix {}; }))
    {
        p.events = take;
        return p;
    }

    const auto takeNotes = extractNotes (take);
    std::vector<Sounding> notes;
    VoiceNotes layers;

    for (std::size_t i = 0; i < parts.size(); ++i)
    {
        const auto& part = parts[i];
        const auto end = i + 1 < parts.size() ? parts[i + 1].start.ns : p.end.ns;

        if (isAudible (part, part.mix))
            for (const auto& n : notesOfPart (takeNotes, parts, i)) notes.push_back ({ n.start.ns, n.end.ns, n.pitch, n.channel, scaled (n.velocity, part.mix.volume) });

        for (std::size_t l = 0; l < part.layers.size(); ++l)
        {
            auto& own = layers.of (voiceFor (part, l));     // also when muted, so that it is ready to come back
            if (const auto& layer = part.layers[l]; isAudible (part, layer.mix))
                for (const auto& n : notesOf (layer))
                    if (n.start.ns < end) own.push_back ({ std::max<std::int64_t> (0, n.start.ns), std::min (n.end.ns, end), n.pitch, n.channel, scaled (n.velocity, layer.mix.volume) });
        }
    }

    p.events = toEvents (std::move (notes));
    for (const auto& e : take) if (isExpression (e)) p.events.push_back (e);
    sort (p.events);
    if (! p.events.empty()) p.end = std::max (p.end, p.events.back().time);

    for (std::size_t v = 0; v < layers.voices.size(); ++v)
    {
        auto& events = p.voices.emplace_back (std::move (layers.voices[v])).events;
        events = toEvents (std::move (layers.notes[v]));
        sort (events);
        if (! events.empty()) p.end = std::max (p.end, events.back().time);
    }

    return p;
}

Playback playbackOfLoop (const std::vector<MidiEvent>& take, const Parts& parts, std::size_t index, const Loop& loop)
{
    const auto& part = parts[index];
    const auto length = loop.lengthNs();
    const auto isInside = [&] (PerformanceTime t) { return t >= loop.start && t < loop.end; };
    std::vector<Sounding> notes;
    VoiceNotes layers;

    // The previous pass as well, for what rings on into this one.
    const auto add = [&] (std::vector<Sounding>& to, const Note& n, std::int64_t end, double volume)
    {
        if (! isInside (n.start)) return;
        for (const auto shift : { -length, std::int64_t { 0 } })
            to.push_back ({ n.start.ns + shift, std::min (end, n.start.ns + length - shortestNs) + shift, n.pitch, n.channel, scaled (n.velocity, volume) });
    };

    if (isAudible (part, part.mix))
        for (const auto& n : notesOfPart (extractNotes (take), parts, index)) add (notes, n, std::min (n.end.ns, loop.end.ns), part.mix.volume);

    for (std::size_t l = 0; l < part.layers.size(); ++l)
    {
        auto& own = layers.of (voiceFor (part, l));         // also when muted, so that it is ready to come back
        if (const auto& layer = part.layers[l]; isAudible (part, layer.mix))
            for (const auto& n : notesOf (layer)) add (own, n, n.end.ns, layer.mix.volume);
    }

    Playback p;
    p.start = loop.start;
    p.end = loop.end;
    p.loops = true;

    const auto onePass = [&] (std::vector<Sounding> all)
    {
        std::vector<MidiEvent> events;

        for (auto e : toEvents (std::move (all)))
        {
            if (e.time == loop.end && e.isNoteOff()) e.time.ns -= 1;
            if (isInside (e.time)) events.push_back (e);
        }

        sort (events);
        return events;
    };

    p.events = onePass (std::move (notes));

    for (std::size_t v = 0; v < layers.voices.size(); ++v)
        p.voices.emplace_back (std::move (layers.voices[v])).events = onePass (std::move (layers.notes[v]));

    if (isAudible (part, part.mix))
        for (const auto& e : take)
            if (isExpression (e) && isInside (e.time) && partAt (parts, e.time) == index) p.events.push_back (e);

    sort (p.events);

    // The loop may run past the part or the take, so the beats are counted here.
    const auto& map = part.interpretation.tempoMap;
    for (int beat = 0; beat < loop.bars * map.meter().beatsPerBar(); ++beat)
        p.clicks.push_back ({ map.timeAt ({ static_cast<double> (beat) }), beat % map.meter().beatsPerBar() == 0 });

    return p;
}

} // namespace flow
