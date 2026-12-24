#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_basics/juce_gui_basics.h>

/** A window that lists every message from every connected MIDI device, newest first, before
    FlowLive does anything with it. Destroying the window closes the devices again. */
std::unique_ptr<juce::DocumentWindow> openMidiMonitor (juce::Component& beside, std::function<void()> onClose);
