// Which MIDI note plays which SAMPLE pad: every pad has a note of its own (LEARN sets one and leaves the others alone).
#pragma once
#include "pad_player.h"

namespace cd {

// The pad a note plays, or -1. While the notes are still eight in a row, the next eight play the pads again (pads 9-16 of the bank).
inline int pad_for_note(const int *notes, int note)
{
    for (int k = 0; k < NPADS; ++k) if (notes[k] == note) return k;
    for (int k = 1; k < NPADS; ++k) if (notes[k] != notes[0] + k) return -1;
    const int d = note - notes[0] - NPADS;
    return d >= 0 && d < NPADS ? d : -1;
}

// Gives a pad a note. A pad that already had it takes this pad's old note, so no two pads share one.
inline void set_pad_note(int *notes, int pad, int note)
{
    if (pad < 0 || pad >= NPADS || note < 0 || note > 127) return;
    for (int k = 0; k < NPADS; ++k) if (k != pad && notes[k] == note) notes[k] = notes[pad];
    notes[pad] = note;
}

} // namespace cd
