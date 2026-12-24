#include "MainComponent.h"

#include "ProjectFile.h"
#include "SoundPanel.h"
#include <BinaryData.h>
#include "flow/MidiFileExport.h"

using namespace flow;

namespace
{
    juce::String keyName (const std::string& name)
    {
        const juce::String full (name);
        return full.upToFirstOccurrenceOf (" ", false, false) + " " + (full.endsWith ("major") ? tr ("major") : tr ("minor"));
    }

    /** Meter as a combo box id: 4/4 is 44, 6/8 is 68. */
    int idOf (Meter m)      { return m.numerator * 10 + m.denominator; }
    Meter meterFrom (int id) { return id > 0 ? Meter { id / 10, id % 10 } : Meter {}; }

    juce::String clockText (double seconds)
    {
        return juce::String (static_cast<int> (seconds) / 60).paddedLeft ('0', 2) + ":" + juce::String (std::fmod (seconds, 60.0), 1).paddedLeft ('0', 4);
    }

    juce::String percent (double v) { return juce::String (juce::roundToInt (v * 100.0)) + "%"; }

    juce::String keyGuess (const std::vector<KeyHypothesis>& keys)
    {
        return keys.empty() ? tr ("Unknown") : keyName (keys.front().name) + "? " + percent (keys.front().confidence);
    }
}

MainComponent::MainComponent()
{
    logo = juce::Drawable::createFromImageData (BinaryData::logomark_svg, BinaryData::logomark_svgSize);

    // The timeline first: lane controls lie on top of its left margin.
    for (auto* c : std::initializer_list<juce::Component*> { &timeline, &newButton, &openButton, &saveButton, &exportButton, &languageButton, &recordButton, &halfButton,
                                                             &doubleButton, &automaticButton, &partButton, &monitorButton, &clickButton, &playButton, &loopButton, &rewindButton, &soundButton, &undoButton, &redoButton, &zoomOutButton, &zoomInButton, &zoomAllButton,
                                                             &deviceBox, &meterBox, &keyBox, &timeLabel, &bpmLabel, &tempoLabel, &statusLabel, &pedalLabel })
        addAndMakeVisible (c);

    addChildComponent (readout);
    addChildComponent (layerPanel);
    addChildComponent (padSetup);

    for (auto* b : std::initializer_list<juce::Button*> { &newButton, &openButton, &saveButton, &exportButton, &languageButton, &recordButton, &halfButton, &doubleButton,
                                                          &automaticButton, &partButton, &monitorButton, &clickButton, &playButton, &loopButton, &rewindButton, &soundButton, &undoButton, &redoButton, &zoomOutButton, &zoomInButton, &zoomAllButton })
        b->setWantsKeyboardFocus (false);

    for (auto* b : std::initializer_list<juce::Button*> { &exportButton, &halfButton, &doubleButton, &automaticButton, &partButton })
        b->setColour (juce::TextButton::buttonColourId, theme::raised);

    timeLabel.setFont (theme::text (26.0f));
    bpmLabel.setFont (theme::strong (36.0f));
    tempoLabel.setFont (theme::text (13.0f));
    tempoLabel.setJustificationType (juce::Justification::topLeft);
    tempoLabel.setMinimumHorizontalScale (1.0f);
    statusLabel.setFont (theme::text (13.0f));
    pedalLabel.setFont (theme::text (13.0f));
    pedalLabel.setBorderSize ({ 0, 0, 0, 0 });
    tempoLabel.setColour (juce::Label::textColourId, theme::mist);
    statusLabel.setColour (juce::Label::textColourId, theme::mist);
    for (auto* l : { &bpmLabel, &tempoLabel }) l->setBorderSize ({ 0, 0, 0, 0 });

    languageButton.onClick = [this]
    {
        language::select (language::active() == language::Id::dutch ? language::Id::english : language::Id::dutch);
        showTexts();
    };
    newButton.onClick = [this] { newProject(); };
    openButton.onClick = [this] { chooseAndOpen(); };
    saveButton.onClick = [this] { saveProject(); };
    exportButton.onClick = [this] { exportMidi(); };
    recordButton.onClick = [this] { toggleRecording(); };
    halfButton.onClick = [this] { editTempo (tempo_edit::halveTempo (shown().tempoMap)); };
    doubleButton.onClick = [this] { editTempo (tempo_edit::doubleTempo (shown().tempoMap)); };
    automaticButton.onClick = [this] { useAutomaticTempo(); };
    partButton.onClick = [this]
    {
        if (transport == Transport::recording) startPart (MidiInputController::nowNs());
        else if (transport == Transport::stopped) padSetup.open();
    };
    monitorButton.onClick = [this] { toggleMonitor(); };
    playButton.onClick = [this] { togglePlayback(); };
    loopButton.onClick = [this] { toggleLoop(); };
    rewindButton.onClick = [this] { rewind(); };
    layerPanel.sounds = [this]
    {
        std::vector<std::pair<juce::String, juce::String>> all { { {}, tr ("Same as layer 1") } };
        for (const auto& s : audio.sounds()) all.emplace_back (s.id, s.name);
        return all;
    };
    layerPanel.nameOf = [this] (const LayerSound& s) { return audio.nameOf (s); };
    layerPanel.onNextSound = [this] (LayerSound s) { nextSound = std::move (s); refresh(); };
    layerPanel.canEditSound = [this] (std::size_t layer)
    {
        const auto& part = project.parts()[std::min (timeline.selectedPart(), project.parts().size() - 1)];
        return layer < part.layers.size() && audio.hasEditor (voiceFor (part, layer));
    };
    layerPanel.onEditSound = [this] (std::size_t layer)
    {
        const auto index = std::min (timeline.selectedPart(), project.parts().size() - 1);
        const auto& part = project.parts()[index];
        if (layer >= part.layers.size()) return;

        // The layers may have changed while the window was open, so this one is looked up by its recording.
        audio.showEditor (voiceFor (part, layer), [this, events = part.layers[layer].events] (LayerSound sound)
        {
            auto parts = project.parts();
            for (auto& p : parts)
                for (auto& l : p.layers)
                    if (l.events == events) l.sound = sound;

            // Also while a layer is being recorded: that is added to whatever the parts are by then.
            if (parts == project.parts()) return;
            project.edit (std::move (parts));
            hasUnsavedChanges = true;
            refresh();
        });
    };
    audio.onLayerProblem = [this] (const juce::String& problem) { showError (tr ("Sound"), problem); };
    layerPanel.onEdit = [this] (Parts parts) { applyEdit (std::move (parts), false); };
    soundButton.onClick = [this] { openSoundPanel(); };
    clickButton.setClickingTogglesState (true);
    clickButton.setToggleState (audio.clickIsOn(), juce::dontSendNotification);
    clickButton.onClick = [this] { audio.setClickOn (clickButton.getToggleState()); };
    timeline.onSeek = [this] (PerformanceTime t) { seek (t); };
    padSetup.onClose = [this] { showPadButton(); grabKeyboardFocus(); };
    undoButton.onClick = [this] { stepHistory (false); };
    redoButton.onClick = [this] { stepHistory (true); };
    zoomOutButton.onClick = [this] { timeline.zoom (1.0 / 1.4); };
    zoomInButton.onClick = [this] { timeline.zoom (1.4); };
    zoomAllButton.onClick = [this] { timeline.showAll(); };

    for (const auto m : { Meter { 2, 4 }, Meter { 3, 4 }, Meter { 4, 4 }, Meter { 5, 4 }, Meter { 6, 4 }, Meter { 7, 4 }, Meter { 6, 8 } })
        meterBox.addItem (juce::String (m.numerator) + "/" + juce::String (m.denominator), idOf (m));
    meterBox.onChange = [this] { setMeter (meterFrom (meterBox.getSelectedId())); };
    keyBox.onChange = [this] { setKey (keyBox.getSelectedId()); };
    deviceBox.onChange = [this]
    {
        const auto index = deviceBox.getSelectedItemIndex();
        const auto devices = midi.devices();

        if (juce::isPositiveAndBelow (index, devices.size()) && ! midi.open (devices[index].identifier))
            showError (tr ("MIDI input"), tr ("Cannot open this input:") + " " + devices[index].name);

        padSetup.useSavedPad();
        showPadButton();
        introducePad();
    };

    midi.onDevicesChanged = [this] { refreshDevices(); };
    timeline.onEdit = [this] (Parts parts, bool tempoChanged) { applyEdit (std::move (parts), tempoChanged); };
    timeline.onSelect = [this] { refresh(); };

    setWantsKeyboardFocus (true);
    setSize (1240, 760);
    refreshDevices();
    showTexts();
    introducePad();
    startTimerHz (30);
}

MainComponent::~MainComponent()
{
    stopTimer();
    analysisThread.removeAllJobs (true, 10000);
}

//==============================================================================
void MainComponent::toggleRecording()
{
    if (transport == Transport::recording)
    {
        // A message may still be on its way from the MIDI thread; the timer finishes the take.
        recorder.stop();
        transport = Transport::finishing;
        return;
    }

    if (transport == Transport::layering)
    {
        recorder.stop();
        layerEnd = { MidiInputController::nowNs() - recorder.startedAt().value_or (0) };
        transport = Transport::finishingLayer;
        return;
    }

    if (transport != Transport::stopped)
        return;

    if (midi.currentIdentifier().isEmpty())
        return showError (tr ("No MIDI input"), tr ("Connect a MIDI keyboard or choose an input."));

    padSetup.close();
    if (loopOn && ! project.events().empty()) return startLayer();
    stopPlayback();

    // Every take is a new project, so an earlier recording is never overwritten.
    leaveProject ([this]
    {
        ++analysisRequest;
        analysing = false;
        project = {};
        currentFile = juce::File();
        hasUnsavedChanges = false;
        take.clear();
        take.reserve (100'000);
        tracker = std::make_shared<LiveTracker> (meterFrom (meterBox.getSelectedId()));
        eventsFollowed = 0;
        following = false;
        live = {};
        liveParts = {};
        partsPlayed = 1;
        bpmShown = 0.0;
        midi.takePress();
        readout.setState (live, {}, live.interpretation.tempoMap);
        playFrom = {};
        loopOn = false;
        timeline.setCursor ({}, false);
        recorder.startAtFirstNote();
        transport = Transport::recording;
        refresh();
    });
}

void MainComponent::finishRecording()
{
    recorder.drain (take);
    takeCounters = recorder.counters();
    transport = Transport::stopped;

    tracker.reset();
    audio.forgetBeats();

    // What was followed live stays on screen until the more precise analysis replaces it.
    auto parts = liveParts.finish (live, extractNotes (take));
    if (! live.tempoKnown)
        for (auto& part : parts) part.interpretation.tempoMap = TempoMap::constant (120.0, part.start, meterFrom (meterBox.getSelectedId()));
    project = Project (std::move (take), std::move (parts));
    take = {};
    hasUnsavedChanges = ! project.events().empty();

    if (hasUnsavedChanges)
        startAnalysis();

    refresh();
    timeline.showAll();
}

void MainComponent::timerCallback()
{
    ++ticks;

    if (transport == Transport::finishing)
        finishRecording();

    if (transport == Transport::recording)
    {
        const auto wasWaiting = isWaitingForFirstNote();
        recorder.drain (take);

        if (const auto start = recorder.startedAt())
        {
            if (wasWaiting) refresh();
            const auto seconds = static_cast<double> (std::max<std::int64_t> (0, MidiInputController::nowNs() - *start)) * 1.0e-9;
            timeLabel.setText (clockText (seconds), juce::dontSendNotification);
            followPerformance (seconds);
        }
    }

    if (transport == Transport::layering && ! audio.isPlaying()) toggleRecording();     // the output went away
    if (isLayering()) followLayer();
    showPlayback();

    if (! padSetup.isVisible())
        if (const auto press = midi.takePress())
        {
            partButtonLit = 8;
            startPart (press->clockNs);
        }

    if (partButtonLit > 0) --partButtonLit;
    partButton.setToggleState (partButtonLit > 0, juce::dontSendNotification);

    if (pedalShown != midi.pedal()) showPedal();

    const auto activity = midi.activity();
    energy = std::min (1.0f, energy * 0.92f + 0.22f * static_cast<float> (std::min<juce::uint32> (3, activity - lastActivity)));

    if (transport == Transport::recording || isLayering())
    {
        recordButton.setEnergy (energy);
    }

    const auto hold = activity != lastActivity ? 4 : std::max (0, activityHold - 1);
    if ((hold > 0) != (activityHold > 0)) repaint (activityLight.expanded (2));
    lastActivity = activity;
    activityHold = hold;
}

void MainComponent::followPerformance (double seconds)
{
    const auto now = PerformanceTime::fromSeconds (seconds);
    timeline.setPlayhead (seconds, energy);
    readout.setTime (now, liveParts.nextStart (live, now));

    if (ticks % 3 == 0)
        showParts (now);

    if (following)
        return;

    // The tracker runs slightly behind, so that events still under way are not too late for it.
    following = true;
    std::vector<MidiEvent> fresh (take.begin() + static_cast<std::ptrdiff_t> (eventsFollowed), take.end());
    eventsFollowed = take.size();

    const auto parts = liveParts.parts (live, now).size();
    const auto isNewPart = std::exchange (partsPlayed, parts) < parts;

    analysisThread.addJob ([safe = juce::Component::SafePointer (this), t = tracker, fresh = std::move (fresh), until = PerformanceTime { now.ns - 40'000'000 }, isNewPart]
    {
        if (isNewPart) t->allowNewTempo();
        for (const auto& e : fresh) t->add (e);

        juce::MessageManager::callAsync ([safe, t, state = t->advance (until)]
        {
            // Another take may have started in the meantime.
            if (safe == nullptr || safe->tracker != t) return;
            safe->following = false;
            if (state.now > safe->live.now) safe->showLive (state);
        });
    });
}

void MainComponent::showParts (PerformanceTime now)
{
    const auto parts = liveParts.parts (live, now);
    const auto name = partName (parts, parts.size() - 1);
    readout.setState (live, name, parts.back().interpretation.tempoMap);
    timeline.showLive (extractNotes (take, now), parts, live, liveParts.nextStart (live, now));
}

/** A tap of the pad, the button or the return key. Only means something while playing. */
void MainComponent::startPart (std::int64_t clockNs)
{
    const auto start = recorder.startedAt();
    if (transport != Transport::recording || ! start) return;

    const PerformanceTime tapped { std::max<std::int64_t> (0, clockNs - *start) };
    if (liveParts.request (live, tapped)) showParts ({ std::max<std::int64_t> (tapped.ns, MidiInputController::nowNs() - *start) });
}

void MainComponent::showPadButton()
{
    partButton.setButtonText (transport == Transport::recording ? tr ("New part") : midi.partPad() ? tr ("Change pad") : tr ("Set up pad"));
    partButton.setTooltip (transport == Transport::recording ? tr ("Start a new part on the next bar (return)") : tr ("The pad that starts a new part while you play"));
}

/** Dim until the pedal has been seen, so that a pedal that is not connected can be noticed before playing. */
void MainComponent::showPedal()
{
    using Pedal = MidiInputController::Pedal;
    pedalShown = midi.pedal();
    pedalLabel.setText (tr ("Pedal"), juce::dontSendNotification);
    pedalLabel.setColour (juce::Label::textColourId, pedalShown == Pedal::down ? theme::steady : pedalShown == Pedal::up ? theme::foam : theme::line.brighter (0.2f));
    pedalLabel.setTooltip (pedalShown == Pedal::neverSeen ? tr ("Nothing received from the pedal yet. Press it to test.") : tr ("The pedal works and is recorded"));
}

void MainComponent::toggleMonitor()
{
    if (monitor != nullptr) monitor.reset();
    else monitor = openMidiMonitor (*this, [safe = juce::Component::SafePointer (this)] { if (safe != nullptr) safe->toggleMonitor(); });

    monitorButton.setToggleState (monitor != nullptr, juce::dontSendNotification);
}

/** Once for every new keyboard, and never on top of work. */
void MainComponent::introducePad()
{
    if (transport == Transport::stopped && project.events().empty() && ! padSetup.isVisible() && padSetup.shouldIntroduce())
        padSetup.open();
}

void MainComponent::showLive (const LiveState& state)
{
    if (state.interpretation.keys != live.interpretation.keys)
    {
        // The box only shows a changed text after selecting the item again.
        keyBox.changeItemText (1, keyGuess (state.interpretation.keys));
        keyBox.setSelectedId (0, juce::dontSendNotification);
        keyBox.setSelectedId (1, juce::dontSendNotification);
    }

    live = state;

    if (live.tempoKnown)
    {
        if (const auto start = recorder.startedAt())
        {
            const auto map = liveParts.parts (live, live.nextBeat).back().interpretation.tempoMap;
            const auto position = map.barPositionOf ({ std::round (map.beatAt (live.nextBeat).beats) });
            audio.expectBeat ({ *start + live.nextBeat.ns, static_cast<std::int64_t> (60.0e9 / live.bpm), position.beatInBar, map.meter().beatsPerBar() });
        }

        const auto unit = live.interpretation.tempoMap.meter().isCompound() ? tr ("BPM per dotted quarter note") : tr ("BPM now");
        // Whole numbers, and only when it really moved: a figure that flickers cannot be read while playing.
        if (std::abs (live.bpm - bpmShown) > 0.7) bpmShown = std::round (live.bpm);
        bpmLabel.setText (juce::String (juce::roundToInt (bpmShown)), juce::dontSendNotification);
        tempoLabel.setText (unit + ", " + percent (live.confidence) + " " + tr ("sure"), juce::dontSendNotification);
    }
}

//==============================================================================
std::optional<Loop> MainComponent::currentLoop() const
{
    if (isLayering()) return layerLoop;
    return loopOn ? loopOf (project.notes(), project.parts(), std::min (timeline.selectedPart(), project.parts().size() - 1)) : std::nullopt;
}

Playback MainComponent::currentPlayback() const
{
    if (const auto loop = currentLoop())
        return playbackOfLoop (project.events(), project.parts(), isLayering() ? layerPart : std::min (timeline.selectedPart(), project.parts().size() - 1), *loop);

    return playbackOfTake (project.events(), project.parts());
}

void MainComponent::toggleLoop()
{
    if (transport != Transport::stopped) return;
    loopOn = ! loopOn && shown().tempoKnown;
    refresh();
}

/** Records on top of the loop. The loop begins if it was not playing yet, and simply goes on otherwise. */
void MainComponent::startLayer()
{
    const auto loop = currentLoop();
    if (! loop) return showError (tr ("No loop"), tr ("This part has no tempo yet, so it cannot repeat."));

    layerLoop = *loop;
    layerPart = std::min (timeline.selectedPart(), project.parts().size() - 1);
    if (! audio.isPlaying()) togglePlayback();
    if (! audio.isPlaying()) return;

    take.clear();
    take.reserve (20'000);
    layerSoFar.reset();
    recorder.start (MidiInputController::nowNs());
    transport = Transport::layering;
    refresh();
}

void MainComponent::followLayer()
{
    recorder.drain (take);
    if (transport == Transport::finishingLayer) return finishLayer();
    if (ticks % 3 != 0 || take.empty()) return;

    // Keys that are still down grow along, and the layer is in the list from its first note.
    const auto began = audio.loopBeganNs() - recorder.startedAt().value_or (0);
    const auto layer = makeLayer (take, began, layerLoop);
    if (! layer) return;
    timeline.showNewLayer (notesOf (*layer));
    layerPanel.show (withLayer (project.parts(), layerPart, *layer), layerPart);

    // What was played is repeated from the next pass on. Its place in this pass has gone by already.
    auto ended = makeLayerSoFar (take, began, layerLoop);
    if (! ended || (layerSoFar && ended->events->size() == layerSoFar->events->size())) return;
    layerSoFar = std::move (ended);
    layerSoFar->sound = nextSound;
    audio.extend (playbackOfLoop (project.events(), withLayer (project.parts(), layerPart, *layerSoFar), layerPart, layerLoop));
}

void MainComponent::finishLayer()
{
    releaseAll (take, layerEnd);
    auto layer = makeLayer (take, audio.loopBeganNs() - recorder.startedAt().value_or (0), layerLoop);
    takeCounters = recorder.counters();
    take = {};
    transport = Transport::stopped;
    timeline.showNewLayer ({});

    layerSoFar.reset();
    if (! layer) return refresh();

    layer->sound = std::exchange (nextSound, {});
    auto parts = withLayer (project.parts(), layerPart, std::move (*layer));
    if (audio.isPlaying()) audio.extend (playbackOfLoop (project.events(), parts, layerPart, layerLoop));
    applyEdit (std::move (parts), false);
}

void MainComponent::togglePlayback()
{
    if (transport == Transport::layering) toggleRecording();
    if (audio.isPlaying()) return stopPlayback();
    if (transport != Transport::stopped || project.events().empty()) return;

    if (! audio.isRunning())
        return showError (tr ("No audio output"), tr ("Choose an output under Sound."));

    // From the end there is nothing to hear, so start again.
    auto playback = currentPlayback();
    if (! playback.loops && playFrom >= playback.end) playFrom = {};
    audio.start (std::move (playback), playFrom);
    showPlayback();
}

void MainComponent::stopPlayback()
{
    audio.stop();
    showPlayback();
}

void MainComponent::seek (PerformanceTime time)
{
    if (transport != Transport::stopped) return;
    playFrom = time;
    timeline.setCursor (time, false);

    if (audio.isPlaying())
    {
        audio.start (currentPlayback(), playFrom);
    }
}

/** To the beginning of the take, or of the loop when one is on. Goes on playing if it was. */
void MainComponent::rewind()
{
    if (transport != Transport::stopped || project.events().empty()) return;
    const auto loop = currentLoop();
    const PerformanceTime start { loop ? std::max<std::int64_t> (0, loop->start.ns) : 0 };
    seek (start);
    timeline.setCursor (start, audio.isPlaying(), true);
}

/** Follows the engine, which also stops by itself at the end of the take. */
void MainComponent::showPlayback()
{
    const auto isPlaying = audio.isPlaying();

    if (isPlaying)
    {
        timeline.setCursor (audio.position(), true);
        timeLabel.setText (clockText (audio.position().seconds()), juce::dontSendNotification);
    }

    if (isPlaying == playbackShown) return;
    playbackShown = isPlaying;
    playButton.setIcon (isPlaying ? "stop.svg" : "play.svg");
    playButton.setTooltip (isPlaying ? tr ("Stop playback (P)") : tr ("Play the take with the click (P)"));

    if (! isPlaying && transport == Transport::stopped)
    {
        timeline.setCursor (playFrom, false);
        refresh();
    }
}

void MainComponent::openSoundPanel()
{
    juce::CallOutBox::launchAsynchronously (std::make_unique<SoundPanel> (audio), soundButton.getScreenBounds(), nullptr);
}

//==============================================================================
void MainComponent::editShown (Interpretation next, bool tempoChanged)
{
    auto parts = project.parts();
    parts[std::min (timeline.selectedPart(), parts.size() - 1)].interpretation = std::move (next);
    applyEdit (std::move (parts), tempoChanged);
}

void MainComponent::applyEdit (Parts next, bool tempoChanged)
{
    if (transport != Transport::stopped)
        return;

    project.edit (std::move (next));
    hasUnsavedChanges = true;

    if (tempoChanged || analysing)
        startAnalysis();

    refresh();
}

void MainComponent::editTempo (std::optional<TempoMap> map)
{
    if (! map || project.events().empty())
        return refresh();

    auto next = shown();
    next.tempoMap = std::move (*map);
    next.tempoIsUserEdited = true;
    next.beatConfidence.clear();
    editShown (std::move (next), true);
}

void MainComponent::setMeter (Meter meter)
{
    if (project.events().empty() || meter == shown().tempoMap.meter())
        return;

    // Choosing a meter does not correct any beat, so an automatic tempo map stays automatic.
    if (auto map = tempo_edit::withMeter (shown().tempoMap, meter))
    {
        auto next = shown();
        next.tempoMap = std::move (*map);
        editShown (std::move (next), true);
    }
}

void MainComponent::setKey (int comboId)
{
    auto next = shown();
    next.userKey = comboId > 1 ? allKeyNames()[static_cast<std::size_t> (comboId - 2)] : std::string();

    if (next.userKey != shown().userKey)
        editShown (std::move (next), false);
}

void MainComponent::useAutomaticTempo()
{
    auto next = shown();
    next.tempoIsUserEdited = false;
    editShown (std::move (next), true);
}

void MainComponent::stepHistory (bool forward)
{
    if (transport == Transport::stopped && (forward ? project.redo() : project.undo()))
    {
        hasUnsavedChanges = true;
        if (analysing) startAnalysis();
        refresh();
    }
}

void MainComponent::startAnalysis()
{
    analysing = true;

    analysisThread.addJob ([safe = juce::Component::SafePointer (this), request = ++analysisRequest,
                            notes = project.notes(), current = project.parts()]
    {
        auto result = analyseParts (notes, current);

        juce::MessageManager::callAsync ([safe, request, result = std::move (result)]() mutable
        {
            if (safe == nullptr || safe->analysisRequest != request)
                return;

            safe->analysing = false;
            safe->project.replaceParts (std::move (result));
            safe->refresh();
        });
    });
}

//==============================================================================
void MainComponent::leaveProject (std::function<void()> next)
{
    audio.commitEditor();
    if (transport != Transport::stopped)
        return showError (tr ("Recording in progress"), tr ("Stop the recording first."));

    if (! hasUnsavedChanges)
        return next();

    const auto options = juce::MessageBoxOptions()
                             .withIconType (juce::MessageBoxIconType::QuestionIcon)
                             .withTitle (tr ("Save changes?"))
                             .withMessage (tr ("This project has unsaved changes."))
                             .withButton (juce::MessageBoxButtonOptions (tr ("Save"), 1).withPreferredAction())
                             .withButton (juce::MessageBoxButtonOptions (tr ("Don't Save"), 2).withRole (juce::MessageBoxButtonRole::destroy))
                             .withButton (juce::MessageBoxButtonOptions (tr ("Cancel"), 0).withRole (juce::MessageBoxButtonRole::cancel))
                             .withAssociatedComponent (this);

    juce::AlertWindow::showAsync (options, [safe = juce::Component::SafePointer (this), next = std::move (next)] (int choice)
    {
        if (safe == nullptr) return;
        if (choice == 1) safe->saveProject (next);
        if (choice == 2) next();
    });
}

void MainComponent::newProject()
{
    leaveProject ([this]
    {
        stopPlayback();
        playFrom = {};
        loopOn = false;
        timeline.setCursor ({}, false);
        ++analysisRequest;
        analysing = false;
        project = {};
        takeCounters = {};
        currentFile = juce::File();
        hasUnsavedChanges = false;
        refresh();
    });
}

void MainComponent::chooseAndOpen()
{
    leaveProject ([this]
    {
        chooser = std::make_unique<juce::FileChooser> (tr ("Open project"), currentFile, "*.flow");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const auto& c)
        {
            if (c.getResult() != juce::File()) openFile (c.getResult());
        });
    });
}

void MainComponent::openFile (const juce::File& file)
{
    if (transport != Transport::stopped)
        return showError (tr ("Recording in progress"), tr ("Stop the recording first."));

    stopPlayback();

    if (const auto r = storage::load (file, project); r.failed())
        return showError (tr ("Cannot open project"), file.getFileName() + ": " + r.getErrorMessage() + ".\n" + tr ("The file was not changed."));

    playFrom = {};
    loopOn = false;
    timeline.setCursor ({}, false);
    ++analysisRequest;
    analysing = false;
    takeCounters = {};
    currentFile = file;
    hasUnsavedChanges = false;
    refresh();
    timeline.showAll();
}

void MainComponent::saveProject (std::function<void()> afterwards)
{
    audio.commitEditor();
    if (transport != Transport::stopped)
        return;

    if (currentFile != juce::File())
        return saveTo (currentFile, afterwards);

    chooser = std::make_unique<juce::FileChooser> (tr ("Save project"), juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (tr ("Untitled") + ".flow"), "*.flow");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, afterwards = std::move (afterwards)] (const auto& c)
    {
        if (c.getResult() != juce::File()) saveTo (c.getResult().withFileExtension ("flow"), afterwards);
    });
}

void MainComponent::saveTo (const juce::File& file, const std::function<void()>& afterwards)
{
    if (const auto r = storage::save (project, file); r.failed())
        return showError (tr ("Cannot save project"), r.getErrorMessage());

    currentFile = file;
    hasUnsavedChanges = false;
    refresh();
    if (afterwards) afterwards();
}

void MainComponent::exportMidi()
{
    if (project.events().empty() || analysing)
        return;

    const auto name = currentFile != juce::File() ? currentFile.withFileExtension ("mid")
                                                  : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("FlowLive.mid");
    chooser = std::make_unique<juce::FileChooser> (tr ("Export MIDI"), name, "*.mid");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [this] (const auto& c)
    {
        if (c.getResult() == juce::File()) return;
        const auto file = c.getResult().withFileExtension ("mid");
        const auto bytes = exportMidiFile (project.events(), project.parts());

        if (file.replaceWithData (bytes.data(), bytes.size()))
            statusLabel.setText (tr ("Exported to") + " " + file.getFullPathName(), juce::dontSendNotification);
        else
            showError (tr ("Cannot export"), tr ("Cannot write to") + " " + file.getFullPathName());
    });
}

void MainComponent::showError (const juce::String& title, const juce::String& message)
{
    juce::AlertWindow::showAsync (juce::MessageBoxOptions::makeOptionsOk (juce::MessageBoxIconType::WarningIcon, title, message, "OK", this), nullptr);
}

//==============================================================================
void MainComponent::showTexts()
{
    newButton.setButtonText (tr ("New"));
    openButton.setButtonText (tr ("Open…"));
    saveButton.setButtonText (tr ("Save"));
    exportButton.setButtonText (tr ("Export MIDI…"));
    automaticButton.setButtonText (tr ("Auto"));
    soundButton.setButtonText (tr ("Sound"));
    soundButton.setTooltip (tr ("Choose the piano or an Audio Unit, the volume and the output"));
    clickButton.setButtonText (tr ("Click"));
    clickButton.setTooltip (tr ("Hear the beats that FlowLive follows, while playing and during playback"));
    playButton.setTooltip (tr ("Play the take with the click (P)"));
    loopButton.setTooltip (tr ("Repeat the selected part, to play layers over it (L)"));
    rewindButton.setTooltip (tr ("Back to the beginning (return)"));
    undoButton.setTooltip (tr ("Undo"));
    redoButton.setTooltip (tr ("Redo"));
    zoomOutButton.setTooltip (tr ("Zoom out"));
    zoomInButton.setTooltip (tr ("Zoom in"));
    zoomAllButton.setTooltip (tr ("Show the whole take"));

    // Shows the language you switch to, in that language.
    const auto dutch = language::active() == language::Id::dutch;
    monitorButton.setTooltip (tr ("See every MIDI message from every connected device"));
    languageButton.setButtonText (dutch ? "English" : "Nederlands");

    halfButton.setTooltip (tr ("Halve the tempo: twice as many beats were found as you played"));
    doubleButton.setTooltip (tr ("Double the tempo: half as many beats were found as you played"));
    automaticButton.setTooltip (tr ("Analyse again. Your tempo corrections are dropped, your chords and markers stay."));
    meterBox.setTooltip (tr ("Meter"));
    keyBox.setTooltip (tr ("Key"));
    deviceBox.setTooltip (tr ("MIDI input"));
    deviceBox.setTextWhenNothingSelected (tr ("No MIDI input"));
    deviceBox.setTextWhenNoChoicesAvailable (tr ("No MIDI input found"));
    refresh();
    repaint();
}

void MainComponent::refreshDevices()
{
    deviceBox.clear (juce::dontSendNotification);
    const auto devices = midi.devices();

    for (int i = 0; i < devices.size(); ++i)
    {
        deviceBox.addItem (devices[i].name, i + 1);
        if (devices[i].identifier == midi.currentIdentifier())
            deviceBox.setSelectedId (i + 1, juce::dontSendNotification);
    }

    padSetup.useSavedPad();
    showPadButton();
    if (isShowing()) introducePad();

    if (transport == Transport::recording && midi.currentIdentifier().isEmpty())
        statusLabel.setText (tr ("The MIDI input was disconnected. Recording continues and resumes capturing when it returns."), juce::dontSendNotification);
}

juce::String MainComponent::recordingWarnings() const
{
    juce::String s;
    const auto add = [&s] (std::uint64_t count, const juce::String& meaning) { if (count > 0) s << "  " << meaning << ": " << juce::String (count) << "."; };
    add (takeCounters.overflowed, tr ("WARNING, events lost"));
    add (takeCounters.unsupported, tr ("SysEx or invalid messages not recorded"));
    add (takeCounters.adjusted, tr ("Timestamps corrected"));
    return s;
}

void MainComponent::refresh()
{
    // First the timeline: it knows which part is selected.
    if (transport != Transport::recording)
        timeline.show (project.notes(), project.parts());

    // Corrections are audible at once.
    if (audio.isPlaying() && ! project.events().empty())
        audio.change (currentPlayback());
    else
        audio.prepareFor (transport == Transport::stopped ? currentPlayback() : Playback {});

    // With a loop on, the keyboard already sounds like the layer you are going to record.
    const auto isLooping = currentLoop().has_value();
    const auto& loopedPart = project.parts()[isLayering() ? layerPart : std::min (timeline.selectedPart(), project.parts().size() - 1)];
    audio.playLive (isLooping ? std::optional (nextVoice (loopedPart, nextSound)) : std::nullopt);

    timeline.setLoop (currentLoop());
    timeline.setInterceptsMouseClicks (! isLayering(), true);
    loopButton.setToggleState (loopOn, juce::dontSendNotification);
    layerPanel.setVisible (transport != Transport::recording && transport != Transport::finishing && ! project.events().empty());
    layerPanel.setEnabled (transport == Transport::stopped);
    layerPanel.show (project.parts(), timeline.selectedPart(), isLooping ? std::optional (nextSound) : std::nullopt);

    showPadButton();
    showPedal();
    const auto& s = shown();
    const auto stopped = transport == Transport::stopped;
    const auto hasTake = stopped && ! project.events().empty();
    const auto tempoEditable = hasTake && s.tempoKnown;

    recordButton.setTooltip (transport == Transport::recording || isLayering() ? tr ("Stop (space)") : isLooping ? tr ("Record a layer over the loop (space)") : tr ("Record (space)"));
    recordButton.setToggleState (transport == Transport::recording || isLayering(), juce::dontSendNotification);

    for (auto* c : std::initializer_list<juce::Component*> { &newButton, &openButton, &deviceBox }) c->setEnabled (stopped);
    for (auto* c : std::initializer_list<juce::Component*> { &saveButton, &keyBox }) c->setEnabled (hasTake);
    exportButton.setEnabled (hasTake && ! analysing);
    playButton.setEnabled (hasTake || isLayering());
    rewindButton.setEnabled (hasTake);
    loopButton.setEnabled (hasTake && (s.tempoKnown || loopOn));
    halfButton.setEnabled (tempoEditable);
    doubleButton.setEnabled (tempoEditable);
    automaticButton.setEnabled (hasTake && ! analysing);
    meterBox.setEnabled (stopped);
    undoButton.setEnabled (stopped && project.canUndo());
    redoButton.setEnabled (stopped && project.canRedo());

    if (hasTake || meterBox.getSelectedId() == 0)
        meterBox.setSelectedId (idOf (s.tempoMap.meter()), juce::dontSendNotification);

    juce::String bpm (utf8 ("–")), detail;

    if (isWaitingForFirstNote()) detail = tr ("Waiting for your first note");
    else if (transport == Transport::recording) detail = tr ("Finding your tempo");
    else if (hasTake && analysing) detail = tr ("Analysing…");
    else if (hasTake && ! s.tempoKnown) detail = tr ("Tempo unknown");
    else if (hasTake || isLayering())
    {
        const auto& map = s.tempoMap;
        const auto minutes = (map.beatTimes().back().seconds() - map.beatTimes().front().seconds()) / 60.0;
        bpm = juce::String (static_cast<double> (map.lastBeat() - map.firstBeat()) / minutes, 1);
        detail = (map.meter().isCompound() ? tr ("BPM per dotted quarter note") : tr ("BPM on average")) + ", " + (s.tempoIsUserEdited ? tr ("edited by you") : percent (s.tempoConfidence) + " " + tr ("sure"));
    }

    bpmLabel.setText (bpm, juce::dontSendNotification);
    tempoLabel.setText (detail, juce::dontSendNotification);

    keyBox.clear (juce::dontSendNotification);
    keyBox.addItem (keyGuess (s.keys), 1);
    for (std::size_t i = 0; i < allKeyNames().size(); ++i) keyBox.addItem (keyName (allKeyNames()[i]), static_cast<int> (i) + 2);
    const auto chosen = std::find (allKeyNames().begin(), allKeyNames().end(), s.userKey);
    keyBox.setSelectedId (chosen == allKeyNames().end() ? 1 : static_cast<int> (chosen - allKeyNames().begin()) + 2, juce::dontSendNotification);

    if (transport == Transport::recording)
        statusLabel.setText (isWaitingForFirstNote() ? tr ("Ready. Recording starts with your first note.") : tr ("Recording"), juce::dontSendNotification);
    else if (isLayering())
        statusLabel.setText (tr ("Recording a layer. What you play repeats from the next pass on. Space ends the layer."), juce::dontSendNotification);
    else if (isLooping)
        statusLabel.setText (tr ("Loop of %1 bars. Record with space to add a layer.").replace ("%1", juce::String (currentLoop()->bars)) + recordingWarnings(), juce::dontSendNotification);
    else if (! hasTake)
        statusLabel.setText ({}, juce::dontSendNotification);
    else
        statusLabel.setText (juce::String (static_cast<int> (project.notes().size())) + " " + tr ("notes") + "." + recordingWarnings() + "  "
                                 + tr ("Drag beats in the ruler, double-click a chord, right-click for more."), juce::dontSendNotification);

    if (isWaitingForFirstNote())
        timeLabel.setText (clockText (0.0), juce::dontSendNotification);

    if (stopped && ! audio.isPlaying())
        timeLabel.setText (hasTake ? clockText (project.events().back().time.seconds()) : clockText (0.0), juce::dontSendNotification);

    if (auto* window = findParentComponentOfClass<juce::DocumentWindow>())
        window->setName ("FlowLive" + utf8 (" – ") + (currentFile != juce::File() ? currentFile.getFileNameWithoutExtension() : juce::String (tr ("Untitled"))) + (hasUnsavedChanges ? " *" : ""));

    readout.setVisible (transport == Transport::recording);

    if (transport == Transport::recording)
    {
        timeline.showLive ({}, liveParts.parts (live, {}), live, {});
        timeline.setPlayhead (0.0, 0.0f);
    }
}

//==============================================================================
void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (theme::deep);

    if (logo != nullptr)
        logo->drawWithin (g, logoArea.toFloat(), juce::RectanglePlacement::centred, 1.0f);

    g.setColour (theme::foam);
    g.setFont (theme::strong (21.0f));
    g.drawText ("FlowLive", wordmarkArea, juce::Justification::centredLeft);

    g.setColour (activityHold > 0 ? theme::steady : theme::raised);
    g.fillEllipse (activityLight.toFloat());
}

void MainComponent::resized()
{
    auto area = getLocalBounds().reduced (16, 0);
    auto header = area.removeFromTop (76);
    auto footer = area.removeFromBottom (42);
    timeline.setBounds (area);

    const auto place = [] (juce::Rectangle<int>& row, juce::Component& c, int width, int height, bool fromRight = false)
    {
        c.setBounds ((fromRight ? row.removeFromRight (width) : row.removeFromLeft (width)).withSizeKeepingCentre (width, height));
        if (fromRight) row.removeFromRight (6); else row.removeFromLeft (6);
    };

    // Recording sits in the middle of the window, files to its left, MIDI to its right.
    recordButton.setBounds (juce::Rectangle<int> (56, 56).withCentre ({ getWidth() / 2 - 44, header.getCentreY() }));
    timeLabel.setBounds (recordButton.getRight() + 6, header.getY(), 108, header.getHeight());

    playButton.setBounds (juce::Rectangle<int> (40, 36).withCentre ({ recordButton.getX() - 26, header.getCentreY() }));

    loopButton.setBounds (playButton.getBounds().translated (-40, 0));
    rewindButton.setBounds (loopButton.getBounds().translated (-40, 0));

    auto left = header.withRight (rewindButton.getX() - 4);
    logoArea = left.removeFromLeft (38).withSizeKeepingCentre (38, 44);
    left.removeFromLeft (8);
    wordmarkArea = left.removeFromLeft (98);
    place (left, newButton, 80, 32);
    place (left, openButton, 90, 32);
    place (left, saveButton, 88, 32);

    auto right = header.withLeft (timeLabel.getRight() + 4);
    place (right, exportButton, 172, 36, true);
    right.removeFromLeft (4);
    activityLight = right.removeFromLeft (9).withSizeKeepingCentre (9, 9);
    right.removeFromLeft (9);
    place (right, deviceBox, std::min (230, right.getWidth() - 66), 32);
    pedalLabel.setBounds (right.removeFromLeft (54).withSizeKeepingCentre (54, 20));

    // Controls live in the lane they affect.
    const auto lane = [this] (TimelineView::Lane l) { return timeline.headerBounds (l).translated (timeline.getX(), timeline.getY()); };
    partButton.setBounds (lane (TimelineView::Lane::parts).removeFromRight (122).withSizeKeepingCentre (114, 26));
    padSetup.setBounds (getLocalBounds().withTop (header.getBottom()));
    auto bars = lane (TimelineView::Lane::ruler);
    meterBox.setBounds (bars.removeFromRight (84).withSizeKeepingCentre (76, 26));

    auto tempo = lane (TimelineView::Lane::tempo).reduced (14, 12);
    tempo.removeFromTop (18);
    bpmLabel.setBounds (tempo.removeFromTop (42));
    tempoLabel.setBounds (tempo.removeFromTop (34));
    auto corrections = tempo.removeFromBottom (28);
    place (corrections, halfButton, 38, 28);
    place (corrections, doubleButton, 38, 28);
    automaticButton.setBounds (corrections);

    auto chords = lane (TimelineView::Lane::chords).reduced (14, 0);
    keyBox.setBounds (chords.removeFromBottom (36).withSizeKeepingCentre (chords.getWidth(), 26));

    readout.setBounds (lane (TimelineView::Lane::notes).reduced (14, 0).withTrimmedTop (36).withHeight (160));

    layerPanel.setBounds (lane (TimelineView::Lane::notes).reduced (14, 0).withTrimmedTop (32).withTrimmedBottom (4));

    place (footer, zoomAllButton, 36, 28, true);
    place (footer, zoomInButton, 36, 28, true);
    place (footer, zoomOutButton, 36, 28, true);
    footer.removeFromRight (10);
    place (footer, redoButton, 36, 28, true);
    place (footer, undoButton, 36, 28, true);
    footer.removeFromRight (10);
    place (footer, languageButton, 126, 28, true);
    place (footer, monitorButton, 62, 28, true);
    place (footer, clickButton, 62, 28, true);
    place (footer, soundButton, 100, 28, true);
    statusLabel.setBounds (footer);
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    const auto command = [&] (int code, int extra = 0) { return key == juce::KeyPress (code, juce::ModifierKeys::commandModifier | extra, 0); };

    if (key == juce::KeyPress::spaceKey) { if (audio.isPlaying() && ! loopOn) stopPlayback(); else toggleRecording(); }
    else if (key.getTextCharacter() == 'p' && ! key.getModifiers().isAnyModifierKeyDown()) togglePlayback();
    else if (key.getTextCharacter() == 'l' && ! key.getModifiers().isAnyModifierKeyDown()) toggleLoop();
    else if (key == juce::KeyPress::returnKey && transport == Transport::recording) startPart (MidiInputController::nowNs());
    else if (key == juce::KeyPress::returnKey || key == juce::KeyPress::homeKey) rewind();
    else if (command ('n')) newProject();
    else if (command ('o')) chooseAndOpen();
    else if (command ('s')) { if (! project.events().empty()) saveProject(); }
    else if (command ('e')) exportMidi();
    else if (command ('z')) stepHistory (false);
    else if (command ('z', juce::ModifierKeys::shiftModifier)) stepHistory (true);
    else return false;

    return true;
}
