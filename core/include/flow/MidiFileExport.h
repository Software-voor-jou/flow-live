#pragma once

#include "flow/Project.h"

namespace flow
{

/** Standard MIDI File, format 1, 960 ticks per quarter note: a conductor track (tempo, meter,
    markers) one MIDI track per used channel, and
    one for every layer number. Layers appear once, in the first pass of the loop, also when muted.

    The file starts on the bar line at or before the first event, so silence before the
    performance is not exported. Every part starts on a bar line with its own meter and tempo. Event order is kept. Notes still held at the end of the take get
    a note-off in the file only. Returns an empty vector when there is nothing to export. */
std::vector<std::uint8_t> exportMidiFile (const std::vector<MidiEvent>&, const Parts&);

} // namespace flow
