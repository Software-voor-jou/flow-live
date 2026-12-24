#pragma once

#include "AudioEngine.h"
#include "LayerPanel.h"
#include "LiveReadout.h"
#include "MidiInputController.h"
#include "MidiMonitor.h"
#include "PadSetup.h"
#include "Theme.h"
#include "TimelineView.h"
#include "flow/LiveParts.h"
#include "flow/Project.h"

class MainComponent final : public juce::Component, private juce::Timer
{
public:
    MainComponent();
    ~MainComponent() override;

    void openFile (const juce::File&);

    /** Offers to save unsaved work, then runs `next` unless the user cancels. */
    void leaveProject (std::function<void()> next);

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    enum class Transport { stopped, recording, finishing, layering, finishingLayer };

    bool isWaitingForFirstNote() const { return transport == Transport::recording && ! recorder.startedAt().has_value(); }
    void timerCallback() override;
    void toggleRecording();
    void finishRecording();
    void followPerformance (double seconds);
    void showLive (const flow::LiveState&);
    void showParts (flow::PerformanceTime now);

    /** The part whose tempo, meter and key are shown. */
    const flow::Interpretation& shown() const { return project.parts()[std::min (timeline.selectedPart(), project.parts().size() - 1)].interpretation; }
    void startPart (std::int64_t clockNs);
    void showPadButton();
    void showPedal();
    void toggleMonitor();
    void introducePad();

    /** Whether a layer is being recorded over a loop. */
    bool isLayering() const { return transport == Transport::layering || transport == Transport::finishingLayer; }
    void toggleLoop();
    void startLayer();
    void followLayer();
    void finishLayer();
    std::optional<flow::Loop> currentLoop() const;
    flow::Playback currentPlayback() const;

    void togglePlayback();
    void rewind();
    void stopPlayback();
    void showPlayback();
    void seek (flow::PerformanceTime);
    void openSoundPanel();

    void applyEdit (flow::Parts, bool tempoChanged);
    void editShown (flow::Interpretation, bool tempoChanged);
    void editTempo (std::optional<flow::TempoMap>);
    void setMeter (flow::Meter);
    void setKey (int comboId);
    void useAutomaticTempo();
    void stepHistory (bool forward);
    void startAnalysis();

    void newProject();
    void chooseAndOpen();
    void saveProject (std::function<void()> afterwards = {});
    void saveTo (const juce::File&, const std::function<void()>& afterwards);
    void exportMidi();
    void showError (const juce::String& title, const juce::String& message);

    void showTexts();
    void refreshDevices();
    void refresh();
    juce::String recordingWarnings() const;

    flow::MidiRecorder recorder;
    AudioEngine audio;
    MidiInputController midi { recorder, [this] (const juce::MidiMessage& m) { audio.play (m); } };
    flow::Project project;
    std::vector<flow::MidiEvent> take;
    Transport transport = Transport::stopped;
    flow::MidiRecorder::Counters takeCounters;

    /** Only used by jobs on the analysis thread; a new one for every take. */
    std::shared_ptr<flow::LiveTracker> tracker;
    std::size_t eventsFollowed = 0;
    bool following = false;                 ///< A job is running; the next one waits for it.
    flow::LiveState live;
    flow::LiveParts liveParts;
    std::size_t partsPlayed = 1;
    double bpmShown = 0.0;

    juce::File currentFile;
    bool hasUnsavedChanges = false;
    int ticks = 0;
    juce::uint32 lastActivity = 0;
    int activityHold = 0;
    float energy = 0.0f;                    ///< How much is being played right now, 0..1.

    std::uint64_t analysisRequest = 0;      ///< Results of older requests are ignored.
    bool analysing = false;

    RecordButton recordButton;
    IconButton newButton { "file.svg" }, openButton { "folder-open.svg" }, saveButton { "floppy-disk.svg" }, exportButton { "file-export.svg" },
               languageButton { "globe.svg" }, undoButton { "rotate-left.svg" }, redoButton { "rotate-right.svg" },
               zoomOutButton { "magnifying-glass-minus.svg" }, zoomInButton { "magnifying-glass-plus.svg" }, zoomAllButton { "expand.svg" },
               playButton { "play.svg" }, loopButton { "repeat.svg" }, rewindButton { "backward-step.svg" }, soundButton { "volume-high.svg" };
    juce::TextButton halfButton { utf8 ("½×") }, doubleButton { utf8 ("2×") }, automaticButton, partButton, monitorButton { "MIDI" }, clickButton;
    juce::ComboBox deviceBox, meterBox, keyBox;
    juce::Label timeLabel, bpmLabel, tempoLabel, statusLabel, pedalLabel;
    juce::TooltipWindow tooltips { this, 600 };
    std::unique_ptr<juce::Drawable> logo;
    juce::Rectangle<int> activityLight, logoArea, wordmarkArea;
    TimelineView timeline;
    LiveReadout readout;
    LayerPanel layerPanel;
    PadSetup padSetup { midi };
    std::optional<MidiInputController::Pedal> pedalShown;
    flow::PerformanceTime playFrom;         ///< Where playback starts.
    bool playbackShown = false;
    bool loopOn = false;
    flow::Loop layerLoop;                   ///< The loop that is being played over.
    std::size_t layerPart = 0;
    flow::LayerSound nextSound;             ///< Of the layer that is recorded next.
    std::optional<flow::Layer> layerSoFar;  ///< Already repeated while it is being recorded.
    flow::PerformanceTime layerEnd;
    int partButtonLit = 0;                  ///< Ticks that the button still shows a press of the pad.
    std::unique_ptr<juce::DocumentWindow> monitor;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ThreadPool analysisThread { juce::ThreadPoolOptions{}.withNumberOfThreads (1) };
};
