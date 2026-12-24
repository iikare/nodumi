#pragma once

#include <string>

#include "build_target.h"
#include "color.h"
#include "wrap.h"

// a letter and an optional accidental around a point
void draw_key_name(const string& name, const vec2& center, int size, const colorRGB& col,
                   unsigned char alpha);

void drawNoteLabel(string label, int x, int y, int size, int sym_size, const colorRGB& col);
