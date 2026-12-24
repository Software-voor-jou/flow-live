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

    AudioEngine& engine;
    juce::WeakReference<AudioEngine> alive;     ///< The box around this panel may outlive the main window.
    std::vector<AudioEngine::Sound> sounds;
    juce::Label soundLabel, levelLabel, clickLabel, outputLabel, problemLabel;
    juce::ComboBox soundBox, outputBox;
    juce::TextButton editorButton;
    juce::Slider levelSlider, clickSlider;
};
