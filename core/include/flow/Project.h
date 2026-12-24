#pragma once

#include "flow/Part.h"

namespace flow
{

/** One take, divided into parts. The recorded events cannot be changed after construction. */
class Project
{
public:
    Project() = default;
    Project (std::vector<MidiEvent> events, Interpretation);
    Project (std::vector<MidiEvent> events, Parts);

    const std::vector<MidiEvent>& events() const            { return recorded; }
    const std::vector<Note>& notes() const                  { return derivedNotes; }
    const Parts& parts() const                              { return current; }

    /** Applies a user edit that can be undone. */
    void edit (Parts);

    /** Replaces the state without an undo step, for the analysis that follows a recording. */
    void replaceParts (Parts);

    bool undo();
    bool redo();
    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }

private:
    std::vector<MidiEvent> recorded;
    std::vector<Note> derivedNotes;
    Parts current = Parts (1);
    std::vector<Parts> undoStack, redoStack;
};

} // namespace flow
