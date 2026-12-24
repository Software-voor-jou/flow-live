#include "LayerPanel.h"

#include "Language.h"
#include "Theme.h"

struct LayerPanel::Row final : public juce::Component
{
    Row (LayerPanel& owner, std::size_t index) : colour (index == 0 ? theme::steady : colourOf (index - 1))
    {
        for (auto* c : std::initializer_list<juce::Component*> { &name, &mute, &solo, &volume }) addAndMakeVisible (c);

        name.setButtonText (tr ("Layer") + " " + juce::String (static_cast<int> (index) + 1));
        name.setTooltip (index == 0 ? tr ("What you played first. It sets the tempo.") : tr ("Click to remove this layer"));
        name.onClick = [&owner, index] { if (index > 0) owner.showMenu (index); };
        mute.setTooltip (tr ("Mute"));
        solo.setTooltip (tr ("Solo"));
        volume.setTooltip (tr ("Volume"));

        for (auto* b : { &name, &mute, &solo }) b->setWantsKeyboardFocus (false);
        for (auto* b : { &mute, &solo }) b->setClickingTogglesState (true);
        mute.onClick = [&owner, index, this] { owner.edit (index, [on = mute.getToggleState()] (flow::Mix& m) { m.muted = on; }); };
        solo.onClick = [&owner, index, this] { owner.edit (index, [on = solo.getToggleState()] (flow::Mix& m) { m.solo = on; }); };

        volume.setSliderStyle (juce::Slider::LinearHorizontal);
        volume.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        volume.setRange (0.0, 1.0);
        volume.setWantsKeyboardFocus (false);
        volume.setColour (juce::Slider::trackColourId, colour);
        volume.setColour (juce::Slider::backgroundColourId, theme::raised);
        volume.setColour (juce::Slider::thumbColourId, theme::foam);
        // One undo step for a whole drag.
        volume.onDragEnd = [&owner, index, this] { owner.edit (index, [v = volume.getValue()] (flow::Mix& m) { m.volume = v; }); };
    }

    void set (const flow::Mix& mix)
    {
        mute.setToggleState (mix.muted, juce::dontSendNotification);
        solo.setToggleState (mix.solo, juce::dontSendNotification);
        if (! volume.isMouseButtonDown()) volume.setValue (mix.volume, juce::dontSendNotification);
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (colour);
        g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ 4.0f, static_cast<float> (getHeight()) * 0.5f }));
    }

    void resized() override
    {
        auto area = getLocalBounds().withTrimmedLeft (10);
        name.setBounds (area.removeFromLeft (50));
        mute.setBounds (area.removeFromLeft (26).reduced (1, 2));
        solo.setBounds (area.removeFromLeft (26).reduced (1, 2));
        volume.setBounds (area.withTrimmedLeft (2));
    }

    const juce::Colour colour;
    juce::TextButton name, mute { "M" }, solo { "S" };
    juce::Slider volume;
};

LayerPanel::LayerPanel() = default;
LayerPanel::~LayerPanel() = default;

juce::Colour LayerPanel::colourOf (std::size_t layer)
{
    const juce::Colour colours[] { juce::Colour (0xfff2a7c3), juce::Colour (0xffb9a5f5), juce::Colour (0xffffc46b), juce::Colour (0xff8fd0ff), juce::Colour (0xffc7e58a) };
    return colours[layer % std::size (colours)];
}

void LayerPanel::show (const flow::Parts& p, std::size_t selected)
{
    parts = p;
    part = std::min (selected, parts.size() - 1);
    const auto count = parts[part].layers.size() + 1;

    while (rows.size() > count) rows.pop_back();
    while (rows.size() < count)
    {
        rows.push_back (std::make_unique<Row> (*this, rows.size()));
        addAndMakeVisible (*rows.back());
    }

    for (std::size_t i = 0; i < count; ++i) rows[i]->set (i == 0 ? parts[part].mix : parts[part].layers[i - 1].mix);
    resized();
}

void LayerPanel::resized()
{
    auto area = getLocalBounds();
    const auto height = rows.empty() ? 28 : juce::jlimit (16, 28, getHeight() / static_cast<int> (rows.size()));
    for (auto& row : rows) row->setBounds (area.removeFromTop (height));
}

void LayerPanel::edit (std::size_t row, const std::function<void (flow::Mix&)>& change)
{
    auto next = parts;
    change (row == 0 ? next[part].mix : next[part].layers[row - 1].mix);
    if (onEdit) onEdit (std::move (next));
}

void LayerPanel::showMenu (std::size_t row)
{
    juce::PopupMenu menu;
    menu.addItem (tr ("Remove this layer"), [safe = juce::Component::SafePointer (this), row]
    {
        if (safe == nullptr || row > safe->parts[safe->part].layers.size()) return;
        auto next = safe->parts;
        auto& layers = next[safe->part].layers;
        layers.erase (layers.begin() + static_cast<std::ptrdiff_t> (row - 1));
        if (safe->onEdit) safe->onEdit (std::move (next));
    });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (rows[row].get()));
}
