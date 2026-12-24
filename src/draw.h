#pragma once

#include <string>

#include "build_target.h"
#include "color.h"
#include "wrap.h"

// a letter and an optional accidental around a point
void draw_key_name(const string& name, const vec2& center, int size, const colorRGB& col,
                   unsigned char alpha);

// whether a point is within a few pixels of a straight line, or of the curve drawLineBezier draws
bool is_near_line(const point& at, const vec2& from, const vec2& to, bool curved);

void drawNoteLabel(string label, int x, int y, int size, int sym_size, const colorRGB& col);
