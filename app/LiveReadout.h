#pragma once

#include "Theme.h"
#include "flow/LiveTracker.h"

/** The chord, the beat, the part and the bar in that part, large enough to read from behind a keyboard. */
class LiveReadout final : public juce::Component
{
public:
    /** `map` counts the bars of the current part. */
    void setState (const flow::LiveState&, const juce::String& partName, const flow::TempoMap& map);

    /** Called for every frame; the beat runs on between two results of the tracker. */
    void setTime (flow::PerformanceTime now, std::optional<flow::PerformanceTime> nextPart);

    void paint (juce::Graphics&) override;

private:
    static constexpr int barsPerBlock = 16;

    flow::LiveState state;
    juce::String part;
    flow::TempoMap partMap = flow::TempoMap::constant (120.0, {}, {});
    flow::BarPosition position;
    int beatsUntilNextPart = 0;             ///< Zero when none is on its way.
};
