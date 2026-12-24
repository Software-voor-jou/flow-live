#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/** Colours, type and control drawing. The idea: tempo is a current. Slow water is blue, fast
    water turns honey, and everything played takes on the colour of the tempo it was played in. */
namespace theme
{
    inline const juce::Colour deep { 0xff10242b }, surface { 0xff17323a }, raised { 0xff22444d }, line { 0xff2b4f59 },
                              foam { 0xffe6f0ea }, mist { 0xff93afae }, record { 0xffff6b5a },
                              slow { 0xff3e9bd6 }, steady { 0xff5fd6c0 }, fast { 0xffffc46b };

    /** 0 = slowest, 1 = fastest. */
    juce::Colour current (double position);

    juce::Font text (float height);
    juce::Font strong (float height);
}

class FlowLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    FlowLookAndFeel();

    juce::Font getTextButtonFont (juce::TextButton&, int) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Font getPopupMenuFont() override;
    juce::Font getAlertWindowTitleFont() override;
    juce::Font getAlertWindowMessageFont() override;

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
    void drawComboBox (juce::Graphics&, int width, int height, bool, int, int, int, int, juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int x, int y, int width, int height, bool vertical,
                        int thumbStart, int thumbSize, bool over, bool down) override;
};

/** A button with an icon and, unless its text is empty, a label. `iconFile` is a name from assets/icons. */
class IconButton final : public juce::TextButton
{
public:
    explicit IconButton (const char* iconFile);
    void setIcon (const char* iconFile);

private:
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;
    std::unique_ptr<juce::Drawable> icon;
};

/** The one control that matters while playing. */
class RecordButton final : public juce::Button
{
public:
    RecordButton() : juce::Button ("Record") {}
    void setEnergy (float);

private:
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;
    float energy = 0.0f;
};
