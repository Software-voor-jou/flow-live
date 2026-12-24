#pragma once

#include "AudioEngine.h"

/** Which sound you hear, how loud it and the click are, and where it comes out. */
class SoundPanel final : public juce::Component
{
public:
    explicit SoundPanel (AudioEngine&);
    ~SoundPanel() override;

    void resized() override;

private:
    void refresh();
    void report (const juce::String& problem);

    AudioEngine& engine;
    juce::WeakReference<AudioEngine> alive;     ///< The box around this panel may outlive the main window.
    std::vector<AudioEngine::Sound> sounds;
    juce::Label soundLabel, levelLabel, clickLabel, outputLabel, bufferLabel, rateLabel, delayLabel, problemLabel;
    juce::ComboBox soundBox, outputBox, bufferBox, rateBox;
    juce::TextButton editorButton;
    juce::Slider levelSlider, clickSlider;
};
