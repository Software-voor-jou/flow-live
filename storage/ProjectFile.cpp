#include "ProjectFile.h"

namespace flow::storage
{

namespace
{
    using juce::var;

    const char* const kindNames[] { "chord", "phrase", "section" };

    struct InvalidFile { juce::String reason; };

    [[noreturn]] void fail (const juce::String& reason) { throw InvalidFile { reason }; }

    const var& member (const var& object, const char* name)
    {
        if (! object.isObject() || ! object.hasProperty (name))
            fail (TRANS ("missing field") + ": " + juce::String (name));

        return object[name];
    }

    juce::int64 integer (const var& v, juce::int64 low, juce::int64 high)
    {
        if (! v.isInt() && ! v.isInt64())
            fail (TRANS ("expected an integer"));

        const auto value = static_cast<juce::int64> (v);

        if (value < low || value > high)
            fail (TRANS ("number out of range"));

        return value;
    }

    /** A take of more than a day can only come from a damaged file. */
    constexpr juce::int64 maxTimeNs = 86'400'000'000'000;

    PerformanceTime time (const var& v) { return { integer (v, -maxTimeNs, maxTimeNs) }; }

    double fraction (const var& v)
    {
        if (! v.isDouble() && ! v.isInt())
            fail (TRANS ("expected a number"));

        const auto value = static_cast<double> (v);

        if (! (value >= 0.0 && value <= 1.0))
            fail (TRANS ("confidence outside 0..1"));

        return value;
    }

    bool boolean (const var& v)
    {
        if (! v.isBool()) fail (TRANS ("expected true or false"));
        return static_cast<bool> (v);
    }

    std::string text (const var& v)
    {
        if (! v.isString()) fail (TRANS ("expected text"));
        return v.toString().toStdString();
    }

    const juce::Array<var>& array (const var& v)
    {
        if (! v.isArray()) fail (TRANS ("expected a list"));
        return *v.getArray();
    }

    MarkerKind kind (const var& v)
    {
        for (int i = 0; i < 3; ++i)
            if (v.isString() && v.toString() == kindNames[i])
                return static_cast<MarkerKind> (i);

        fail (TRANS ("unknown marker kind"));
    }

    var object (std::initializer_list<std::pair<const char*, var>> members)
    {
        auto o = std::make_unique<juce::DynamicObject>();
        for (const auto& [name, value] : members) o->setProperty (name, value);
        return var (o.release());
    }

    var string (const std::string& s) { return juce::String::fromUTF8 (s.data(), static_cast<int> (s.size())); }
    var number (std::int64_t v)       { return static_cast<juce::int64> (v); }

    Meter readMeter (const var& tempo, juce::int64 version)
    {
        // Schema 1 only knew quarter-note meters.
        const auto m = version == 1 ? Meter { static_cast<int> (integer (member (tempo, "beatsPerBar"), 2, 7)), 4 }
                                    : Meter { static_cast<int> (integer (member (tempo, "meterNumerator"), 1, 64)),
                                              static_cast<int> (integer (member (tempo, "meterDenominator"), 1, 64)) };
        if (! m.isValid()) fail (TRANS ("unknown meter"));
        return m;
    }

    Interpretation interpretation (const var& root, juce::int64 version)
    {
        Interpretation s;
        const auto& tempo = member (root, "tempo");
        std::vector<PerformanceTime> beats;
        for (const auto& b : array (member (tempo, "beatTimesNs"))) beats.push_back (time (b));

        auto map = TempoMap::create (integer (member (tempo, "firstBeat"), -1'000'000'000, 1'000'000'000), std::move (beats),
                                     readMeter (tempo, version));
        if (! map) fail (TRANS ("invalid tempo map"));

        s.tempoMap = std::move (*map);
        s.tempoKnown = boolean (member (tempo, "known"));
        s.tempoIsUserEdited = boolean (member (tempo, "userEdited"));
        s.tempoConfidence = fraction (member (tempo, "confidence"));
        for (const auto& c : array (member (tempo, "beatConfidence"))) s.beatConfidence.push_back (fraction (c));
        if (! s.beatConfidence.empty() && s.beatConfidence.size() != s.tempoMap.beatTimes().size()) fail (TRANS ("beatConfidence does not match the beats"));

        for (const auto& m : array (member (root, "markers")))
            s.markers.push_back ({ kind (member (m, "kind")), time (member (m, "timeNs")), text (member (m, "label")), fraction (member (m, "confidence")),
                                   boolean (member (m, "user")) ? MarkerSource::user : MarkerSource::automatic });

        for (const auto& d : array (member (root, "dismissed")))
            s.dismissed.push_back ({ kind (member (d, "kind")), time (member (d, "timeNs")) });

        for (const auto& k : array (member (root, "keys")))
            s.keys.push_back ({ text (member (k, "name")), fraction (member (k, "confidence")) });

        s.userKey = text (member (root, "userKey"));
        return s;
    }

    std::vector<MidiEvent> readEvents (const var& list)
    {
        std::vector<MidiEvent> events;
        PerformanceTime previous;

        for (const auto& item : array (list))
        {
            const auto& fields = array (item);
            if (fields.size() < 3 || fields.size() > 4) fail (TRANS ("invalid MIDI event"));

            MidiEvent e;
            e.time = time (fields[0]);
            e.size = static_cast<std::uint8_t> (fields.size() - 1);
            for (int i = 0; i < e.size; ++i)
                e.bytes[static_cast<std::size_t> (i)] = static_cast<std::uint8_t> (integer (fields[i + 1], 0, 255));

            if (! isValidChannelMessage (e.bytes.data(), e.size) || (! events.empty() && e.time < previous)) fail (TRANS ("invalid MIDI event"));
            previous = e.time;
            events.push_back (e);
        }

        return events;
    }

    Mix readMix (const var& v) { return { boolean (member (v, "muted")), boolean (member (v, "solo")), fraction (member (v, "volume")) }; }

    Layer readLayer (const var& v)
    {
        // The sound came later in schema 4. Without it, a layer sounds like layer 1.
        const auto optional = [&] (const char* name) { return v.hasProperty (name) ? text (v[name]) : std::string(); };

        return { text (member (v, "name")), std::make_shared<const std::vector<MidiEvent>> (readEvents (member (v, "events"))),
                 time (member (v, "loopStartNs")), integer (member (v, "loopNs"), 1, maxTimeNs), readMix (v),
                 { optional ("soundId"), optional ("soundState") } };
    }

    Project parse (const juce::String& json)
    {
        var root;

        if (const auto r = juce::JSON::parse (json, root); r.failed())
            fail (TRANS ("not valid JSON"));

        if (member (root, "format").toString() != "flow-project")
            fail (TRANS ("this is not a FlowLive project"));

        const auto version = integer (member (root, "schemaVersion"), 1, 1'000'000);

        if (version > schemaVersion)
            fail (TRANS ("created by a newer version of FlowLive"));

        auto events = readEvents (member (root, "events"));
        if (! events.empty() && events.front().time.ns < 0) fail (TRANS ("invalid MIDI event"));

        // Up to schema 2 a project was a single part, written straight into the root.
        if (version < 3)
            return Project (std::move (events), interpretation (root, version));

        Parts parts;

        for (const auto& p : array (member (root, "parts")))
        {
            Part part { text (member (p, "name")), time (member (p, "startNs")), interpretation (p, version) };

            // Before schema 4 there was only what was played in the take.
            if (version >= 4)
            {
                part.mix = readMix (member (p, "mix"));
                if (p.hasProperty ("layerName")) part.layerName = text (p["layerName"]);     // came later
                part.loopBars = static_cast<int> (integer (member (p, "loopBars"), 0, 10'000));
                for (const auto& l : array (member (p, "layers"))) part.layers.push_back (readLayer (l));
            }

            if (! parts.empty() && part.start <= parts.back().start) fail (TRANS ("parts are not in order"));
            parts.push_back (std::move (part));
        }

        if (parts.empty()) fail (TRANS ("a project needs at least one part"));
        return Project (std::move (events), std::move (parts));
    }

    var toVar (const std::vector<MidiEvent>& events)
    {
        juce::Array<var> list;

        for (const auto& e : events)
        {
            juce::Array<var> fields { number (e.time.ns) };
            for (int i = 0; i < e.size; ++i) fields.add (static_cast<int> (e.bytes[static_cast<std::size_t> (i)]));
            list.add (var (fields));
        }

        return list;
    }

    var toVar (const Layer& l)
    {
        return object ({ { "name", string (l.name) }, { "loopStartNs", number (l.loopStart.ns) }, { "loopNs", number (l.loopNs) },
                         { "muted", l.mix.muted }, { "solo", l.mix.solo }, { "volume", l.mix.volume }, { "soundId", string (l.sound.id) }, { "soundState", string (l.sound.state) }, { "events", toVar (*l.events) } });
    }

    var toVar (const Part& part)
    {
        const auto& s = part.interpretation;
        juce::Array<var> beats, beatConfidence, markers, dismissed, keys, layers;

        for (const auto& t : s.tempoMap.beatTimes()) beats.add (number (t.ns));
        for (const auto c : s.beatConfidence) beatConfidence.add (c);

        for (const auto& m : s.markers)
            markers.add (object ({ { "kind", kindNames[static_cast<int> (m.kind)] }, { "timeNs", number (m.time.ns) }, { "label", string (m.label) },
                                   { "confidence", m.confidence }, { "user", m.source == MarkerSource::user } }));

        for (const auto& d : s.dismissed)
            dismissed.add (object ({ { "kind", kindNames[static_cast<int> (d.kind)] }, { "timeNs", number (d.time.ns) } }));

        for (const auto& k : s.keys)
            keys.add (object ({ { "name", string (k.name) }, { "confidence", k.confidence } }));

        for (const auto& l : part.layers) layers.add (toVar (l));
        const auto mix = object ({ { "muted", part.mix.muted }, { "solo", part.mix.solo }, { "volume", part.mix.volume } });

        const auto meter = s.tempoMap.meter();
        const auto tempo = object ({ { "firstBeat", number (s.tempoMap.firstBeat()) }, { "meterNumerator", meter.numerator }, { "meterDenominator", meter.denominator },
                                     { "beatTimesNs", beats }, { "known", s.tempoKnown }, { "userEdited", s.tempoIsUserEdited },
                                     { "confidence", s.tempoConfidence }, { "beatConfidence", beatConfidence } });

        return object ({ { "name", string (part.name) }, { "startNs", number (part.start.ns) }, { "tempo", tempo }, { "markers", markers },
                         { "dismissed", dismissed }, { "keys", keys }, { "userKey", string (s.userKey) },
                         { "mix", mix }, { "layerName", string (part.layerName) }, { "loopBars", part.loopBars }, { "layers", layers } });
    }

} // namespace

juce::String toJson (const Project& project)
{
    juce::Array<var> parts;

    for (const auto& p : project.parts())
        parts.add (toVar (p));

    return juce::JSON::toString (object ({ { "format", "flow-project" }, { "schemaVersion", schemaVersion }, { "events", toVar (project.events()) }, { "parts", parts } }));
}

juce::Result fromJson (const juce::String& json, Project& destination)
{
    try
    {
        destination = parse (json);
        return juce::Result::ok();
    }
    catch (const InvalidFile& e)
    {
        return juce::Result::fail (e.reason);
    }
}

juce::Result save (const Project& project, const juce::File& file)
{
    juce::TemporaryFile temporary (file);

    if (! temporary.getFile().replaceWithText (toJson (project), false, false, "\n") || ! temporary.overwriteTargetFileWithTemporary())
        return juce::Result::fail (TRANS ("Cannot write to") + " " + file.getFullPathName());

    return juce::Result::ok();
}

juce::Result load (const juce::File& file, Project& destination)
{
    if (! file.existsAsFile())
        return juce::Result::fail (TRANS ("File not found"));

    return fromJson (file.loadFileAsString(), destination);
}

} // namespace flow::storage
