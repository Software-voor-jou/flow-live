#include "LayerPanel.h"

#include "Language.h"
#include "Theme.h"

struct LayerPanel::Row final : public juce::Component
{
    Row (LayerPanel& owner, std::size_t index) : colour (index == 0 ? theme::steady : colourOf (index - 1))
    {
        for (auto* c : std::initializer_list<juce::Component*> { &name, &mute, &solo, &volume }) addAndMakeVisible (c);

        name.onClick = [&owner, index] { owner.showMenu (index); };
        addChildComponent (editor);
        editor.setFont (theme::text (14.0f));
        editor.setInputRestrictions (40);
        editor.onReturnKey = [&owner, index, this] { endRename (true, owner, index); };
        editor.onFocusLost = editor.onReturnKey;
        editor.onEscapeKey = [&owner, index, this] { endRename (false, owner, index); };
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

    void beginRename()
    {
        editor.setText (given, juce::dontSendNotification);
        editor.setVisible (true);
        editor.toFront (false);
        editor.grabKeyboardFocus();
        editor.selectAll();
    }

    void endRename (bool keep, LayerPanel& owner, std::size_t index)
    {
        if (! editor.isVisible()) return;
        const auto text = editor.getText().trim();
        editor.setVisible (false);              // first: this also makes it lose the focus
        if (keep && text != given) owner.rename (index, text);
    }

    void set (const flow::Mix& mix, const juce::String& label, std::size_t index)
    {
        given = label;
        const auto shown = label.isNotEmpty() ? label : tr ("Layer") + " " + juce::String (static_cast<int> (index) + 1);
        name.setButtonText (shown);
        name.setTooltip (shown + (index == 0 ? ". " + tr ("What you played first. It sets the tempo.") : juce::String()) + (index == 0 ? " " : ". ") + tr ("Click to rename or remove."));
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
        editor.setBounds (getLocalBounds().withTrimmedLeft (10));
    }

    const juce::Colour colour;
    juce::TextButton name, mute { "M" }, solo { "S" };
    juce::Slider volume;
    juce::TextEditor editor;
    juce::String given;
};

LayerPanel::LayerPanel()
{
    addChildComponent (nextButton);
    nextButton.setWantsKeyboardFocus (false);
    nextButton.onClick = [this]
    {
        if (next) soundMenu (*next, [this] (flow::LayerSound s) { if (onNextSound) onNextSound (std::move (s)); })
                      .showMenuAsync (juce::PopupMenu::Options().withTargetComponent (nextButton));
    };
}

LayerPanel::~LayerPanel() = default;

juce::Colour LayerPanel::colourOf (std::size_t layer)
{
    const juce::Colour colours[] { juce::Colour (0xfff2a7c3), juce::Colour (0xffb9a5f5), juce::Colour (0xffffc46b), juce::Colour (0xff8fd0ff), juce::Colour (0xffc7e58a) };
    return colours[layer % std::size (colours)];
}

void LayerPanel::show (const flow::Parts& p, std::size_t selected, std::optional<flow::LayerSound> n)
{
    next = std::move (n);
    nextButton.setVisible (next.has_value());
    if (next && nameOf) nextButton.setButtonText ("+ " + nameOf (*next));
    nextButton.setTooltip (tr ("What the next layer sounds like"));
    parts = p;
    part = std::min (selected, parts.size() - 1);
    const auto count = parts[part].layers.size() + 1;

    while (rows.size() > count) rows.pop_back();
    while (rows.size() < count)
    {
        rows.push_back (std::make_unique<Row> (*this, rows.size()));
        addAndMakeVisible (*rows.back());
    }

    for (std::size_t i = 0; i < count; ++i)
    {
        const auto& label = i == 0 ? parts[part].layerName : parts[part].layers[i - 1].name;
        rows[i]->set (i == 0 ? parts[part].mix : parts[part].layers[i - 1].mix, juce::String::fromUTF8 (label.c_str()), i);
    }
    resized();
}

void LayerPanel::resized()
{
    auto area = getLocalBounds();
    const auto count = static_cast<int> (rows.size()) + (next ? 1 : 0);
    const auto height = juce::jlimit (16, 28, getHeight() / std::max (1, count));
    for (auto& row : rows) row->setBounds (area.removeFromTop (height));
    nextButton.setBounds (area.removeFromTop (height).withTrimmedLeft (10).reduced (0, 2));
}

void LayerPanel::edit (std::size_t row, const std::function<void (flow::Mix&)>& change)
{
    auto changed = parts;
    change (row == 0 ? changed[part].mix : changed[part].layers[row - 1].mix);
    if (onEdit) onEdit (std::move (changed));
}

juce::PopupMenu LayerPanel::soundMenu (const flow::LayerSound& current, std::function<void (flow::LayerSound)> choose) const
{
    juce::PopupMenu menu;
    if (sounds)
        for (const auto& [id, name] : sounds())
            menu.addItem (name, true, id == juce::String (current.id), [id = id.toStdString(), choose] { choose ({ id, {} }); });
    return menu;
}

void LayerPanel::rename (std::size_t row, const juce::String& text)
{
    auto changed = parts;
    (row == 0 ? changed[part].layerName : changed[part].layers[row - 1].name) = text.toStdString();
    if (onEdit) onEdit (std::move (changed));
}

void LayerPanel::showMenu (std::size_t row)
{
    juce::PopupMenu menu;
    menu.addItem (tr ("Rename"), [safe = juce::Component::SafePointer (this), row]
    {
        if (safe != nullptr && row < safe->rows.size()) safe->rows[row]->beginRename();
    });

    if (row > 0)
    {
        const auto layer = row - 1;
        menu.addSubMenu (tr ("Sound"), soundMenu (parts[part].layers[layer].sound, [safe = juce::Component::SafePointer (this), layer] (flow::LayerSound sound)
        {
            if (safe == nullptr || layer >= safe->parts[safe->part].layers.size()) return;
            auto changed = safe->parts;
            changed[safe->part].layers[layer].sound = std::move (sound);
            if (safe->onEdit) safe->onEdit (std::move (changed));
        }));
        menu.addItem (tr ("Edit sound"), canEditSound && canEditSound (layer), false, [safe = juce::Component::SafePointer (this), layer]
        {
            if (safe != nullptr && safe->onEditSound) safe->onEditSound (layer);
        });
        menu.addSeparator();
    }

    if (row > 0) menu.addItem (tr ("Remove this layer"), [safe = juce::Component::SafePointer (this), row]
    {
        if (safe == nullptr || row > safe->parts[safe->part].layers.size()) return;
        auto changed = safe->parts;
        auto& layers = changed[safe->part].layers;
        layers.erase (layers.begin() + static_cast<std::ptrdiff_t> (row - 1));
        if (safe->onEdit) safe->onEdit (std::move (changed));
    });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (rows[row].get()));
}
