#pragma once

#include <string>
#include <vector>

#include "build_target.h"
#include "color.h"
#include "wrap.h"

struct node {
  vec2 at;
  float radius;
  colorRGB col;
  float fill;  // from see-through to solid
  float alpha = 255;
};
// discs with a sharp rim, which hide what is behind them
void draw_nodes(const vector<node>& nodes);
// soft light behind a node, stronger with level
void draw_halo(const vec2& center, float radius, const colorRGB& col, float level, float light);

// a letter and an optional accidental around a point
void draw_key_name(const string& name, const vec2& center, int size, const colorRGB& col,
                   unsigned char alpha);

// whether a point is within a few pixels of a straight line, or of a curve that eases between its ends
bool is_near_line(const point& at, const vec2& from, const vec2& to, bool curved);

// a label around a point, in the color of labels
void draw_centered(const string& msg, double x, double y, int size, float alpha);

void drawNoteLabel(string label, int x, int y, int size, int sym_size, const colorRGB& col);
