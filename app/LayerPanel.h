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

    void show (const flow::Parts&, std::size_t selected);
    void resized() override;

    /** The colour of a layer, here and in the piano roll. The take has the colour of its tempo. */
    static juce::Colour colourOf (std::size_t layer);

private:
    struct Row;
    void edit (std::size_t row, const std::function<void (flow::Mix&)>&);
    void showMenu (std::size_t row);
    void rename (std::size_t row, const juce::String&);

    flow::Parts parts;
    std::size_t part = 0;
    std::vector<std::unique_ptr<Row>> rows;
};
