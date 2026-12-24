#include "Theme.h"

#include <BinaryData.h>

namespace theme
{

juce::Colour current (double position)
{
    const auto p = static_cast<float> (juce::jlimit (0.0, 1.0, position));
    return p < 0.5f ? slow.interpolatedWith (steady, p * 2.0f) : steady.interpolatedWith (fast, p * 2.0f - 1.0f);
}

namespace
{
   #if JUCE_MAC
    // Ships with every Mac; its round, open shapes suit the flowing lines.
    juce::Font make (float height, const char* style) { return juce::FontOptions ("Avenir Next", style, height); }
    const char* const textStyle = "Medium";
    const char* const strongStyle = "Demi Bold";
   #else
    juce::Font make (float height, const char* style) { return juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), style, height); }
    const char* const textStyle = "Regular";
    const char* const strongStyle = "Bold";
   #endif
}

juce::Font text (float height)   { return make (height, textStyle); }
juce::Font strong (float height) { return make (height, strongStyle); }

} // namespace theme

FlowLookAndFeel::FlowLookAndFeel()
    : juce::LookAndFeel_V4 (ColourScheme { theme::deep, theme::raised, theme::raised, theme::line, theme::foam, theme::raised,
                                           theme::deep, theme::steady, theme::foam })
{
    setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
    setColour (juce::ComboBox::backgroundColourId, theme::raised);
    setColour (juce::TextEditor::backgroundColourId, theme::deep);
    setColour (juce::TextEditor::highlightColourId, theme::steady.withAlpha (0.35f));
    setColour (juce::TextEditor::highlightedTextColourId, theme::foam);
    setColour (juce::TextEditor::focusedOutlineColourId, theme::steady);
    setColour (juce::TooltipWindow::backgroundColourId, theme::raised);
    setColour (juce::TooltipWindow::textColourId, theme::foam);
    setColour (juce::AlertWindow::backgroundColourId, theme::surface);
    setColour (juce::Label::textColourId, theme::foam);
}

juce::Font FlowLookAndFeel::getTextButtonFont (juce::TextButton&, int) { return theme::text (15.0f); }
juce::Font FlowLookAndFeel::getComboBoxFont (juce::ComboBox&)          { return theme::text (15.0f); }
juce::Font FlowLookAndFeel::getPopupMenuFont()                         { return theme::text (15.0f); }
juce::Font FlowLookAndFeel::getAlertWindowTitleFont()                  { return theme::strong (18.0f); }
juce::Font FlowLookAndFeel::getAlertWindowMessageFont()                { return theme::text (15.0f); }

void FlowLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& colour, bool highlighted, bool down)
{
    // Buttons without a colour of their own stay plain text until the pointer reaches them.
    const auto area = b.getLocalBounds().toFloat();
    auto fill = colour;

    if (b.isEnabled() && (highlighted || down))
        fill = colour.isTransparent() ? theme::raised : colour.brighter (0.15f);
    if (down) fill = fill.darker (0.15f);
    if (! b.isEnabled()) fill = fill.withMultipliedAlpha (0.4f);

    g.setColour (fill);
    g.fillRoundedRectangle (area, area.getHeight() * 0.5f);
}

void FlowLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto area = juce::Rectangle<int> (width, height).toFloat();
    const auto alpha = box.isEnabled() ? 1.0f : 0.45f;
    g.setColour ((box.isMouseOver (true) && box.isEnabled() ? theme::raised.brighter (0.12f) : theme::raised).withMultipliedAlpha (alpha));
    g.fillRoundedRectangle (area, area.getHeight() * 0.5f);

    if (box.hasKeyboardFocus (true))
    {
        g.setColour (theme::steady);
        g.drawRoundedRectangle (area.reduced (0.75f), area.getHeight() * 0.5f, 1.5f);
    }

    juce::Path arrow;
    const auto x = area.getRight() - 17.0f, y = area.getCentreY();
    arrow.startNewSubPath (x - 4.0f, y - 2.0f);
    arrow.lineTo (x, y + 2.0f);
    arrow.lineTo (x + 4.0f, y - 2.0f);
    g.setColour (theme::mist.withMultipliedAlpha (alpha));
    g.strokePath (arrow, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void FlowLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (6, 1, box.getWidth() - 30, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
}

void FlowLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    g.fillAll (theme::raised);
    g.setColour (theme::line.brighter (0.2f));
    g.drawRect (0, 0, width, height);
}

void FlowLookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height, bool vertical,
                                     int thumbStart, int thumbSize, bool over, bool down)
{
    // Everything is visible, so there is nothing to scroll.
    if (thumbSize >= (vertical ? height : width) - 1)
        return;

    const auto thumb = (vertical ? juce::Rectangle<int> (x, thumbStart, width, thumbSize) : juce::Rectangle<int> (thumbStart, y, thumbSize, height)).toFloat().reduced (2.0f);
    g.setColour (over || down ? theme::mist : theme::line.brighter (0.25f));
    g.fillRoundedRectangle (thumb, std::min (thumb.getWidth(), thumb.getHeight()) * 0.5f);
}

//==============================================================================
IconButton::IconButton (const char* iconFile) { setIcon (iconFile); }

void IconButton::setIcon (const char* iconFile)
{
    for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
        if (juce::String (BinaryData::originalFilenames[i]) == iconFile)
        {
            int size = 0;
            const auto* data = BinaryData::getNamedResource (BinaryData::namedResourceList[i], size);
            icon = juce::Drawable::createFromImageData (data, static_cast<size_t> (size));
        }

    jassert (icon != nullptr);
    if (icon != nullptr) icon->replaceColour (juce::Colours::black, theme::foam);
    repaint();
}

void IconButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    getLookAndFeel().drawButtonBackground (g, *this, findColour (getToggleState() ? juce::TextButton::buttonOnColourId : juce::TextButton::buttonColourId), highlighted, down);

    constexpr float iconSize = 15.0f, gap = 8.0f;
    const auto font = theme::text (15.0f);
    const auto label = getButtonText();
    const auto labelWidth = label.isEmpty() ? 0.0f : juce::GlyphArrangement::getStringWidth (font, label) + 2.0f;
    const auto alpha = isEnabled() ? 1.0f : 0.4f;

    auto content = getLocalBounds().toFloat().withSizeKeepingCentre (iconSize + (label.isEmpty() ? 0.0f : gap + labelWidth), static_cast<float> (getHeight()));
    const auto iconArea = content.removeFromLeft (iconSize).withSizeKeepingCentre (iconSize, iconSize);

    if (icon != nullptr)
    {
        const auto drawn = icon->createCopy();
        if (getToggleState()) drawn->replaceColour (theme::foam, theme::deep);
        drawn->drawWithin (g, iconArea, juce::RectanglePlacement::centred, alpha * 0.85f);
    }

    g.setColour (theme::foam.withAlpha (alpha));
    g.setFont (font);
    g.drawText (label, content.withTrimmedLeft (gap), juce::Justification::centredLeft, false);
}

//==============================================================================
void RecordButton::setEnergy (float e)
{
    if (std::abs (e - energy) > 0.01f)
    {
        energy = e;
        repaint();
    }
}

void RecordButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto area = getLocalBounds().toFloat();
    const auto centre = area.getCentre();
    const auto radius = area.getWidth() * 0.5f;
    const auto circle = [&] (float r) { return juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (centre); };

    // The halo answers the keyboard while recording.
    g.setColour (theme::record.withAlpha (getToggleState() ? 0.18f + 0.45f * energy : highlighted ? 0.28f : 0.16f));
    g.fillEllipse (circle (getToggleState() ? radius * (0.84f + 0.16f * energy) : radius * 0.92f));

    g.setColour (down ? theme::record.darker (0.2f) : theme::record);

    if (getToggleState())
        g.fillRoundedRectangle (circle (radius * 0.34f), 4.0f);
    else
        g.fillEllipse (circle (radius * 0.56f));
}
