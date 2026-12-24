#include "LiveReadout.h"

#include "Language.h"

void LiveReadout::setState (const flow::LiveState& s, const juce::String& partName, const flow::TempoMap& map)
{
    state = s;
    part = partName;
    partMap = map;
    repaint();
}

void LiveReadout::setTime (flow::PerformanceTime now, std::optional<flow::PerformanceTime> nextPart)
{
    if (state.tempoKnown)
    {
        const auto beat = partMap.beatAt (now);
        position = partMap.barPositionOf (beat);
        beatsUntilNextPart = nextPart ? std::max (1, static_cast<int> (std::ceil (partMap.beatAt (*nextPart).beats - beat.beats - 0.05))) : 0;
        repaint();
    }
}

void LiveReadout::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat();

    if (! state.tempoKnown)
    {
        g.setColour (theme::mist);
        g.setFont (theme::text (13.0f));
        g.drawFittedText (tr ("Finding your tempo"), area.removeFromTop (36.0f).toNearestInt(), juce::Justification::topLeft, 2);
        return;
    }

    const auto chord = state.chord.empty() ? juce::String ("?") : juce::String::fromUTF8 (state.chord.c_str());
    const auto wanted = 54.0f, width = juce::GlyphArrangement::getStringWidth (theme::strong (wanted), chord);
    g.setColour (state.chord.empty() ? theme::mist : theme::foam.withAlpha (0.55f + 0.45f * static_cast<float> (state.chordConfidence)));
    g.setFont (theme::strong (std::min (wanted, wanted * area.getWidth() / std::max (1.0f, width + 4.0f))));
    g.drawText (chord, area.removeFromTop (62.0f), juce::Justification::centredLeft, false);

    // One dot per beat. The current one is large just after the beat and shrinks towards the next.
    const auto beats = state.interpretation.tempoMap.meter().beatsPerBar();
    const auto step = std::min (24.0f, area.getWidth() / static_cast<float> (beats));
    const auto row = area.removeFromTop (30.0f);
    const auto sure = static_cast<float> (juce::jlimit (0.25, 1.0, state.confidence * 1.1));

    for (int b = 1; b <= beats; ++b)
    {
        const auto current = b == position.beatInBar;
        const auto size = current ? 18.0f - 7.0f * static_cast<float> (position.fraction) : 8.0f;
        g.setColour (current ? (b == 1 ? theme::fast : theme::steady).withAlpha (sure) : theme::line.brighter (0.3f));
        g.fillEllipse (juce::Rectangle<float> (size, size).withCentre ({ row.getX() + step * (static_cast<float> (b) - 0.5f), row.getCentreY() }));
    }

    const auto inBlock = static_cast<int> (((position.bar - 1) % barsPerBlock + barsPerBlock) % barsPerBlock) + 1;
    const auto isNear = beatsUntilNextPart > 0;
    g.setColour (isNear ? theme::fast : theme::foam);
    g.setFont (theme::strong (15.0f));
    g.drawText (isNear ? tr ("New part in") + " " + juce::String (beatsUntilNextPart) : part + ", " + tr ("bar") + " " + juce::String (position.bar),
                area.removeFromTop (24.0f), juce::Justification::centredLeft, true);

    // The block of bars, in groups of four, with the current bar filling up.
    const auto barWidth = (area.getWidth() - 12.0f) / static_cast<float> (barsPerBlock);
    const auto played = static_cast<float> ((position.beatInBar - 1 + position.fraction) / beats);
    const auto line = area.removeFromTop (14.0f).withSizeKeepingCentre (area.getWidth(), 6.0f);

    for (int i = 0; i < barsPerBlock; ++i)
    {
        const auto cell = juce::Rectangle<float> (line.getX() + static_cast<float> (i) * barWidth + static_cast<float> (i / 4) * 4.0f, line.getY(), barWidth - 2.0f, line.getHeight());
        g.setColour (theme::line.brighter (0.15f));
        g.fillRoundedRectangle (cell, 2.0f);

        if (i < inBlock)
        {
            g.setColour (theme::current (static_cast<double> (i) / (barsPerBlock - 1)));
            g.fillRoundedRectangle (i + 1 == inBlock ? cell.withWidth (std::max (2.0f, cell.getWidth() * played)) : cell, 2.0f);
        }
    }
}
