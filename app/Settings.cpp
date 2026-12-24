#include "Settings.h"

namespace settings
{

namespace
{
    juce::PropertiesFile::Options location()
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "FlowLive";
        o.filenameSuffix = "settings";
        o.folderName = "FlowLive";
        o.osxLibrarySubFolder = "Application Support";
        return o;
    }
}

juce::String get (const juce::String& key) { return juce::PropertiesFile (location()).getValue (key); }

void set (const juce::String& key, const juce::String& value)
{
    juce::PropertiesFile file (location());
    file.setValue (key, value);
    file.saveIfNeeded();
}

juce::File folder() { return location().getDefaultFile().getParentDirectory(); }

} // namespace settings
