#pragma once

#include "MidiInputController.h"

#include <juce_gui_basics/juce_gui_basics.h>

/** A card that lets the player choose the pad for new parts by hitting it: once to choose, once
    more to test. The choice is remembered for each MIDI device. */
class PadSetup final : public juce::Component, private juce::Timer
{
public:
    explicit PadSetup (MidiInputController&);

    /** Makes the pad that was chosen for the current device active again. */
    void useSavedPad();

    /** True for a device without a pad, unless the player said "later" before. */
    bool shouldIntroduce() const;

    void open();
    void close();

    std::function<void()> onClose;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    enum class Step { choose, confirmKey, test, done };

    void go (Step);
    void choose (flow::PadId);
    void hit (flow::PadId);
    void timerCallback() override;
    void visibilityChanged() override;
    juce::Rectangle<float> card() const;

    MidiInputController& midi;
    Step step = Step::choose;
    std::optional<flow::PadId> chosen;
    float ripple = 1.0f, breath = 0.0f;     ///< Of the drawn pad: 0 is just hit, 1 is at rest.
    juce::Label title, text;
    juce::TextButton mainButton, otherButton;
};
