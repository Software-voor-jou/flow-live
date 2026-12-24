#include "PadSetup.h"

#include "Language.h"
#include "Settings.h"
#include "Theme.h"

using flow::PadId;

namespace
{
    juce::String keyFor (const char* what, const juce::String& device) { return juce::String (what) + "." + device; }
    const char* const padKey = "partPad";
    const char* const laterKey = "partPadLater";

    juce::String describe (PadId pad)
    {
        if (pad.type == PadId::Type::controller) return tr ("Button") + " " + juce::String (pad.number);
        if (pad.isProbablyKey()) return tr ("Piano key") + " " + juce::MidiMessage::getMidiNoteName (pad.number, true, true, 3);
        return "Pad " + juce::MidiMessage::getMidiNoteName (pad.number, true, true, 3);
    }
}

PadSetup::PadSetup (MidiInputController& m) : midi (m)
{
    title.setFont (theme::strong (24.0f));
    title.setJustificationType (juce::Justification::centred);
    text.setFont (theme::text (15.0f));
    text.setJustificationType (juce::Justification::centredTop);
    text.setColour (juce::Label::textColourId, theme::mist);
    text.setMinimumHorizontalScale (1.0f);

    for (auto* c : std::initializer_list<juce::Component*> { &title, &text, &mainButton, &otherButton }) addAndMakeVisible (c);
    for (auto* b : { &mainButton, &otherButton }) b->setWantsKeyboardFocus (false);

    mainButton.setColour (juce::TextButton::buttonColourId, theme::steady);
    mainButton.setColour (juce::TextButton::textColourOffId, theme::deep);
    otherButton.setColour (juce::TextButton::buttonColourId, theme::line.brighter (0.12f));

    mainButton.onClick = [this]
    {
        if (step == Step::confirmKey) go (Step::test);
        else close();
    };
    otherButton.onClick = [this]
    {
        if (step == Step::choose || step == Step::test)
        {
            // Asked once; the button next to "Parts" stays available.
            settings::set (keyFor (laterKey, midi.currentName()), "1");
            close();
        }
        else go (Step::choose);
    };

    setWantsKeyboardFocus (true);
}

void PadSetup::useSavedPad()
{
    const auto code = settings::get (keyFor (padKey, midi.currentName())).getIntValue();
    midi.setPartPad (PadId::fromCode (static_cast<std::uint32_t> (code)));
}

bool PadSetup::shouldIntroduce() const
{
    return midi.currentIdentifier().isNotEmpty() && ! midi.partPad() && settings::get (keyFor (laterKey, midi.currentName())).isEmpty();
}

void PadSetup::open()
{
    go (Step::choose);
    midi.takePress();
    midi.setLearning (true);
    setVisible (true);
    grabKeyboardFocus();
}

void PadSetup::close()
{
    if (! isVisible()) return;
    midi.setLearning (false);
    midi.takePress();
    setVisible (false);
    if (onClose) onClose();
}

void PadSetup::visibilityChanged() { if (isVisible()) startTimerHz (30); else stopTimer(); }

void PadSetup::go (Step next)
{
    step = next;

    const auto show = [this] (const juce::String& heading, const juce::String& body, const juce::String& mainText, const juce::String& otherText)
    {
        title.setText (heading, juce::dontSendNotification);
        text.setText (body, juce::dontSendNotification);
        mainButton.setButtonText (mainText);
        otherButton.setButtonText (otherText);
        mainButton.setVisible (mainText.isNotEmpty());
        otherButton.setVisible (otherText.isNotEmpty());
        resized();
        repaint();
    };

    if (midi.currentIdentifier().isEmpty())
        return show (tr ("Connect your keyboard"), tr ("Then you can choose a pad here. Without a pad, use the New part button or the return key."), {}, tr ("Later"));

    switch (step)
    {
        case Step::choose:
            chosen.reset();
            return show (tr ("Hit a pad for new parts"), tr ("Intro, build-up, drop: with it you start a new part while you play. A key you never use is fine too."), {}, tr ("Later"));
        case Step::confirmKey:
            return show (tr ("Are you sure?"), describe (*chosen) + " " + tr ("will then only start new parts and no longer play a note. Best is a key you never use, such as the lowest or the highest."), tr ("Yes, use this key"), tr ("Choose again"));
        case Step::test:
            return show (tr ("Found it. Hit it once more"), tr ("That way we know for sure it works."), {}, tr ("Later"));
        case Step::done:
            return show (chosen->isProbablyKey() ? tr ("Your key works") : tr ("Your pad works"),
                         tr ("Hit it while playing and the new part starts on the next bar. FlowLive does not record it or play it as a note."), tr ("Start playing"), tr ("Choose another"));
    }
}

void PadSetup::choose (PadId pad)
{
    chosen = pad;
    go (pad.isProbablyKey() ? Step::confirmKey : Step::test);
}

void PadSetup::hit (PadId pad)
{
    ripple = 0.0f;

    if (step == Step::test && chosen == pad)
    {
        const auto device = midi.currentName();
        settings::set (keyFor (padKey, device), juce::String (pad.code()));
        midi.setPartPad (pad);
        go (Step::done);
    }
    else if (step != Step::done && ! (step == Step::confirmKey && chosen == pad))
        choose (pad);
}

void PadSetup::timerCallback()
{
    if (const auto press = midi.takePress()) hit (press->pad);
    ripple = std::min (1.0f, ripple + 0.05f);
    breath += 0.09f;
    repaint (card().toNearestInt());
}

juce::Rectangle<float> PadSetup::card() const { return getLocalBounds().toFloat().withSizeKeepingCentre (std::min (460.0f, static_cast<float> (getWidth()) - 32.0f), 326.0f); }

void PadSetup::paint (juce::Graphics& g)
{
    g.fillAll (theme::deep.withAlpha (0.8f));
    const auto area = card();
    g.setColour (theme::raised);
    g.fillRoundedRectangle (area, 20.0f);

    // One pad that answers to yours. It breathes while it waits, and lights up when hit.
    const auto centre = juce::Point<float> (area.getCentreX(), area.getY() + 88.0f);
    const auto waiting = step == Step::choose || step == Step::test;
    const auto pad = juce::Rectangle<float> (84.0f, 84.0f).withCentre (centre).expanded (waiting ? 2.0f * std::sin (breath) : 0.0f);
    const auto colour = step == Step::done ? theme::steady : step == Step::confirmKey ? theme::fast : theme::slow;

    if (ripple < 1.0f)
    {
        g.setColour (colour.withAlpha (0.6f * (1.0f - ripple)));
        g.drawRoundedRectangle (pad.expanded (4.0f + 34.0f * ripple), 18.0f + 20.0f * ripple, 2.5f);
    }

    g.setColour (chosen ? colour.interpolatedWith (theme::foam, 0.6f * (1.0f - ripple)) : theme::line);
    g.fillRoundedRectangle (pad, 16.0f);
    g.setColour (colour);
    g.drawRoundedRectangle (pad, 16.0f, 2.0f);

    if (step == Step::done)
    {
        juce::Path tick;
        tick.startNewSubPath (centre.translated (-17.0f, 1.0f));
        tick.lineTo (centre.translated (-5.0f, 13.0f));
        tick.lineTo (centre.translated (18.0f, -13.0f));
        g.setColour (theme::deep);
        g.strokePath (tick, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    else if (chosen)
    {
        g.setColour (theme::deep);
        g.setFont (theme::strong (15.0f));
        g.drawFittedText (describe (*chosen), pad.reduced (6.0f).toNearestInt(), juce::Justification::centred, 2);
    }
}

void PadSetup::resized()
{
    auto area = card().toNearestInt().reduced (28, 0).withTrimmedTop (156);
    title.setBounds (area.removeFromTop (34));
    text.setBounds (area.removeFromTop (66));
    auto row = area.removeFromTop (40);

    if (mainButton.isVisible() && otherButton.isVisible())
    {
        row = row.withSizeKeepingCentre (348, 40);
        otherButton.setBounds (row.removeFromLeft (168));
        mainButton.setBounds (row.removeFromRight (168));
    }
    else (mainButton.isVisible() ? mainButton : otherButton).setBounds (row.withSizeKeepingCentre (168, 40));
}

bool PadSetup::keyPressed (const juce::KeyPress& key)
{
    if (key != juce::KeyPress::escapeKey && ! (key == juce::KeyPress::returnKey && step == Step::done)) return false;
    close();
    return true;
}
