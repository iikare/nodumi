#pragma once

#include "enum.h"
#include "note.h"

struct sheetNote {
  int displayBegin;  // from the measure start, in parts of a 64th
  int displayAcc;
  int stave;
  bool left;
  bool visible;
  bool out_of_bounds;
  int oriNote;
  int display_type;  // undotted value of this piece, which differs from the source note once split
  int dots;          // augmentation dots on this piece
  bool tie_in;       // continues the previous piece of the same note
  bool tie_out;      // continues into the next piece of the same note
  bool tie_up;
  int acc_x;         // distance left of the chord anchor to the accidental
  bool tie_outside;  // tied around the noteheads rather than between them
  int voice;  // 0 for the upper (or only) voice of the stave, 1 for the lower
  int sheet_y;   // staff position as drawn
  int octaves;   // moved by an 8va, 15ma, or 8vb line
  int arpeggio;  // the rolled chord this piece starts, or -1
  int grace_of;  // the note this grace note leads into, drawn small before it, or -1 for a note taking time
  int trill;     // the note above it that a trill changes with, or -1
  int units;     // how long this piece lasts, in parts of a 64th
  int ring_end;  // up to where the pedal holds its note, or 0
  int tuplet;    // the tuplet of the measure it is written in, or -1
  bool staccato;  // written longer than it sounds
  bool accent;    // struck harder than those around it

  bool operator==(const sheetNote& other) const = default;

  bool has_acc() const { return displayAcc >= 0 && displayAcc != ACC_NONE; }
};
