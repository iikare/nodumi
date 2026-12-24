#pragma once

#include "box.h"
#include "scene.h"

// length of the keys of a keyboard that is as long as the notes are wide, and leaves room for them
int find_piano_depth(int length, int room, bool upright);

// draws the keyboard below the notes, or upright to the left of them, where sounding keys have the color of
// their note
void draw_piano(const note_scene& scene, const rect& area, bool upright);
