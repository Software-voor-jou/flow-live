#include "SoundPanel.h"

#include "Language.h"
#include "Theme.h"

SoundPanel::SoundPanel (AudioEngine& e) : engine (e), alive (&e)
{
    for (auto* c : std::initializer_list<juce::Component*> { &soundLabel, &levelLabel, &clickLabel, &outputLabel, &problemLabel, &soundBox, &outputBox, &editorButton, &levelSlider, &clickSlider })
        addAndMakeVisible (c);

    soundLabel.setText (tr ("Sound"), juce::dontSendNotification);
    levelLabel.setText (tr ("Volume"), juce::dontSendNotification);
    clickLabel.setText (tr ("Click volume"), juce::dontSendNotification);
    outputLabel.setText (tr ("Output"), juce::dontSendNotification);
    editorButton.setButtonText (tr ("Edit sound"));
    editorButton.setColour (juce::TextButton::buttonColourId, theme::raised);

    for (auto* l : { &soundLabel, &levelLabel, &clickLabel, &outputLabel, &problemLabel })
    {
        l->setFont (theme::text (14.0f));
        l->setColour (juce::Label::textColourId, theme::mist);
        l->setBorderSize ({ 0, 0, 0, 0 });
    }

    problemLabel.setColour (juce::Label::textColourId, theme::fast);
    problemLabel.setJustificationType (juce::Justification::topLeft);
    problemLabel.setMinimumHorizontalScale (1.0f);

    for (auto* s : { &levelSlider, &clickSlider })
    {
        s->setSliderStyle (juce::Slider::LinearHorizontal);
        s->setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        s->setRange (0.0, 1.0);
        s->setColour (juce::Slider::trackColourId, theme::steady);
        s->setColour (juce::Slider::backgroundColourId, theme::raised);
        s->setColour (juce::Slider::thumbColourId, theme::foam);
    }

    levelSlider.setValue (engine.soundLevel(), juce::dontSendNotification);
    clickSlider.setValue (engine.clickLevel(), juce::dontSendNotification);
    levelSlider.onValueChange = [this] { engine.setSoundLevel (static_cast<float> (levelSlider.getValue())); };
    clickSlider.onValueChange = [this] { engine.setClickLevel (static_cast<float> (clickSlider.getValue())); };

    sounds = engine.sounds();
    for (std::size_t i = 0; i < sounds.size(); ++i) soundBox.addItem (sounds[i].name, static_cast<int> (i) + 1);
    const auto names = engine.outputs();
    for (int i = 0; i < names.size(); ++i) outputBox.addItem (names[i], i + 1);
    outputBox.setTextWhenNoChoicesAvailable (tr ("No audio output found"));

    soundBox.onChange = [this]
    {
        problemLabel.setText (tr ("Loading…"), juce::dontSendNotification);
        engine.selectSound (sounds[static_cast<std::size_t> (soundBox.getSelectedItemIndex())].id);
    };
    outputBox.onChange = [this] { problemLabel.setText (engine.selectOutput (outputBox.getText()), juce::dontSendNotification); };
    editorButton.onClick = [this] { engine.showEditor(); };

    engine.onSoundChanged = [this] (const juce::String& problem)
    {
        problemLabel.setText (problem, juce::dontSendNotification);
        refresh();
    };

    refresh();
    setSize (380, 262);
}

SoundPanel::~SoundPanel()
{
    if (alive == nullptr) return;
    engine.onSoundChanged = nullptr;
    engine.saveLevels();
}

void SoundPanel::refresh()
{
    for (std::size_t i = 0; i < sounds.size(); ++i)
        if (sounds[i].id == engine.currentSound()) soundBox.setSelectedItemIndex (static_cast<int> (i), juce::dontSendNotification);

    outputBox.setText (engine.currentOutput(), juce::dontSendNotification);
    editorButton.setEnabled (engine.hasEditor());
}

void SoundPanel::resized()
{
    auto area = getLocalBounds().reduced (16, 12);

    const auto row = [&area] (juce::Label& label, juce::Component& control)
    {
        auto r = area.removeFromTop (34);
        area.removeFromTop (6);
        label.setBounds (r.removeFromLeft (96));
        control.setBounds (r.withSizeKeepingCentre (r.getWidth(), 30));
    };

    row (soundLabel, soundBox);
    editorButton.setBounds (area.removeFromTop (30).withTrimmedLeft (96).withWidth (130));
    area.removeFromTop (8);
    row (levelLabel, levelSlider);
    row (clickLabel, clickSlider);
    row (outputLabel, outputBox);
    problemLabel.setBounds (area);
}
