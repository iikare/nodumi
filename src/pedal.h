#pragma once

#include <vector>

#include "box.h"
#include "view.h"

using std::vector;

// a stretch of song time with the sustain pedal down
struct pedal_span {
  double begin;
  double end;
};

// how far down the pedal is from a point of song time on, up to 127
struct pedal_change {
  double time;
  int depth;
};

bool is_pedal_down(const vector<pedal_span>& spans, double time);

// adds a change unless the pedal stays where it is
void add_pedal_change(vector<pedal_change>& changes, double time, int depth);
int find_pedal_depth(const vector<pedal_change>& changes, double time);

// a strip along the lowest keys, filled while the pedal is down
void draw_pedal_strip(const vector<pedal_span>& spans, const roll_view& view, const time_axis& axis);

// how far down the pedal is in percent, next to the strip at the now line
void draw_pedal_depth(int depth, const roll_view& view, const time_axis& axis);

// the pedal mark of sheet music in a corner, lit while the pedal is down, and how far down it is
void draw_pedal_sign(const rect& area, bool down, int depth);
