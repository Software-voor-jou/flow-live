#pragma once

#include "flow/LiveTracker.h"
#include "flow/Playback.h"

#include "Language.h"

#include <juce_gui_basics/juce_gui_basics.h>

/** The name the user gave a part, or else its number. */
juce::String partName (const flow::Parts&, std::size_t index);

/** Draws one take on a clock-time axis: parts, bars, tempo curve, chords, structure and notes.
    Tempo is drawn as a bundle of lines that spreads out where the analysis is less certain.
    Corrections are proposed through `onEdit`; this view never changes the project itself. */
class TimelineView final : public juce::Component, public juce::TooltipClient, private juce::ScrollBar::Listener, private juce::Timer
{
public:
    enum class Lane { parts, ruler, tempo, chords, structure, notes };

    TimelineView();

    /** Second argument: the tempo map changed, so harmony must be analysed again. */
    std::function<void (flow::Parts, bool)> onEdit;

    /** Another part was clicked. Its tempo, meter and key are the ones to show and edit. */
    std::function<void()> onSelect;
    std::size_t selectedPart() const { return selected; }

    /** A place in the take was clicked: playback starts there. */
    std::function<void (flow::PerformanceTime)> onSeek;

    /** The place that is playing, or from which playback will start. Scrolls along while playing. */
    void setCursor (flow::PerformanceTime, bool isPlaying, bool reveal = false);

    void show (const std::vector<flow::Note>&, const flow::Parts&);

    /** The stretch that repeats, or none. */
    void setLoop (std::optional<flow::Loop>);

    /** The layer that is being recorded. Its notes lie where they will sound. */
    void showNewLayer (std::vector<flow::Note>);

    /** The same view while recording. What is not settled yet is drawn as provisional, and
        a part that is about to begin as a flag. */
    void showLive (std::vector<flow::Note>, const flow::Parts&, const flow::LiveState&, std::optional<flow::PerformanceTime> nextPart);

    /** Moves the view along with the performance, for every frame. */
    void setPlayhead (double seconds, float energy);
    void zoom (double factor);
    void showAll();

    /** The part of a lane left of the time axis, for its title and controls. */
    juce::Rectangle<int> headerBounds (Lane) const;

    juce::String getTooltip() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify (const juce::MouseEvent&, float) override;

private:
    juce::Rectangle<int> laneBounds (Lane) const;
    Lane laneAt (int y) const;
    float xAt (flow::PerformanceTime) const;
    flow::PerformanceTime timeAt (float x) const;
    void zoomAround (double factor, float x);
    void glideTo (double pixelsPerSecond, double firstSecond);
    void timerCallback() override;
    void updateScrollBar();
    void scrollBarMoved (juce::ScrollBar*, double) override;

    /** The interpretation of the part that is selected, or being painted. */
    const flow::Interpretation& state() const { return parts[selected].interpretation; }
    void submit (flow::Interpretation, bool tempoChanged);
    void select (std::size_t part);
    flow::PerformanceTime endOf (std::size_t part) const;
    std::optional<std::size_t> partStartNear (float x) const;
    flow::PerformanceTime nearestBeat (flow::PerformanceTime) const;

    std::optional<std::int64_t> beatNear (float x) const;
    std::optional<std::size_t> markerNear (juce::Point<int>) const;
    float chordEndX (std::size_t index) const;

    void showBeatMenu (float x);
    void showMarkerMenu (juce::Point<int>);
    void addPartItems (juce::PopupMenu&, flow::PerformanceTime);
    void showPartMenu (float x);
    void editLabel (std::size_t index);
    void editPartName (std::size_t part);
    void openEditor (juce::Rectangle<int>, const juce::String&, std::function<void (std::string)>);
    void addMarker (flow::MarkerKind, flow::PerformanceTime);
    void applyTempo (std::optional<flow::TempoMap>);

    void paintParts (juce::Graphics&);
    void paintRuler (juce::Graphics&);
    double shownBpmAt (std::size_t part, flow::PerformanceTime) const;
    void paintTempoScale (juce::Graphics&);
    void paintTempo (juce::Graphics&);
    void paintWater (juce::Graphics&);
    std::pair<double, double> tempoRange() const;
    juce::Colour tempoColour (double bpm) const;
    void paintMarkers (juce::Graphics&);
    void paintNotes (juce::Graphics&);
    void paintLoop (juce::Graphics&);

    std::vector<flow::Note> notes;
    flow::Parts parts = flow::Parts (1);
    struct LayerNotes { std::vector<flow::Note> notes; juce::Colour colour; bool muted = false; };
    std::vector<LayerNotes> layerNotes;     ///< Of all parts.
    std::vector<flow::Note> newLayer;
    std::optional<flow::Loop> loop;
    std::size_t selected = 0;
    std::vector<std::vector<flow::LiveState::TempoPoint>> tempoLines;    ///< One for each part, never empty.
    std::optional<flow::PerformanceTime> nextPart;
    flow::PerformanceTime cursor;
    bool cursorMoves = false;
    bool recording = false;
    double playhead = 0.0;
    double liveBars = 16.0;                 ///< Bars in view while recording; the view scrolls after that many.
    flow::PerformanceTime settledUntil;
    double lengthSeconds = 10.0, pixelsPerSecond = 60.0, firstSecond = 0.0;
    double targetPixelsPerSecond = 60.0, targetFirstSecond = 0.0;
    double lowBpm = 100.0, highBpm = 140.0;
    float wavePhase = 0.0f, waveEnergy = 0.0f;

    std::optional<std::int64_t> draggedBeat;
    std::optional<std::size_t> draggedMarker, draggedPart;
    std::optional<flow::PerformanceTime> dragTime;

    juce::ScrollBar scrollBar { false };
    std::unique_ptr<juce::TextEditor> labelEditor;
};
