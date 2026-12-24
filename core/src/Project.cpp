#include "flow/Project.h"

namespace flow
{

Project::Project (std::vector<MidiEvent> events, Interpretation interpretation)
    : Project (std::move (events), Parts { { {}, {}, std::move (interpretation) } })
{
}

Project::Project (std::vector<MidiEvent> events, Parts parts)
    : recorded (std::move (events)), derivedNotes (extractNotes (recorded)), current (std::move (parts))
{
}

void Project::edit (Parts next)
{
    if (next == current)
        return;

    undoStack.push_back (std::move (current));
    if (undoStack.size() > 200) undoStack.erase (undoStack.begin());
    redoStack.clear();
    current = std::move (next);
}

void Project::replaceParts (Parts next) { current = std::move (next); }

bool Project::undo()
{
    if (undoStack.empty()) return false;
    redoStack.push_back (std::move (current));
    current = std::move (undoStack.back());
    undoStack.pop_back();
    return true;
}

bool Project::redo()
{
    if (redoStack.empty()) return false;
    undoStack.push_back (std::move (current));
    current = std::move (redoStack.back());
    redoStack.pop_back();
    return true;
}

} // namespace flow
