#include "TimelineView.h"

#include "LayerPanel.h"
#include "Theme.h"

using namespace flow;

namespace
{
    constexpr int gutter = 188;
    constexpr int labelHeight = 28;

    juce::String chordText (const AnalysisMarker& m) { return m.label.empty() ? juce::String ("?") : juce::String::fromUTF8 (m.label.c_str()); }
    juce::String percent (double v) { return juce::String (juce::roundToInt (v * 100.0)) + "%"; }
}

TimelineView::TimelineView()
{
    addAndMakeVisible (scrollBar);
    scrollBar.setAutoHide (false);
    scrollBar.addListener (this);
}

juce::String partName (const Parts& parts, std::size_t index)
{
    const auto& name = parts[index].name;
    return name.empty() ? tr ("Part") + " " + juce::String (static_cast<int> (index) + 1) : juce::String::fromUTF8 (name.c_str());
}

void TimelineView::show (const std::vector<Note>& n, const Parts& p)
{
    notes = n;
    parts = p;
    selected = recording ? 0 : std::min (selected, parts.size() - 1);
    recording = false;
    nextPart.reset();
    draggedBeat.reset();
    draggedMarker.reset();
    draggedPart.reset();
    dragTime.reset();
    labelEditor.reset();

    layerNotes.clear();

    for (const auto& part : parts)
    {
        const auto anySolo = part.mix.solo || std::any_of (part.layers.begin(), part.layers.end(), [] (const Layer& l) { return l.mix.solo; });
        for (std::size_t i = 0; i < part.layers.size(); ++i)
            layerNotes.push_back ({ notesOf (part.layers[i]), LayerPanel::colourOf (i), part.layers[i].mix.muted || (anySolo && ! part.layers[i].mix.solo) });
    }

    lengthSeconds = 10.0;
    for (const auto& note : notes) lengthSeconds = std::max (lengthSeconds, note.end.seconds() + 2.0);
    if (loop) lengthSeconds = std::max (lengthSeconds, loop->end.seconds() + 1.0);

    tempoLines.clear();

    for (const auto& part : parts)
    {
        auto& line = tempoLines.emplace_back();
        const auto& map = part.interpretation.tempoMap;
        for (const auto t : map.beatTimes()) line.push_back ({ t, map.calmBpmAt (t) });
    }

    const auto [low, high] = tempoRange();
    lowBpm = low;
    highBpm = high;
    updateScrollBar();
    repaint();
}

void TimelineView::showLive (std::vector<Note> n, const Parts& p, const LiveState& live, std::optional<PerformanceTime> next)
{
    notes = std::move (n);
    parts = p;
    selected = parts.size() - 1;
    settledUntil = live.settledUntil;

    // The same line runs on through all parts.
    auto line = live.tempoLine;
    if (line.empty()) line.push_back ({ {}, 120.0 });
    tempoLines.assign (parts.size(), line);
    nextPart = next;

    if (! recording)
    {
        recording = true;
        labelEditor.reset();
        const auto [low, high] = tempoRange();
        lowBpm = low;
        highBpm = high;
    }

    repaint();
}

void TimelineView::setLoop (std::optional<Loop> next)
{
    if (next == loop) return;
    loop = next;
    if (loop) lengthSeconds = std::max (lengthSeconds, loop->end.seconds() + 1.0);
    updateScrollBar();
    repaint();
}

void TimelineView::showNewLayer (std::vector<Note> n)
{
    if (n.empty() && newLayer.empty()) return;
    newLayer = std::move (n);
    repaint();
}

void TimelineView::setCursor (PerformanceTime time, bool isPlaying, bool reveal)
{
    if (! reveal && time == cursor && isPlaying == cursorMoves) return;
    cursor = time;
    cursorMoves = isPlaying;

    // Turn the page when the cursor leaves the view.
    const auto visible = static_cast<double> (getWidth() - gutter) / pixelsPerSecond;
    if ((isPlaying || reveal) && (time.seconds() > firstSecond + 0.95 * visible || time.seconds() < firstSecond))
    {
        firstSecond = juce::jlimit (0.0, std::max (0.0, lengthSeconds - visible), time.seconds() - 0.05 * visible);
        updateScrollBar();
    }

    repaint();
}

void TimelineView::setPlayhead (double seconds, float energy)
{
    stopTimer();
    playhead = seconds;
    waveEnergy = energy;
    wavePhase += 0.05f + 0.16f * energy;

    const auto width = static_cast<double> (getWidth() - gutter);
    auto wantedScale = 60.0, wantedStart = std::max (0.0, seconds - 0.8 * width / pixelsPerSecond);

    if (state().tempoKnown)
    {
        // First the bars fill the view from the left; then it scrolls, with one bar ahead in sight.
        const auto& map = state().tempoMap;
        const auto beatsPerBar = map.meter().beatsPerBar();
        const auto barSeconds = beatsPerBar * 60.0 / map.bpmAt (PerformanceTime::fromSeconds (seconds));
        const auto start = std::max (0.0, parts.front().interpretation.tempoMap.timeAt ({ 0.0 }).seconds() - 0.25 * barSeconds);
        wantedScale = width / ((liveBars + 1.25) * barSeconds);
        wantedStart = std::max (start, seconds - (liveBars + 0.25) * barSeconds);
    }

    pixelsPerSecond *= std::pow (wantedScale / pixelsPerSecond, 0.08);
    firstSecond += (wantedStart - firstSecond) * (state().tempoKnown ? 0.12 : 1.0);
    lengthSeconds = std::max (10.0, firstSecond + width / pixelsPerSecond);

    // The scale follows slowly, so the line does not jump when the range grows.
    const auto [low, high] = tempoRange();
    lowBpm += (low - lowBpm) * 0.08;
    highBpm += (high - highBpm) * 0.08;

    updateScrollBar();
    repaint();
}

//==============================================================================
juce::Rectangle<int> TimelineView::laneBounds (Lane lane) const
{
    auto area = getLocalBounds().withTrimmedBottom (14).withTrimmedLeft (gutter);
    const auto partRow = area.removeFromTop (40);
    const auto ruler = area.removeFromTop (34);
    const auto tempo = area.removeFromTop (juce::jlimit (150, 280, getHeight() / 3));
    const auto chords = area.removeFromTop (66);
    const auto structure = area.removeFromTop (34);

    switch (lane)
    {
        case Lane::parts:     return partRow;
        case Lane::ruler:     return ruler;
        case Lane::tempo:     return tempo;
        case Lane::chords:    return chords;
        case Lane::structure: return structure;
        case Lane::notes:     break;
    }

    return area;
}

juce::Rectangle<int> TimelineView::headerBounds (Lane lane) const { return laneBounds (lane).withX (0).withWidth (gutter); }

TimelineView::Lane TimelineView::laneAt (int y) const
{
    for (const auto lane : { Lane::parts, Lane::ruler, Lane::tempo, Lane::chords, Lane::structure })
        if (y < laneBounds (lane).getBottom())
            return lane;

    return Lane::notes;
}

float TimelineView::xAt (PerformanceTime t) const { return static_cast<float> (gutter + (t.seconds() - firstSecond) * pixelsPerSecond); }
PerformanceTime TimelineView::timeAt (float x) const { return PerformanceTime::fromSeconds (std::max (0.0, firstSecond + (x - gutter) / pixelsPerSecond)); }

void TimelineView::zoom (double factor)
{
    if (recording)
    {
        liveBars = juce::jlimit (4.0, 64.0, liveBars / (factor > 1.0 ? 2.0 : 0.5));
        return;
    }

    // Repeated clicks build on where the view is heading, not on where it is.
    const auto from = isTimerRunning() ? targetPixelsPerSecond : pixelsPerSecond;
    const auto start = isTimerRunning() ? targetFirstSecond : firstSecond;
    const auto to = juce::jlimit (1.0, 1500.0, from * factor);
    const auto half = (getWidth() - gutter) * 0.5;
    glideTo (to, start + half / from - half / to);
}

void TimelineView::zoomAround (double factor, float x)
{
    stopTimer();
    const auto fixed = firstSecond + (x - gutter) / pixelsPerSecond;
    pixelsPerSecond = juce::jlimit (1.0, 1500.0, pixelsPerSecond * factor);
    firstSecond = fixed - (x - gutter) / pixelsPerSecond;
    updateScrollBar();
    repaint();
}

void TimelineView::showAll()
{
    if (recording) liveBars = 16.0;
    else glideTo ((getWidth() - gutter) / lengthSeconds, 0.0);
}

void TimelineView::glideTo (double newPixelsPerSecond, double newFirstSecond)
{
    targetPixelsPerSecond = juce::jlimit (1.0, 1500.0, newPixelsPerSecond);
    targetFirstSecond = juce::jlimit (0.0, std::max (0.0, lengthSeconds - (getWidth() - gutter) / targetPixelsPerSecond), newFirstSecond);
    labelEditor.reset();
    startTimerHz (60);
}

void TimelineView::timerCallback()
{
    constexpr auto step = 0.24;
    const auto ratio = targetPixelsPerSecond / pixelsPerSecond;
    const auto arrived = std::abs (ratio - 1.0) < 0.002 && std::abs (targetFirstSecond - firstSecond) * pixelsPerSecond < 0.5;

    pixelsPerSecond = arrived ? targetPixelsPerSecond : pixelsPerSecond * std::pow (ratio, step);
    firstSecond = arrived ? targetFirstSecond : firstSecond + (targetFirstSecond - firstSecond) * step;

    if (arrived) stopTimer();
    updateScrollBar();
    repaint();
}

void TimelineView::updateScrollBar()
{
    const auto visible = (getWidth() - gutter) / pixelsPerSecond;
    firstSecond = juce::jlimit (0.0, std::max (0.0, lengthSeconds - visible), firstSecond);
    scrollBar.setRangeLimits (0.0, std::max (lengthSeconds, visible), juce::dontSendNotification);
    scrollBar.setCurrentRange (firstSecond, visible, juce::dontSendNotification);
}

void TimelineView::scrollBarMoved (juce::ScrollBar*, double start)
{
    stopTimer();
    firstSecond = start;
    repaint();
}

void TimelineView::resized()
{
    scrollBar.setBounds (getLocalBounds().removeFromBottom (12).withTrimmedLeft (gutter));
    labelEditor.reset();
    updateScrollBar();
}

//==============================================================================
void TimelineView::paint (juce::Graphics& g)
{
    const auto panel = getLocalBounds().withTrimmedBottom (14).toFloat();
    g.setColour (theme::surface);
    g.fillRoundedRectangle (panel, 16.0f);

    const std::pair<Lane, const char*> lanes[] { { Lane::parts, "Parts" }, { Lane::ruler, "Bars" }, { Lane::tempo, "Tempo" }, { Lane::chords, "Chords" }, { Lane::structure, "Structure" }, { Lane::notes, "Notes" } };
    g.setFont (theme::text (14.0f));

    for (const auto& [lane, name] : lanes)
    {
        const auto header = headerBounds (lane);

        if (lane != Lane::parts)
        {
            g.setColour (theme::line);
            g.fillRect (0.0f, static_cast<float> (header.getY()), panel.getWidth(), 1.0f);
        }

        g.setColour (theme::mist);
        const auto isRow = lane == Lane::parts || lane == Lane::ruler || lane == Lane::structure;
        g.drawText (tr (name), header.reduced (14, isRow ? 0 : 9), isRow ? juce::Justification::centredLeft : juce::Justification::topLeft);
    }

    g.saveState();
    g.reduceClipRegion (getLocalBounds().withTrimmedLeft (gutter));
    paintParts (g);

    if (notes.empty() || (recording && ! state().tempoKnown)) paintWater (g);
    else paintTempoScale (g);

    // Every part draws its own bars, tempo and markers between its borders.
    const auto eachPart = [&] (void (TimelineView::*draw) (juce::Graphics&))
    {
        const juce::ScopedValueSetter<std::size_t> painted (selected, 0);

        for (selected = 0; selected < parts.size(); ++selected)
        {
            const auto left = selected == 0 ? gutter : std::max (gutter, juce::roundToInt (xAt (parts[selected].start)) - 1);
            const auto right = selected + 1 == parts.size() ? getWidth() : juce::roundToInt (xAt (endOf (selected))) - 1;
            if (right <= left || left >= getWidth()) continue;

            const juce::Graphics::ScopedSaveState saved (g);
            g.reduceClipRegion (left, 0, right - left, getHeight());
            (this->*draw) (g);
        }
    };

    eachPart (&TimelineView::paintRuler);
    eachPart (&TimelineView::paintTempo);
    paintNotes (g);
    paintLoop (g);
    eachPart (&TimelineView::paintMarkers);

    for (std::size_t i = 1; i < parts.size(); ++i)
    {
        g.setColour (theme::foam.withAlpha (0.45f));
        g.fillRect (xAt (parts[i].start) - 0.75f, 0.0f, 1.5f, panel.getHeight());
    }

    if (! recording && ! notes.empty() && (cursorMoves || cursor.ns > 0))
    {
        g.setColour (cursorMoves ? theme::foam : theme::foam.withAlpha (0.55f));
        const auto x = xAt (cursor);
        if (x >= static_cast<float> (gutter)) g.fillRect (x - 0.75f, 0.0f, 1.5f, panel.getHeight());
    }

    if (recording && nextPart)
    {
        g.setColour (theme::fast);
        const auto x = xAt (*nextPart);
        const float dashes[] { 5.0f, 5.0f };
        g.drawDashedLine ({ x, 0.0f, x, panel.getHeight() }, dashes, 2, 1.5f);
    }

    if (recording)
    {
        g.setColour (theme::foam.withAlpha (0.7f));
        g.fillRect (xAt (PerformanceTime::fromSeconds (playhead)) - 0.5f, 0.0f, 1.0f, panel.getHeight());
    }

    if (dragTime)
    {
        g.setColour (theme::foam);
        g.fillRect (xAt (*dragTime) - 0.75f, 0.0f, 1.5f, panel.getHeight());
    }

    g.restoreState();
}

void TimelineView::paintParts (juce::Graphics& g)
{
    if (notes.empty()) return;

    const auto lane = laneBounds (Lane::parts).toFloat().reduced (0.0f, 6.0f);

    for (std::size_t i = 0; i < parts.size(); ++i)
    {
        const auto left = i == 0 ? xAt ({}) : xAt (parts[i].start);
        const auto right = xAt (endOf (i));
        const auto box = juce::Rectangle<float>::leftTopRightBottom (left + 1.5f, lane.getY(), std::max (left + 6.0f, right - 1.5f), lane.getBottom());
        const auto isSelected = i == selected && parts.size() > 1;

        g.setColour (isSelected ? theme::steady.withAlpha (0.32f) : theme::raised);
        g.fillRoundedRectangle (box, 9.0f);

        // The name stays in sight while the part scrolls out of view.
        auto text = box.reduced (10.0f, 0.0f);
        text.setLeft (juce::jmin (std::max (text.getX(), static_cast<float> (gutter) + 10.0f), text.getRight()));
        g.setColour (isSelected || parts.size() == 1 ? theme::foam : theme::mist);
        g.setFont (theme::strong (15.0f));
        g.drawText (partName (parts, i), text, juce::Justification::centredLeft, true);
    }
}

void TimelineView::paintRuler (juce::Graphics& g)
{
    if (notes.empty() || (recording && ! state().tempoKnown))
        return;

    const auto ruler = laneBounds (Lane::ruler);
    const auto bottom = static_cast<float> (laneBounds (Lane::notes).getBottom());
    const auto& map = state().tempoMap;
    const auto beatsPerBar = map.meter().beatsPerBar();

    auto first = static_cast<std::int64_t> (std::floor (map.beatAt (timeAt (static_cast<float> (gutter))).beats));
    auto last = static_cast<std::int64_t> (std::ceil (map.beatAt (timeAt (static_cast<float> (getWidth()))).beats));
    const auto pixelsPerBeat = static_cast<double> (getWidth() - gutter) / static_cast<double> (std::max<std::int64_t> (1, last - first));

    if (recording) last = std::min (last, map.lastBeat() + 1);

    // The first beat of the next part belongs to that part.
    if (selected > 0) first = std::max (first, static_cast<std::int64_t> (std::round (map.beatAt (parts[selected].start).beats)));
    if (selected + 1 < parts.size()) last = std::min (last, static_cast<std::int64_t> (std::ceil (map.beatAt (endOf (selected)).beats - 0.4)) - 1);

    // Leave out beats, then bars, when they would run together.
    std::int64_t barStep = 1;
    while (pixelsPerBeat * beatsPerBar * static_cast<double> (barStep) < 34.0) barStep *= 2;

    g.setFont (theme::text (14.0f));

    for (auto beat = first; beat <= last; ++beat)
    {
        const auto position = map.barPositionOf ({ static_cast<double> (beat) });
        const auto isBar = position.beatInBar == 1;

        if ((! isBar && pixelsPerBeat < 9.0) || (isBar && (position.bar - 1) % barStep != 0))
            continue;

        // Beats outside the analysed range are extrapolated and cannot be dragged.
        const auto real = state().tempoKnown && beat >= map.firstBeat() && beat <= map.lastBeat();
        const auto x = xAt (map.timeAt ({ static_cast<double> (beat) }));
        const auto fade = real ? 1.0f : 0.4f;

        // Handles in the ruler, and faint lines below so the notes stay in front.
        g.setColour ((isBar ? theme::mist : theme::line.brighter (0.35f)).withMultipliedAlpha (fade));
        g.fillRoundedRectangle (x - 1.0f, static_cast<float> (ruler.getBottom() - (isBar ? 13 : 8)), 2.0f, isBar ? 11.0f : 6.0f, 1.0f);
        g.setColour (theme::line.withAlpha ((isBar ? 0.9f : 0.4f) * fade));
        g.fillRect (x - 0.5f, static_cast<float> (ruler.getBottom()), 1.0f, bottom - static_cast<float> (ruler.getBottom()));

        if (isBar)
        {
            g.setColour (real ? theme::foam : theme::mist);
            g.drawText (juce::String (position.bar), juce::Rectangle<float> (x + 5.0f, static_cast<float> (ruler.getY() + 6), 40.0f, 18.0f), juce::Justification::left);
        }
    }
}

std::pair<double, double> TimelineView::tempoRange() const
{
    auto [low, high] = std::pair { 1000.0, 0.0 };

    for (const auto& line : tempoLines)
        for (const auto& e : line)
        {
            low = std::min (low, e.bpm);
            high = std::max (high, e.bpm);
        }

    // Never zoom in so far that ordinary fluctuation looks dramatic, in height or in colour.
    const auto middle = (low + high) * 0.5, span = std::max ((high - low) * 1.1, middle * 0.25);
    return { middle - span * 0.5, middle + span * 0.5 };
}

double TimelineView::shownBpmAt (std::size_t part, PerformanceTime t) const
{
    const auto& line = tempoLines[part];
    const auto after = std::upper_bound (line.begin(), line.end(), t, [] (PerformanceTime time, const auto& p) { return time < p.time; });
    if (after == line.begin()) return line.front().bpm;
    if (after == line.end()) return line.back().bpm;

    const auto& before = *(after - 1);
    const auto u = static_cast<double> (t.ns - before.time.ns) / static_cast<double> (std::max<std::int64_t> (1, after->time.ns - before.time.ns));
    return before.bpm + u * (after->bpm - before.bpm);
}

juce::Colour TimelineView::tempoColour (double bpm) const { return theme::current ((bpm - lowBpm) / (highBpm - lowBpm)); }

void TimelineView::paintWater (juce::Graphics& g)
{
    // Not a measurement: open water, before there is a tempo to show.
    const auto lane = laneBounds (Lane::tempo).toFloat();
    const auto energy = recording ? waveEnergy : 0.35f;
    const auto height = lane.getHeight() * (0.05f + 0.24f * energy);

    g.setGradientFill (juce::ColourGradient (theme::slow, lane.getX(), 0.0f, theme::steady, lane.getRight(), 0.0f, false));

    for (int k = 0; k < 9; ++k)
    {
        const auto offset = static_cast<float> (k);
        juce::Path wave;

        for (auto x = lane.getX(); x <= lane.getRight() + 8.0f; x += 8.0f)
        {
            const auto u = (x - lane.getX()) / lane.getWidth();
            const auto y = lane.getCentreY() + height * (std::sin (u * 9.0f - wavePhase + offset * 0.16f) + 0.5f * std::sin (u * 17.0f - wavePhase * 1.6f - offset * 0.22f))
                           + (offset - 4.0f) * 2.2f;
            if (x == lane.getX()) wave.startNewSubPath (x, y); else wave.lineTo (x, y);
        }

        g.setOpacity (0.16f + 0.5f * (1.0f - std::abs (offset - 4.0f) / 4.5f));
        g.strokePath (wave, juce::PathStrokeType (1.4f));
    }

    g.setOpacity (1.0f);
}

void TimelineView::paintTempoScale (juce::Graphics& g)
{
    if (std::none_of (parts.begin(), parts.end(), [] (const Part& p) { return p.interpretation.tempoKnown; })) return;

    const auto lane = laneBounds (Lane::tempo).toFloat().reduced (0.0f, 22.0f);
    const auto yAt = [&] (double bpm) { return lane.getBottom() - static_cast<float> ((bpm - lowBpm) / (highBpm - lowBpm)) * lane.getHeight(); };
    const auto span = highBpm - lowBpm;
    const auto step = span > 150.0 ? 50 : span > 60.0 ? 20 : span > 25.0 ? 10 : 5;

    g.setFont (theme::text (12.0f));

    for (int bpm = (static_cast<int> (lowBpm) / step + 1) * step; bpm < highBpm; bpm += step)
    {
        g.setColour (tempoColour (bpm).withAlpha (0.75f));
        g.drawText (juce::String (bpm), juce::Rectangle<float> (static_cast<float> (getWidth()) - 42.0f, yAt (bpm) - 8.0f, 32.0f, 16.0f), juce::Justification::right);
    }
}

void TimelineView::paintTempo (juce::Graphics& g)
{
    const auto lane = laneBounds (Lane::tempo).toFloat().reduced (0.0f, 22.0f);

    if (notes.empty() || (recording && ! state().tempoKnown))
        return;

    const auto yAt = [&] (double bpm) { return lane.getBottom() - static_cast<float> ((bpm - lowBpm) / (highBpm - lowBpm)) * lane.getHeight(); };

    if (! state().tempoKnown)
    {
        const auto left = std::max (gutter, juce::roundToInt (selected == 0 ? xAt ({}) : xAt (parts[selected].start)));
        const auto area = laneBounds (Lane::tempo).withLeft (left).withRight (std::min (getWidth(), juce::roundToInt (xAt (endOf (selected))))).reduced (8, 0);
        g.setColour (theme::mist);
        g.setFont (theme::text (15.0f));
        g.drawFittedText (tr ("Tempo unknown, so this is a neutral 120 BPM grid"), area, juce::Justification::centred, 4);
        return;
    }

    struct Point { float x, y, spread; };
    const auto& line = tempoLines[selected];
    const auto& map = state().tempoMap;
    const auto left = static_cast<float> (gutter), right = static_cast<float> (getWidth());
    std::vector<Point> points;
    juce::ColourGradient colours (tempoColour (shownBpmAt (selected, timeAt (left))), left, 0.0f, tempoColour (shownBpmAt (selected, timeAt (right))), right, 0.0f, false);

    for (int i = 1; i < 32; ++i)
    {
        const auto u = static_cast<float> (i) / 32.0f;
        colours.addColour (u, tempoColour (shownBpmAt (selected, timeAt (left + u * (right - left)))));
    }

    for (std::size_t i = 0; i < line.size(); ++i)
    {
        const auto beat = std::llround (map.beatAt (line[i].time).beats) - map.firstBeat();
        const auto isKnown = beat >= 0 && beat < static_cast<std::int64_t> (state().beatConfidence.size());
        const auto confidence = isKnown ? state().beatConfidence[static_cast<std::size_t> (beat)] : 1.0;
        const auto atEnd = i == 0 || (i + 1 == line.size() && ! recording);
        const auto provisional = recording && line[i].time >= settledUntil;
        points.push_back ({ xAt (line[i].time), yAt (line[i].bpm), atEnd ? 0.0f : static_cast<float> (1.5 + 7.0 * (1.0 - confidence) + (provisional ? 2.5 : 0.0)) });
    }

    // Only what is visible, plus one point on either side to join up with.
    const auto from = std::lower_bound (points.begin(), points.end(), left - 40.0f, [] (const Point& p, float x) { return p.x < x; }) - points.begin();
    const auto to = std::lower_bound (points.begin(), points.end(), right + 40.0f, [] (const Point& p, float x) { return p.x < x; }) - points.begin();
    const auto first = static_cast<std::size_t> (std::max<std::ptrdiff_t> (0, from - 2));
    const auto last = std::min (points.size(), static_cast<std::size_t> (to + 2));

    if (last - first < 2)
        return;

    g.saveState();
    auto visible = laneBounds (Lane::tempo);
    if (recording) visible.setRight (juce::roundToInt (xAt (PerformanceTime::fromSeconds (playhead))));
    g.reduceClipRegion (visible);
    g.setGradientFill (colours);

    for (int k = -5; k <= 5; ++k)
    {
        const auto at = [&] (std::size_t i) { return juce::Point<float> (points[i].x, points[i].y + static_cast<float> (k) * points[i].spread); };
        juce::Path path;
        path.startNewSubPath (at (first));

        // Catmull-Rom: smooth, and exact at every beat.
        for (auto i = first; i + 1 < last; ++i)
        {
            const auto p0 = at (i > first ? i - 1 : i), p1 = at (i), p2 = at (i + 1), p3 = at (i + 2 < last ? i + 2 : i + 1);
            path.cubicTo (p1 + (p2 - p0) / 6.0f, p2 - (p3 - p1) / 6.0f, p2);
        }

        g.setOpacity (k == 0 ? 1.0f : 0.5f * (1.0f - static_cast<float> (std::abs (k)) / 6.5f));
        g.strokePath (path, juce::PathStrokeType (k == 0 ? 3.0f : 1.1f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    g.restoreState();
    g.setOpacity (1.0f);
}

float TimelineView::chordEndX (std::size_t index) const
{
    for (auto i = index + 1; i < state().markers.size(); ++i)
        if (state().markers[i].kind == MarkerKind::chord)
            return xAt (state().markers[i].time);

    return xAt (endOf (selected));
}

PerformanceTime TimelineView::endOf (std::size_t part) const
{
    if (part + 1 < parts.size())
        return parts[part + 1].start;

    double end = recording ? playhead : 0.0;
    if (! recording)
        for (const auto& n : notes) end = std::max (end, n.end.seconds());
    return PerformanceTime::fromSeconds (end);
}

void TimelineView::paintMarkers (juce::Graphics& g)
{
    if (recording && ! state().tempoKnown)
        return;

    for (std::size_t i = 0; i < state().markers.size(); ++i)
    {
        const auto& m = state().markers[i];
        const auto x = xAt (m.time);
        const auto isUser = m.source == MarkerSource::user;
        const auto strength = static_cast<float> (juce::jlimit (0.2, 1.0, m.confidence));

        if (m.kind == MarkerKind::chord)
        {
            const auto lane = laneBounds (Lane::chords).toFloat().reduced (0.0f, 9.0f);
            const auto box = juce::Rectangle<float>::leftTopRightBottom (x + 1.0f, lane.getY(), std::max (x + 5.0f, chordEndX (i) - 2.0f), lane.getBottom());
            if (box.getRight() < gutter || x > static_cast<float> (getWidth())) continue;

            // Fainter means less certain; an outline means you decided.
            const auto colour = m.label.empty() ? theme::line : tempoColour (shownBpmAt (selected, m.time));
            g.setColour (colour.withAlpha (m.label.empty() ? 0.5f : 0.08f + 0.3f * strength));
            g.fillRoundedRectangle (box, 9.0f);

            if (isUser)
            {
                g.setColour (theme::foam);
                g.drawRoundedRectangle (box.reduced (0.75f), 9.0f, 1.5f);
            }

            auto text = box.reduced (std::min (9.0f, box.getWidth() * 0.12f), 5.0f);
            g.setColour (m.label.empty() ? theme::mist : theme::foam);
            g.setFont (theme::strong (17.0f));
            // Shrink a little if needed; a name that still does not fit is left to the tooltip.
            const auto name = chordText (m);
            const auto room = text.getWidth() + 5.0f;
            const auto size = std::min (17.0f, 17.0f * room / juce::GlyphArrangement::getStringWidth (theme::strong (17.0f), name));
            const auto nameArea = text.removeFromTop (20.0f).withWidth (room + 2.0f);

            if (size >= 10.0f)
            {
                g.setFont (theme::strong (size));
                g.drawText (name, nameArea, juce::Justification::centredLeft, false);
            }

            if (text.getWidth() > 26.0f && ! m.label.empty())
            {
                g.setColour (theme::mist);
                g.setFont (theme::text (12.0f));
                g.drawText (isUser ? tr ("you") : percent (m.confidence), text, juce::Justification::left);
            }
        }
        else
        {
            const auto lane = laneBounds (Lane::structure).toFloat();
            const auto isSection = m.kind == MarkerKind::section;
            auto label = juce::String::fromUTF8 (m.label.c_str());
            if (label.isEmpty()) label = isSection ? tr ("section") : tr ("phrase");
            if (! isUser) label << "? " << percent (m.confidence);

            g.setColour (isUser ? theme::foam : theme::mist.withAlpha (0.45f + 0.55f * strength));
            g.fillRoundedRectangle (x - 1.0f, lane.getY() + 8.0f, isSection ? 4.0f : 2.0f, lane.getHeight() - 16.0f, 1.0f);
            g.setFont (theme::text (13.0f));
            g.drawText (label, juce::Rectangle<float> (x + 9.0f, lane.getY(), 180.0f, lane.getHeight()), juce::Justification::centredLeft);
        }
    }
}

/** Outside the loop everything is dimmed. */
void TimelineView::paintLoop (juce::Graphics& g)
{
    if (! loop || recording) return;
    const auto left = xAt (loop->start), right = xAt (loop->end);
    const auto ruler = laneBounds (Lane::ruler).toFloat();
    const auto bottom = static_cast<float> (laneBounds (Lane::notes).getBottom());

    g.setColour (theme::surface.withAlpha (0.62f));
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (static_cast<float> (gutter), ruler.getY(), std::max (static_cast<float> (gutter), left), bottom));
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (right, ruler.getY(), std::max (right, static_cast<float> (getWidth())), bottom));

    g.setColour (theme::steady);
    g.fillRoundedRectangle (left, ruler.getY() - 1.0f, right - left, 3.0f, 1.5f);
    for (const auto x : { left, right }) g.fillRect (x - 0.75f, ruler.getY(), 1.5f, bottom - ruler.getY());
}

void TimelineView::paintNotes (juce::Graphics& g)
{
    const auto lane = laneBounds (Lane::notes).toFloat().reduced (0.0f, 10.0f);

    if (notes.empty())
    {
        auto centre = laneBounds (Lane::notes).withSizeKeepingCentre (laneBounds (Lane::notes).getWidth(), 64);
        g.setColour (theme::foam);
        g.setFont (theme::strong (24.0f));
        g.drawText (recording ? tr ("Listening") : tr ("Play freely, the tempo follows you"), centre.removeFromTop (34), juce::Justification::centred);
        g.setColour (theme::mist);
        g.setFont (theme::text (15.0f));
        g.drawText (recording ? tr ("Start whenever you like.") : tr ("Choose a MIDI input and press record, or open a project."), centre, juce::Justification::centred);
        return;
    }

    int low = 127, high = 0;
    for (const auto& n : notes) { low = std::min (low, n.pitch); high = std::max (high, n.pitch); }
    if (! recording)
        for (const auto& layer : layerNotes)
            for (const auto& n : layer.notes) { low = std::min (low, n.pitch); high = std::max (high, n.pitch); }
    for (const auto& n : newLayer) { low = std::min (low, n.pitch); high = std::max (high, n.pitch); }
    low -= 1; high += 1;

    const auto height = lane.getHeight() / static_cast<float> (high - low + 1);
    const auto thickness = juce::jlimit (3.0f, 12.0f, height - 1.0f);

    const auto draw = [&] (const Note& n, float x1, float x2, juce::Colour colour, float strength)
    {
        const auto y = lane.getY() + (static_cast<float> (high - n.pitch) + 0.5f) * height - thickness * 0.5f;
        const auto width = std::max (3.0f, x2 - x1 - 1.0f);
        g.setColour (colour.withAlpha (strength * (0.3f + 0.7f * static_cast<float> (n.velocity) / 127.0f)));
        g.fillRoundedRectangle (x1, y, width, thickness, std::min (width, thickness) * 0.5f);
    };

    for (const auto& n : notes)
    {
        const auto x1 = xAt (n.start), x2 = xAt (n.end);
        if (x2 < gutter || x1 > static_cast<float> (getWidth())) continue;

        const auto part = partAt (parts, n.start);
        const auto& own = parts[part].interpretation;
        const auto colour = ! own.tempoKnown ? theme::steady : tempoColour (shownBpmAt (part, n.start));
        draw (n, x1, x2, colour, parts[part].mix.muted ? 0.25f : 1.0f);
    }

    if (recording) return;

    for (const auto& layer : layerNotes)
        for (const auto& n : layer.notes) draw (n, xAt (n.start), xAt (n.end), layer.colour, layer.muted ? 0.25f : 1.0f);

    for (const auto& n : newLayer) draw (n, xAt (n.start), xAt (n.end), theme::record, 1.0f);
}

//==============================================================================
std::optional<std::int64_t> TimelineView::beatNear (float x) const
{
    if (notes.empty() || recording || ! state().tempoKnown)
        return {};

    const auto& map = state().tempoMap;
    const auto beat = static_cast<std::int64_t> (std::llround (map.beatAt (timeAt (x)).beats));

    if (beat < map.firstBeat() || beat > map.lastBeat() || std::abs (xAt (map.timeAt ({ static_cast<double> (beat) })) - x) > 6.0f)
        return {};

    return beat;
}

std::optional<std::size_t> TimelineView::markerNear (juce::Point<int> p) const
{
    const auto lane = laneAt (p.y);

    if (recording || (lane != Lane::chords && lane != Lane::structure))
        return {};

    const auto x = static_cast<float> (p.x);
    std::optional<std::size_t> found;

    for (std::size_t i = 0; i < state().markers.size(); ++i)
    {
        const auto& m = state().markers[i];
        const auto start = xAt (m.time);

        if (lane == Lane::chords ? (m.kind == MarkerKind::chord && x >= start - 4.0f && x < chordEndX (i))
                                 : (m.kind != MarkerKind::chord && x >= start - 5.0f && x < start + 60.0f))
            found = i;
    }

    return found;
}

juce::String TimelineView::getTooltip()
{
    const juce::ScopedValueSetter<std::size_t> hovered (selected, partAt (parts, timeAt (static_cast<float> (getMouseXYRelative().x))));
    const auto index = markerNear (getMouseXYRelative());
    if (! index || state().markers[*index].kind != MarkerKind::chord) return {};

    const auto& m = state().markers[*index];
    if (m.label.empty()) return tr ("No clear chord here");
    return chordText (m) + ", " + (m.source == MarkerSource::user ? tr ("edited by you") : percent (m.confidence) + " " + tr ("sure"));
}

void TimelineView::mouseMove (const juce::MouseEvent& e)
{
    const juce::ScopedValueSetter<std::size_t> hovered (selected, partAt (parts, timeAt (e.position.x)));
    const auto marker = markerNear (e.getPosition());
    const auto canDrag = (laneAt (e.y) == Lane::parts && partStartNear (e.position.x))
                         || (laneAt (e.y) == Lane::ruler && beatNear (e.position.x))
                         || (marker && std::abs (xAt (state().markers[*marker].time) - e.position.x) < 6.0f);
    setMouseCursor (canDrag ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
}

void TimelineView::mouseDown (const juce::MouseEvent& e)
{
    labelEditor.reset();
    draggedBeat.reset();
    draggedMarker.reset();
    draggedPart.reset();

    if (notes.empty() || recording || e.x < gutter)
        return;

    const auto lane = laneAt (e.y);
    select (partAt (parts, timeAt (e.position.x)));

    if (e.mods.isPopupMenu())
    {
        if (lane == Lane::parts) showPartMenu (e.position.x);
        else if (lane == Lane::ruler || lane == Lane::tempo) showBeatMenu (e.position.x);
        else if (lane == Lane::chords || lane == Lane::structure) showMarkerMenu (e.getPosition());
        return;
    }

    if (lane == Lane::parts)
        draggedPart = partStartNear (e.position.x);
    else if (lane == Lane::ruler)
        draggedBeat = beatNear (e.position.x);
    else if (const auto m = markerNear (e.getPosition()); m && std::abs (xAt (state().markers[*m].time) - e.position.x) < 6.0f)
        draggedMarker = m;
    else if ((lane == Lane::notes || lane == Lane::tempo) && onSeek)
        onSeek ({ std::max<std::int64_t> (0, timeAt (e.position.x).ns) });
}

void TimelineView::mouseDrag (const juce::MouseEvent& e)
{
    if ((draggedBeat || draggedMarker || draggedPart) && e.mouseWasDraggedSinceMouseDown())
    {
        dragTime = draggedPart ? nearestBeat (timeAt (e.position.x)) : timeAt (e.position.x);
        repaint();
    }
}

void TimelineView::mouseUp (const juce::MouseEvent&)
{
    const auto time = std::exchange (dragTime, std::nullopt);
    const auto beat = std::exchange (draggedBeat, std::nullopt);
    const auto marker = std::exchange (draggedMarker, std::nullopt);
    const auto part = std::exchange (draggedPart, std::nullopt);
    repaint();

    if (! time)
        return;

    if (beat)
        applyTempo (tempo_edit::moveBeat (state().tempoMap, *beat, *time));
    else if (marker)
        submit (marker_edit::move (state(), *marker, *time), false);
    else if (part && onEdit)
        if (auto next = part_edit::moveStart (parts, notes, *part, *time)) onEdit (std::move (*next), true);
}

void TimelineView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (recording || notes.empty() || e.x < gutter) return;
    select (partAt (parts, timeAt (e.position.x)));
    if (laneAt (e.y) == Lane::parts) editPartName (selected);
    else if (const auto m = markerNear (e.getPosition())) editLabel (*m);
}

void TimelineView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (recording) return;

    if (e.mods.isCommandDown())
    {
        zoomAround (std::exp (w.deltaY * 1.5), e.position.x);
        return;
    }

    const auto delta = std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY;
    stopTimer();
    firstSecond -= delta * 400.0 / pixelsPerSecond;
    labelEditor.reset();
    updateScrollBar();
    repaint();
}

void TimelineView::mouseMagnify (const juce::MouseEvent& e, float scale)
{
    if (! recording) zoomAround (scale, e.position.x);
}

//==============================================================================
void TimelineView::applyTempo (std::optional<TempoMap> map)
{
    if (! map || ! onEdit)
        return;

    auto next = state();
    next.tempoMap = std::move (*map);
    next.tempoIsUserEdited = true;
    next.beatConfidence.clear();
    submit (std::move (next), true);
}

void TimelineView::submit (Interpretation next, bool tempoChanged)
{
    if (! onEdit) return;
    auto edited = parts;
    edited[selected].interpretation = std::move (next);
    onEdit (std::move (edited), tempoChanged);
}

void TimelineView::select (std::size_t part)
{
    if (part == selected) return;
    selected = part;
    repaint();
    if (onSelect) onSelect();
}

std::optional<std::size_t> TimelineView::partStartNear (float x) const
{
    for (std::size_t i = 1; ! recording && i < parts.size(); ++i)
        if (std::abs (xAt (parts[i].start) - x) < 6.0f) return i;
    return {};
}

/** Parts start on a beat, not necessarily on a bar: the bar count itself may be what is wrong. */
PerformanceTime TimelineView::nearestBeat (PerformanceTime time) const
{
    const auto& s = parts[partAt (parts, time)].interpretation;
    return s.tempoKnown ? s.tempoMap.timeAt ({ std::round (s.tempoMap.beatAt (time).beats) }) : time;
}

void TimelineView::addPartItems (juce::PopupMenu& menu, PerformanceTime time)
{
    auto next = part_edit::startAt (parts, notes, time);
    menu.addItem (tr ("New part from here"), next.has_value(), false, [this, next] { if (onEdit && next) onEdit (*next, true); });
}

void TimelineView::showPartMenu (float x)
{
    juce::PopupMenu menu;
    menu.addItem (tr ("Rename"), [this, i = selected] { editPartName (i); });
    addPartItems (menu, nearestBeat (timeAt (x)));

    juce::PopupMenu lengths;
    const auto setBars = [this, i = selected] (int bars)
    {
        if (i >= parts.size() || ! onEdit) return;
        auto next = parts;
        next[i].loopBars = bars;
        onEdit (std::move (next), false);
    };
    lengths.addItem (tr ("As played"), true, parts[selected].loopBars == 0, [setBars] { setBars (0); });
    for (const auto bars : { 1, 2, 4, 8, 12, 16, 24, 32 })
        lengths.addItem (juce::String (bars), true, parts[selected].loopBars == bars, [setBars, bars] { setBars (bars); });
    menu.addSubMenu (tr ("Bars in the loop"), lengths, parts[selected].interpretation.tempoKnown);

    menu.addItem (tr ("Join with the previous part"), selected > 0, false, [this, i = selected]
    {
        if (auto next = part_edit::joinWithPrevious (parts, i); next && onEdit) onEdit (std::move (*next), true);
    });
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void TimelineView::showBeatMenu (float x)
{
    const auto beat = beatNear (x);
    const auto time = timeAt (x);
    juce::PopupMenu menu;

    if (beat)
    {
        menu.addItem (tr ("Start bar on this beat"), [this, b = *beat] { applyTempo (tempo_edit::startBarAt (state().tempoMap, b)); });
        menu.addItem (tr ("Remove beat"), [this, b = *beat] { applyTempo (tempo_edit::removeBeat (state().tempoMap, b)); });
    }
    else
    {
        menu.addItem (tr ("Insert beat here"), state().tempoKnown, false, [this, time] { applyTempo (tempo_edit::insertBeat (state().tempoMap, time)); });
    }

    menu.addSeparator();
    addPartItems (menu, nearestBeat (time));
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void TimelineView::showMarkerMenu (juce::Point<int> p)
{
    const auto time = timeAt (static_cast<float> (p.x));
    juce::PopupMenu menu;

    if (const auto m = markerNear (p))
    {
        menu.addItem (tr ("Rename"), [this, i = *m] { editLabel (i); });
        menu.addItem (tr ("Remove"), [this, i = *m] { if (i < state().markers.size()) submit (marker_edit::remove (state(), i), false); });
        menu.addSeparator();
    }

    if (laneAt (p.y) == Lane::chords)
        menu.addItem (tr ("Add chord"), [this, time] { addMarker (MarkerKind::chord, time); });
    else
    {
        menu.addItem (tr ("Add phrase"), [this, time] { addMarker (MarkerKind::phrase, time); });
        menu.addItem (tr ("Add section"), [this, time] { addMarker (MarkerKind::section, time); });
    }

    // On a phrase or section that was found, the part starts exactly there.
    const auto marker = markerNear (p);
    menu.addSeparator();
    addPartItems (menu, marker ? state().markers[*marker].time : nearestBeat (time));
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void TimelineView::addMarker (MarkerKind kind, PerformanceTime time)
{
    submit (marker_edit::add (state(), kind, time, {}), false);

    for (std::size_t i = 0; i < state().markers.size(); ++i)
        if (state().markers[i].kind == kind && state().markers[i].time == time && state().markers[i].source == MarkerSource::user)
            return editLabel (i);
}

void TimelineView::editLabel (std::size_t index)
{
    if (index >= state().markers.size())
        return;

    const auto lane = laneBounds (state().markers[index].kind == MarkerKind::chord ? Lane::chords : Lane::structure);
    const auto x = juce::jlimit (gutter, std::max (gutter, getWidth() - 130), juce::roundToInt (xAt (state().markers[index].time)));

    openEditor ({ x, lane.getCentreY() - labelHeight / 2, 130, labelHeight }, juce::String::fromUTF8 (state().markers[index].label.c_str()), [this, index] (std::string text)
    {
        if (index < state().markers.size() && text != state().markers[index].label)
            submit (marker_edit::relabel (state(), index, std::move (text)), false);
    });
}

void TimelineView::editPartName (std::size_t part)
{
    if (part >= parts.size())
        return;

    const auto lane = laneBounds (Lane::parts);
    const auto x = juce::jlimit (gutter, std::max (gutter, getWidth() - 160), juce::roundToInt (part == 0 ? xAt ({}) : xAt (parts[part].start)) + 2);

    openEditor ({ x, lane.getCentreY() - labelHeight / 2, 160, labelHeight }, partName (parts, part), [this, part, shown = partName (parts, part).toStdString()] (std::string text)
    {
        if (part >= parts.size() || text == shown || ! onEdit) return;
        auto next = parts;
        next[part].name = std::move (text);
        onEdit (std::move (next), false);
    });
}

void TimelineView::openEditor (juce::Rectangle<int> bounds, const juce::String& text, std::function<void (std::string)> onAccept)
{
    labelEditor = std::make_unique<juce::TextEditor>();
    addAndMakeVisible (*labelEditor);
    labelEditor->setBounds (bounds);
    labelEditor->setFont (theme::text (15.0f));
    labelEditor->setInputRestrictions (40);
    labelEditor->setText (text, false);
    labelEditor->selectAll();
    labelEditor->grabKeyboardFocus();

    // The editor is destroyed by the edit it triggers, so finish outside its own callback.
    const auto finish = [safe = juce::Component::SafePointer (this), onAccept = std::move (onAccept)] (bool accept)
    {
        juce::MessageManager::callAsync ([safe, accept, onAccept]
        {
            if (safe == nullptr || safe->labelEditor == nullptr) return;
            auto entered = safe->labelEditor->getText().trim().toStdString();
            safe->labelEditor.reset();
            if (accept) onAccept (std::move (entered));
        });
    };

    labelEditor->onReturnKey = [finish] { finish (true); };
    labelEditor->onFocusLost = [finish] { finish (true); };
    labelEditor->onEscapeKey = [finish] { finish (false); };
}
