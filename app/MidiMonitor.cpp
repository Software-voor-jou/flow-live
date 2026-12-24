#include "MidiMonitor.h"

#include "Language.h"
#include "Theme.h"

namespace
{
    enum class Type { note, pedal, controller, bend, pressure, other, clock };
    constexpr int numTypes = 7;

    Type typeOf (const juce::MidiMessage& m)
    {
        if (m.isNoteOnOrOff()) return Type::note;
        if (m.isController()) return m.getControllerNumber() >= 64 && m.getControllerNumber() <= 69 ? Type::pedal : Type::controller;
        if (m.isPitchWheel()) return Type::bend;
        if (m.isAftertouch() || m.isChannelPressure()) return Type::pressure;
        return m.getRawDataSize() > 0 && m.getRawData()[0] >= 0xf8 ? Type::clock : Type::other;
    }

    juce::String nameOf (Type t)
    {
        switch (t)
        {
            case Type::note:       return tr ("Notes");
            case Type::pedal:      return tr ("Pedal");
            case Type::controller: return tr ("Controllers");
            case Type::bend:       return tr ("Pitch bend");
            case Type::pressure:   return tr ("Pressure");
            case Type::clock:      return tr ("Clock");
            case Type::other:      break;
        }

        return tr ("Other");
    }

    juce::Colour colourOf (Type t)
    {
        switch (t)
        {
            case Type::note:       return theme::steady;
            case Type::pedal:      return theme::fast;
            case Type::controller: return theme::slow;
            case Type::bend:
            case Type::pressure:   return theme::slow.interpolatedWith (theme::steady, 0.5f);
            case Type::clock:
            case Type::other:      break;
        }

        return theme::mist;
    }

    juce::String describe (const juce::MidiMessage& m)
    {
        const auto note = [&] { return juce::MidiMessage::getMidiNoteName (m.getNoteNumber(), true, true, 3) + " (" + juce::String (m.getNoteNumber()) + ")"; };

        if (m.isNoteOn())            return note() + " " + tr ("on") + ", " + tr ("velocity") + " " + juce::String (m.getVelocity());
        if (m.isNoteOff())           return note() + " " + tr ("off");
        if (m.isController() && typeOf (m) == Type::pedal)
            return (m.getControllerValue() >= 64 ? tr ("down") : tr ("up")) + ", CC " + juce::String (m.getControllerNumber()) + " = " + juce::String (m.getControllerValue());
        if (m.isController())        return tr ("Controller") + " " + juce::String (m.getControllerNumber()) + " = " + juce::String (m.getControllerValue());
        if (m.isPitchWheel())        return juce::String (m.getPitchWheelValue() - 8192);
        if (m.isAftertouch())        return note() + " " + juce::String (m.getAfterTouchValue());
        if (m.isChannelPressure())   return juce::String (m.getChannelPressureValue());
        if (m.isProgramChange())     return tr ("Program") + " " + juce::String (m.getProgramChangeNumber() + 1);
        return juce::String::toHexString (m.getRawData(), std::min (24, m.getRawDataSize()));
    }

    //==============================================================================
    class MonitorView final : public juce::Component, private juce::MidiInputCallback, private juce::ListBoxModel, private juce::Timer
    {
    public:
        MonitorView()
        {
            for (auto* c : std::initializer_list<juce::Component*> { &deviceBox, &pauseButton, &clearButton, &hint, &list }) addAndMakeVisible (c);

            for (int i = 0; i < numTypes; ++i)
            {
                auto& b = filters[static_cast<std::size_t> (i)];
                addAndMakeVisible (b);
                b.setClickingTogglesState (true);
                // Clock and active sensing arrive many times a second and hide everything else.
                b.setToggleState (static_cast<Type> (i) != Type::clock, juce::dontSendNotification);
                b.setColour (juce::TextButton::buttonColourId, theme::surface);
                b.setColour (juce::TextButton::buttonOnColourId, theme::raised);
                b.setColour (juce::TextButton::textColourOffId, theme::mist.withAlpha (0.6f));
                b.setColour (juce::TextButton::textColourOnId, theme::foam);
                b.onClick = [this] { refilter(); };
            }

            deviceBox.onChange = [this] { refilter(); };
            pauseButton.setClickingTogglesState (true);
            pauseButton.onClick = [this] { pauseButton.setButtonText (pauseButton.getToggleState() ? tr ("Continue") : tr ("Pause")); };
            pauseButton.setButtonText (tr ("Pause"));
            clearButton.setButtonText (tr ("Clear"));
            clearButton.onClick = [this] { entries.clear(); refilter(); };

            list.setModel (this);
            list.setRowHeight (26);
            list.setColour (juce::ListBox::backgroundColourId, theme::surface);
            hint.setJustificationType (juce::Justification::centred);
            hint.setFont (theme::text (15.0f));
            hint.setColour (juce::Label::textColourId, theme::mist);
            hint.setInterceptsMouseClicks (false, false);

            openDevices();
            connection = juce::MidiDeviceListConnection::make ([this] { openDevices(); });
            setSize (680, 480);
            startTimerHz (20);
        }

        ~MonitorView() override
        {
            stopTimer();
            connection.reset();
            inputs.clear();             // No callback runs after this.
            list.setModel (nullptr);
        }

    private:
        struct Entry { juce::Time time; juce::String device; juce::MidiMessage message; Type type; };
        static constexpr std::size_t maxEntries = 5000, maxWaiting = 4096;

        void openDevices()
        {
            const auto selected = deviceBox.getText();
            const auto isFirst = deviceBox.getNumItems() == 0;
            inputs.clear();
            deviceBox.clear (juce::dontSendNotification);
            deviceBox.addItem (tr ("All devices"), 1);
            juce::StringArray failed;

            for (const auto& device : juce::MidiInput::getAvailableDevices())
            {
                deviceBox.addItem (device.name, deviceBox.getNumItems() + 1);

                if (auto input = juce::MidiInput::openDevice (device.identifier, this))
                {
                    input->start();
                    inputs.push_back (std::move (input));
                }
                else failed.add (device.name);
            }

            deviceBox.setSelectedId (1, juce::dontSendNotification);
            if (! isFirst)
                for (int i = 0; i < deviceBox.getNumItems(); ++i)
                    if (deviceBox.getItemText (i) == selected) deviceBox.setSelectedItemIndex (i, juce::dontSendNotification);

            problem = failed.isEmpty() ? juce::String() : tr ("Cannot open") + ": " + failed.joinIntoString (", ");
            refilter();
        }

        /** Runs on a MIDI thread of its own for each device. */
        void handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& message) override
        {
            const juce::ScopedLock lock (waitingLock);
            if (waiting.size() < maxWaiting) waiting.push_back ({ juce::Time::getCurrentTime(), source != nullptr ? source->getName() : juce::String(), message, typeOf (message) });
        }

        bool isShown (const Entry& e) const
        {
            return filters[static_cast<std::size_t> (e.type)].getToggleState() && isFromSelected (e);
        }

        bool isFromSelected (const Entry& e) const { return deviceBox.getSelectedId() <= 1 || e.device == deviceBox.getText(); }

        void timerCallback() override
        {
            std::vector<Entry> arrived;
            {
                const juce::ScopedLock lock (waitingLock);
                arrived.swap (waiting);
            }

            if (arrived.empty() || pauseButton.getToggleState()) return;
            for (auto& e : arrived) entries.push_back (std::move (e));
            if (entries.size() > maxEntries) entries.erase (entries.begin(), entries.end() - static_cast<std::ptrdiff_t> (maxEntries));
            refilter();
        }

        void refilter()
        {
            shown.clear();
            std::array<int, numTypes> counts {};

            for (std::size_t i = entries.size(); i-- > 0;)
            {
                if (isFromSelected (entries[i])) ++counts[static_cast<std::size_t> (entries[i].type)];
                if (isShown (entries[i])) shown.push_back (i);
            }

            // The counts also answer the question whether, say, the pedal arrives at all.
            for (int i = 0; i < numTypes; ++i)
                filters[static_cast<std::size_t> (i)].setButtonText (nameOf (static_cast<Type> (i)) + " " + juce::String (counts[static_cast<std::size_t> (i)]));

            hint.setText (problem.isNotEmpty() ? problem : deviceBox.getNumItems() <= 1 ? tr ("No MIDI devices connected") : tr ("Play something, press the pedal or turn a knob."), juce::dontSendNotification);
            hint.setVisible (shown.empty());
            list.updateContent();
            list.repaint();
        }

        int getNumRows() override { return static_cast<int> (shown.size()); }

        void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool) override
        {
            if (! juce::isPositiveAndBelow (row, getNumRows())) return;
            const auto& e = entries[shown[static_cast<std::size_t> (row)]];
            auto area = juce::Rectangle<int> (width, height).reduced (12, 0);
            const auto cell = [&] (const juce::String& text, int w, juce::Colour colour)
            {
                g.setColour (colour);
                g.drawText (text, area.removeFromLeft (w).withTrimmedRight (8), juce::Justification::centredLeft, true);
            };

            g.setFont (theme::text (14.0f));
            cell (e.time.formatted ("%H:%M:%S") + "." + juce::String (e.time.getMilliseconds()).paddedLeft ('0', 3), 104, theme::mist);
            cell (e.device, 150, theme::mist);
            cell (nameOf (e.type), 96, colourOf (e.type));
            cell (e.message.getChannel() > 0 ? tr ("channel") + " " + juce::String (e.message.getChannel()) : juce::String(), 82, theme::mist);
            cell (describe (e.message), area.getWidth(), theme::foam);
        }

        void paint (juce::Graphics& g) override { g.fillAll (theme::deep); }

        void resized() override
        {
            auto area = getLocalBounds().reduced (14);
            auto top = area.removeFromTop (32);
            deviceBox.setBounds (top.removeFromLeft (240));
            clearButton.setBounds (top.removeFromRight (90));
            top.removeFromRight (6);
            pauseButton.setBounds (top.removeFromRight (100));
            area.removeFromTop (8);
            auto row = area.removeFromTop (28);
            const auto width = (row.getWidth() - (numTypes - 1) * 5) / numTypes;
            for (auto& b : filters) { b.setBounds (row.removeFromLeft (width)); row.removeFromLeft (5); }
            area.removeFromTop (8);
            list.setBounds (area);
            hint.setBounds (area);
        }

        juce::ComboBox deviceBox;
        std::array<juce::TextButton, numTypes> filters;
        juce::TextButton pauseButton, clearButton;
        juce::ListBox list;
        juce::Label hint;
        juce::String problem;

        std::vector<Entry> entries;             ///< Oldest first.
        std::vector<std::size_t> shown;         ///< Indices into `entries`, newest first.
        juce::CriticalSection waitingLock;
        std::vector<Entry> waiting;
        std::vector<std::unique_ptr<juce::MidiInput>> inputs;
        juce::MidiDeviceListConnection connection;
    };

    class MonitorWindow final : public juce::DocumentWindow
    {
    public:
        MonitorWindow (juce::Component& beside, std::function<void()> close)
            : juce::DocumentWindow (tr ("MIDI monitor"), theme::deep, juce::DocumentWindow::closeButton), onClose (std::move (close))
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new MonitorView(), true);
            setResizable (true, false);
            setResizeLimits (620, 300, 1600, 1400);
            centreAroundComponent (&beside, getWidth(), getHeight());
            setVisible (true);
        }

        /** The window is destroyed by this, so not from within its own callback. */
        void closeButtonPressed() override { juce::MessageManager::callAsync (onClose); }

    private:
        std::function<void()> onClose;
    };
}

std::unique_ptr<juce::DocumentWindow> openMidiMonitor (juce::Component& beside, std::function<void()> onClose)
{
    return std::make_unique<MonitorWindow> (beside, std::move (onClose));
}
