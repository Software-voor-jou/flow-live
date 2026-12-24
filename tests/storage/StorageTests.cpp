#include "../Performance.h"
#include "../TestFramework.h"
#include "../Live.h"
#include "ProjectFile.h"
#include "flow/MidiRecorder.h"

#include <regex>

using namespace flow;

namespace
{
    Project example()
    {
        perf::Player p ([] (double b) { return 100.0 + b * 0.2; }, 1.0, 0.012, 9);
        perf::playSong (p, 8);
        const auto events = p.events();
        auto s = analyse (events, {});
        s = marker_edit::remove (s, 1);
        s = marker_edit::add (s, MarkerKind::section, PerformanceTime::fromSeconds (6), "Verse \"é\" \n 1");
        s.userKey = "A minor";
        return Project (events, s);
    }
}

TEST ("storage: a project survives saving and opening")
{
    const auto original = example();
    const auto file = juce::File::createTempFile (".flow");
    CHECK (storage::save (original, file).wasOk());
    Project loaded;
    const auto r = storage::load (file, loaded);
    CHECK_MSG (r.wasOk(), r.getErrorMessage());
    file.deleteFile();

    const auto& a = original.parts().front().interpretation;
    const auto& b = loaded.parts().front().interpretation;
    CHECK (loaded.events() == original.events());
    CHECK (b.tempoMap == a.tempoMap && b.tempoKnown == a.tempoKnown && b.tempoIsUserEdited == a.tempoIsUserEdited);
    CHECK (b.dismissed == a.dismissed && b.userKey == a.userKey && b.keys.size() == a.keys.size());
    CHECK (b.markers.size() == a.markers.size());
    for (std::size_t i = 0; i < std::min (a.markers.size(), b.markers.size()); ++i)
        CHECK (b.markers[i].time == a.markers[i].time && b.markers[i].label == a.markers[i].label && b.markers[i].kind == a.markers[i].kind
               && b.markers[i].source == a.markers[i].source && std::abs (b.markers[i].confidence - a.markers[i].confidence) < 1e-9);
}

TEST ("storage: a newer or foreign file is refused with a reason")
{
    auto project = example();
    const auto events = project.events();
    const auto json = storage::toJson (project);
    CHECK (storage::fromJson (json.replace ("\"schemaVersion\": 4", "\"schemaVersion\": 5"), project).getErrorMessage().contains ("newer"));
    CHECK (storage::fromJson ("{\"a\": 1}", project).failed());
    CHECK (storage::fromJson ("", project).failed());
    CHECK (storage::load (juce::File ("/does/not/exist.flow"), project).failed());
    CHECK (project.events() == events);
}

TEST ("storage: damaged files never crash or replace the open project (fuzz)")
{
    const auto original = example();
    const auto json = storage::toJson (original).toStdString();
    int refused = 0;

    for (unsigned seed = 0; seed < 400; ++seed)
    {
        perf::Random r (seed);
        auto damaged = json;
        const auto size = static_cast<int> (json.size());
        if (seed % 4 == 0) damaged.resize (static_cast<std::size_t> (r.below (size)));
        else for (int i = 1 + r.below (4); i > 0; --i) damaged[static_cast<std::size_t> (r.below (size))] = static_cast<char> (32 + r.below (95));

        auto project = original;
        if (storage::fromJson (juce::String::fromUTF8 (damaged.data(), static_cast<int> (damaged.size())), project).failed())
        {
            ++refused;
            CHECK (project.events() == original.events() && project.parts().front().interpretation == original.parts().front().interpretation);
        }
    }
    CHECK (refused > 100);
}

TEST ("storage: parts survive, and schema 2 opens as one part")
{
    const auto data = juce::File (FLOW_SOURCE_DIR).getChildFile ("tests/data");
    Project old;
    CHECK (storage::load (data.getChildFile ("recording-3.flow"), old).wasOk());
    CHECK (old.parts().size() == 1 && old.parts().front().start.ns == 0 && old.parts().front().interpretation.tempoKnown);

    auto parts = analyseParts (old.notes(), *part_edit::startAt (old.parts(), old.notes(), PerformanceTime::fromSeconds (32.0)));
    parts[1].name = "Drop \"é\"";
    Project again;
    const auto r = storage::fromJson (storage::toJson (Project (old.events(), parts)), again);
    CHECK_MSG (r.wasOk(), r.getErrorMessage());
    CHECK (again.parts().size() == 2 && again.parts()[1].name == parts[1].name && again.parts()[1].start == parts[1].start);
    for (std::size_t i = 0; i < 2; ++i) CHECK (again.parts()[i].interpretation.tempoMap == parts[i].interpretation.tempoMap);

    // Parts out of order, or none at all, can only come from a damaged file.
    std::swap (parts[0], parts[1]);
    CHECK (storage::fromJson (storage::toJson (Project (old.events(), parts)), again).failed());
    CHECK (storage::fromJson (storage::toJson (Project (old.events(), Parts {})), again).failed());
}

TEST ("storage: layers survive, and files from before them still open")
{
    auto parts = example().parts();
    Layer layer { "Bas \"é\"", std::make_shared<const std::vector<MidiEvent>> (example().events()), PerformanceTime::fromSeconds (1.25), 8'000'000'000, { true, false, 0.35 }, { "AudioUnit:Synths/aumu,Pt7q,Mdrt", "AAEC/+==" } };
    parts[0].layers = { layer, layer };
    parts[0].layers[1].mix.solo = true;
    parts[0].mix = { false, true, 0.8 };
    parts[0].loopBars = 8;
    parts[0].layerName = "Akkoorden é";
    const Project original (example().events(), parts);

    Project opened;
    const auto json = storage::toJson (original);
    CHECK (storage::fromJson (json, opened).wasOk());
    const auto isSame = [&]
    {
        const auto& a = original.parts()[0];
        const auto& b = opened.parts()[0];
        return a.layers == b.layers && a.mix == b.mix && a.layerName == b.layerName && a.loopBars == b.loopBars;
    };
    CHECK (isSame());

    for (const auto& [from, to] : { std::pair { "\"loopNs\": 8000000000", "\"loopNs\": 0" }, { "\"volume\": 0.35", "\"volume\": 3.5" }, { "\"loopBars\": 8", "\"loopBars\": -1" }, { "\"layers\"", "\"laye\"" } })
    {
        CHECK_MSG (json.contains (from), from);
        CHECK_MSG (storage::fromJson (json.replace (from, to), opened).failed(), from);
    }
    CHECK (isSame());

    // The first files of schema 4 had no name for layer 1 and no sounds.
    CHECK (storage::fromJson (json.replace ("\"soundId\"", "\"other\"").replace ("\"soundState\"", "\"others\""), opened).wasOk() && opened.parts()[0].layers[0].sound == LayerSound {});
    CHECK (storage::fromJson (json.replace ("\"layerName\"", "\"other\""), opened).wasOk() && opened.parts()[0].layerName.empty());

    // The recordings in tests/data are of schema 3.
    CHECK (storage::load (juce::File (FLOW_SOURCE_DIR).getChildFile ("tests/data/recording-4.flow"), opened).wasOk());
    CHECK (opened.parts()[0].layers.empty() && opened.parts()[0].mix == Mix {});
}

TEST ("storage: files of schema 1 still open, and 6/8 survives saving")
{
    Project old;
    const auto r = storage::load (juce::File (FLOW_SOURCE_DIR).getChildFile ("tests/data/schema-1.flow"), old);
    CHECK_MSG (r.wasOk(), r.getErrorMessage());
    CHECK (old.events().size() == 60 && old.parts().front().interpretation.tempoMap.meter() == (Meter { 3, 4 }));

    auto s = old.parts().front().interpretation;
    s.tempoMap = *tempo_edit::withMeter (s.tempoMap, { 6, 8 });
    Project again;
    CHECK (storage::fromJson (storage::toJson (Project (old.events(), s)), again).wasOk());
    CHECK (again.parts().front().interpretation.tempoMap == s.tempoMap);
}

TEST ("recording 1: real playing on a keyboard, 26 bars in D major with a deliberate slow-down")
{
    Project take;
    CHECK (storage::load (juce::File (FLOW_SOURCE_DIR).getChildFile ("tests/data/recording-1.flow"), take).wasOk());
    const auto s = analyse (take.events(), {});

    CHECK (s.tempoKnown && s.tempoConfidence > 0.8);
    CHECK (s.tempoMap.barPositionOf (s.tempoMap.beatAt ({ 3'650'000'000 + 20'000'000 })).beatInBar == 1);
    CHECK (! s.keys.empty() && s.keys[0].name == "D major");

    // The player confirmed slowing down around bar 20 and nowhere else.
    const auto bpmInBar = [&] (int bar) { return s.tempoMap.bpmAt (s.tempoMap.timeAt ({ (bar - 1) * 4.0 + 2.5 })); };
    CHECK_MSG (bpmInBar (20) < 81.0, bpmInBar (20));
    for (const auto bar : { 3, 8, 13, 17, 24 }) CHECK_MSG (bpmInBar (bar) > 84.0 && bpmInBar (bar) < 90.0, bpmInBar (bar));

    // Root per beat, read from the notes; the player confirmed bar 6. A dot is a beat that can be heard in more than one way.
    const std::string roots = "DDDDDDDDGGGGGGGGDDDDBBDDGGGGDDDDDDDDGGGGDDDDDDDDDDDDGGGGAAAAGGGGDDDDGGGGAAAADDD.DDDDGGAGDDDD..GGAAAADDDD";
    int right = 0, judged = 0;

    for (std::size_t b = 0; b < roots.size(); ++b)
    {
        std::string label;
        for (const auto& m : s.markers)
            if (m.kind == MarkerKind::chord && m.time <= s.tempoMap.timeAt ({ static_cast<double> (b) + 0.1 })) label = m.label;

        if (roots[b] == '.') continue;
        ++judged;
        right += ! label.empty() && label[0] == roots[b] && (label.size() < 2 || (label[1] != 'b' && label[1] != '#')) ? 1 : 0;
    }

    CHECK_MSG (right >= judged * 9 / 10, std::to_string (right) + " of " + std::to_string (judged));
}

TEST ("recording 1: followed live, including the slow-down")
{
    Project take;
    CHECK (storage::load (juce::File (FLOW_SOURCE_DIR).getChildFile ("tests/data/recording-1.flow"), take).wasOk());
    const auto map = analyse (take.events(), {}).tempoMap;
    std::vector<double> beats;
    for (int b = 0; b < 104; ++b) beats.push_back (map.timeAt ({ static_cast<double> (b) }).seconds());

    const auto r = live::measure (live::play (take.events(), { 4, 4 }), beats);
    CHECK_MSG (r.knownAtBeat >= 0 && r.knownAtBeat <= 8, r.knownAtBeat);
    CHECK_MSG (r.within50ms >= 0.9, r.within50ms);
}

TEST ("recording 2: a held D chord over a moving bass, faster and freer")
{
    Project take;
    CHECK (storage::load (juce::File (FLOW_SOURCE_DIR).getChildFile ("tests/data/recording-2.flow"), take).wasOk());
    const auto s = analyse (take.events(), {});
    CHECK (s.tempoKnown && ! s.keys.empty() && s.keys[0].name == "D major");

    const auto chordAt = [&] (double seconds)
    {
        std::string label;
        for (const auto& m : s.markers)
            if (m.kind == MarkerKind::chord && m.time.seconds() <= seconds) label = m.label;
        return label;
    };

    // Read from the notes: bass on C, F#, C# and C again.
    CHECK_MSG (chordAt (58.0) == "D/C", chordAt (58.0));
    CHECK_MSG (chordAt (60.0) == "D/F#", chordAt (60.0));
    CHECK_MSG (chordAt (110.0) == "D/C#", chordAt (110.0));
    CHECK_MSG (chordAt (119.5) == "D/C", chordAt (119.5));

    int unknown = 0, total = 0;
    for (double t = 5.0; t < 138.0; t += 0.5, ++total) unknown += chordAt (t).empty() ? 1 : 0;
    CHECK_MSG (unknown * 100 <= total * 7, unknown);

    std::vector<double> beats;
    for (const auto& t : s.tempoMap.beatTimes()) beats.push_back (t.seconds());
    const auto r = live::measure (live::play (take.events(), { 4, 4 }), beats);
    CHECK_MSG (r.knownAtBeat >= 0 && r.knownAtBeat <= 8, r.knownAtBeat);
    CHECK_MSG (r.within50ms >= 0.85, r.within50ms);          // includes nine seconds of a held chord without a pulse
}

TEST ("recording 4: three parts started with a pad, the last one mostly in halftime")
{
    Project take;
    CHECK (storage::load (juce::File (FLOW_SOURCE_DIR).getChildFile ("tests/data/recording-4.flow"), take).wasOk());
    CHECK (take.parts().size() == 3);

    // The player kept one tempo and only breathed; the first version saw 134 fall to 99 BPM.
    for (const auto& part : analyseParts (take.notes(), take.parts()))
    {
        CHECK (part.interpretation.tempoKnown);
        for (const auto& e : part.interpretation.tempoMap.tempoEvents()) CHECK_MSG (e.bpm > 120.0 && e.bpm < 148.0, e.bpm);
    }

    std::vector<double> beats;
    const auto whole = analyse (take.events(), {});
    CHECK (whole.tempoKnown);
    for (const auto& t : whole.tempoMap.beatTimes()) beats.push_back (t.seconds());
    const auto r = live::measure (live::play (take.events(), { 4, 4 }), beats);
    CHECK_MSG (r.within50ms >= 0.95, r.within50ms);
}

TEST ("recording 5: quarters, halves and whole notes at one tempo around 152 BPM")
{
    Project take;
    CHECK (storage::load (juce::File (FLOW_SOURCE_DIR).getChildFile ("tests/data/recording-5.flow"), take).wasOk());

    // An earlier version called the first part 76 BPM and saw the last one fall to 108.
    for (const auto& part : analyseParts (take.notes(), take.parts()))
        for (const auto& e : part.interpretation.tempoMap.tempoEvents()) CHECK_MSG (e.bpm > 140.0 && e.bpm < 165.0, e.bpm);

    for (const auto& s : live::play (take.events(), { 4, 4 }))
        if (s.tempoKnown) CHECK_MSG (s.bpm > 135.0 && s.bpm < 170.0, std::to_string (s.now.seconds()) + ": " + std::to_string (s.bpm));
}

TEST ("recordings: a take that starts right at its first note is followed as well")
{
    for (const auto* name : { "recording-1.flow", "recording-2.flow", "recording-3.flow" })
    {
        Project take;
        CHECK (storage::load (juce::File (FLOW_SOURCE_DIR).getChildFile ("tests/data").getChildFile (name), take).wasOk());

        MidiRecorder recorder;
        std::vector<MidiEvent> events;
        recorder.startAtFirstNote();
        for (const auto& e : take.events()) recorder.push (e.time.ns, e.bytes.data(), e.size);
        recorder.drain (events);

        const auto s = analyse (events, {});
        CHECK_MSG (s.tempoKnown, name);
        std::vector<double> beats;
        for (const auto& t : s.tempoMap.beatTimes()) beats.push_back (t.seconds());
        const auto r = live::measure (live::play (events, { 4, 4 }), beats);
        CHECK_MSG (r.knownAtBeat >= 0 && r.knownAtBeat <= 8, r.knownAtBeat);
        CHECK_MSG (r.within50ms >= 0.8, r.within50ms);            // the third slows down freely halfway

        const juce::TemporaryFile file (".flow");
        Project loaded;
        CHECK (storage::save (Project (events, s), file.getFile()).wasOk() && storage::load (file.getFile(), loaded).wasOk());
        CHECK (loaded.parts().front().interpretation.tempoMap.beatTimes() == s.tempoMap.beatTimes());
    }
}

TEST ("recordings: the live tempo is calm, and what is drawn stays as it is")
{
    for (const auto* name : { "recording-1.flow", "recording-2.flow", "recording-3.flow", "recording-4.flow", "recording-5.flow" })
    {
        Project take;
        CHECK (storage::load (juce::File (FLOW_SOURCE_DIR).getChildFile ("tests/data").getChildFile (name), take).wasOk());

        const auto states = live::play (take.events(), { 4, 4 });
        double sum = 0.0, most = 0.0;
        int seconds = 0;

        for (std::size_t i = 10; i < states.size(); i += 10)
        {
            if (! states[i - 10].tempoKnown) continue;
            const auto change = std::abs (states[i].bpm - states[i - 10].bpm);
            sum += change;
            most = std::max (most, change);
            ++seconds;

            const auto& before = states[i - 10].tempoLine;
            const auto& after = states[i].tempoLine;
            CHECK (after.size() >= before.size() && (before.empty() || after[before.size() - 1].bpm == before.back().bpm));
        }

        // An earlier version moved by 1.2 to 3.3 BPM every second, and by more than 10 at times.
        CHECK_MSG (sum / seconds < 0.7, std::string (name) + ": " + std::to_string (sum / seconds));
        CHECK_MSG (most < 5.0, std::string (name) + ": " + std::to_string (most));
    }
}

TEST ("language: every interface text has a Dutch translation")
{
    const juce::File root (FLOW_SOURCE_DIR);
    const juce::LocalisedStrings dutch (root.getChildFile ("assets/nl.txt").loadFileAsString(), false);
    const std::regex call ("\\b(?:tr|TRANS) \\(\"([^\"]+)\"\\)");
    const std::regex laneName ("Lane::\\w+, \"([^\"]+)\"");
    int found = 0;

    for (const auto* folder : { "app", "storage" })
        for (const auto& file : root.getChildFile (folder).findChildFiles (juce::File::findFiles, false, "*.cpp"))
        {
            const auto source = file.loadFileAsString().toStdString();
            for (const auto& pattern : { call, laneName })
                for (std::sregex_iterator i (source.begin(), source.end(), pattern), end; i != end; ++i, ++found)
                    CHECK_MSG (dutch.getMappings().containsKey (juce::String::fromUTF8 ((*i)[1].str().c_str())), (*i)[1].str());
        }

    CHECK (found > 60);
}
