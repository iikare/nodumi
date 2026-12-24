#pragma once

#include "box.h"
#include "scene.h"

// height of a keyboard as wide as the window that leaves room for the notes
int find_piano_height(int width, int room);

// draws the keyboard, where sounding keys have the color of their note
void draw_piano(const note_scene& scene, const rect& area);
