#pragma once

#include <vector>

#include "box.h"
#include "view.h"

using std::vector;

// how far down the pedal is from a point of song time on, up to 127
struct pedal_change {
  double time;
  int depth;
};

// adds a change unless the pedal stays where it is
void add_pedal_change(vector<pedal_change>& changes, double time, int depth);
int find_pedal_depth(const vector<pedal_change>& changes, double time);

// a strip from black to white the further down the pedal is, along the highest keys when notes fall and
// the lowest otherwise
void draw_pedal_strip(const vector<pedal_change>& changes, const roll_view& view, const time_axis& axis);

// how far down the pedal is in percent, next to the strip at the now line
void draw_pedal_depth(int depth, const roll_view& view, const time_axis& axis);

// the pedal mark of sheet music in a corner, in the shade of the strip, and how far down the pedal is
void draw_pedal_sign(const rect& area, int depth);
