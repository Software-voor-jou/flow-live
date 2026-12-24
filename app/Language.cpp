#include "Language.h"

#include "Settings.h"

#include <BinaryData.h>

namespace language
{

namespace
{
    auto current = Id::english;
}

Id active() { return current; }

Id preferred()
{
    const auto saved = settings::get ("language");
    const auto code = saved.isNotEmpty() ? saved : juce::SystemStats::getDisplayLanguage();
    return code.startsWithIgnoreCase ("nl") ? Id::dutch : Id::english;
}

void activate (Id id)
{
    current = id;
    juce::LocalisedStrings::setCurrentMappings (id == Id::dutch
        ? new juce::LocalisedStrings (juce::String::fromUTF8 (BinaryData::nl_txt, BinaryData::nl_txtSize), false) : nullptr);
}

void select (Id id)
{
    activate (id);
    settings::set ("language", id == Id::dutch ? "nl" : "en");
}

} // namespace language
