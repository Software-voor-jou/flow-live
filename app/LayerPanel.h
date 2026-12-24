#pragma once

#include "flow/Part.h"

#include <juce_gui_basics/juce_gui_basics.h>

/** The layers of the selected part, each with mute, solo and volume. The first is the take itself. */
class LayerPanel final : public juce::Component
{
public:
    LayerPanel();
    ~LayerPanel() override;

    /** An edit of the parts, to be applied by the owner. */
    std::function<void (flow::Parts)> onEdit;

    /** What a layer can sound like, by id; the first is that of layer 1. */
    std::function<std::vector<std::pair<juce::String, juce::String>>()> sounds;
    std::function<juce::String (const flow::LayerSound&)> nameOf;

    std::function<bool (std::size_t layer)> canEditSound;
    std::function<void (std::size_t layer)> onEditSound;

    /** The sound for the layer that is recorded next. */
    std::function<void (flow::LayerSound)> onNextSound;

    /** `next` only when a layer can be recorded now. */
    void show (const flow::Parts&, std::size_t selected, std::optional<flow::LayerSound> next = {});
    void resized() override;

    /** The colour of a layer, here and in the piano roll. The take has the colour of its tempo. */
    static juce::Colour colourOf (std::size_t layer);

private:
    struct Row;
    void edit (std::size_t row, const std::function<void (flow::Mix&)>&);
    void showMenu (std::size_t row);
    juce::PopupMenu soundMenu (const flow::LayerSound& current, std::function<void (flow::LayerSound)> choose) const;
    void rename (std::size_t row, const juce::String&);

    flow::Parts parts;
    std::size_t part = 0;
    std::optional<flow::LayerSound> next;
    juce::TextButton nextButton;
    std::vector<std::unique_ptr<Row>> rows;
};
