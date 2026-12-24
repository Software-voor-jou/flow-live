#include "Language.h"
#include "MainComponent.h"
#include "Theme.h"

#if JUCE_MAC
 #include "MacWindow.h"
#endif

class FlowApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override          { return false; }

    void initialise (const juce::String& commandLine) override
    {
        juce::LookAndFeel::setDefaultLookAndFeel (&look);
        language::activate (language::preferred());
        window = std::make_unique<Window>();
        open (commandLine);
    }

    void shutdown() override
    {
        window.reset();
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

    void anotherInstanceStarted (const juce::String& commandLine) override
    {
        // macOS delivers files opened from Finder here.
        window->content().leaveProject ([this, commandLine] { open (commandLine); });
    }

    void systemRequestedQuit() override
    {
        window->content().leaveProject ([] { quit(); });
    }

private:
    class Window final : public juce::DocumentWindow
    {
    public:
        Window() : DocumentWindow ("FlowLive", theme::deep, allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new MainComponent(), true);
            setResizable (true, true);
            setResizeLimits (1180, 600, 8000, 4000);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);

           #if JUCE_MAC
            blendTitleBar (getPeer()->getNativeHandle());
           #endif

            content().grabKeyboardFocus();
        }

        void closeButtonPressed() override { getInstance()->systemRequestedQuit(); }
        MainComponent& content() { return *dynamic_cast<MainComponent*> (getContentComponent()); }
    };

    void open (const juce::String& commandLine)
    {
        const auto path = commandLine.trim().unquoted();

        if (path.endsWithIgnoreCase (".flow"))
            window->content().openFile (juce::File::getCurrentWorkingDirectory().getChildFile (path));
    }

    FlowLookAndFeel look;
    std::unique_ptr<Window> window;
};

START_JUCE_APPLICATION (FlowApplication)
