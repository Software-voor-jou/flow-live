#pragma once

#include "flow/Project.h"

#include <juce_core/juce_core.h>

/** Reads and writes .flow files: JSON with an explicit schema version (docs/project-format.md). */
namespace flow::storage
{

inline constexpr int schemaVersion = 3;

juce::String toJson (const Project&);

/** Leaves `destination` untouched unless the whole document is valid. */
juce::Result fromJson (const juce::String&, Project& destination);

/** Writes to a temporary file first, so a failed save never damages an existing project. */
juce::Result save (const Project&, const juce::File&);
juce::Result load (const juce::File&, Project& destination);

} // namespace flow::storage
