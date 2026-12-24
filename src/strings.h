#pragma once

#include "box.h"
#include "scene.h"
#include "view.h"

// maps song time to places in a view
struct time_axis {
  double left;  // of time 0
  double zoom;
  double now;

  double find_place(double time) const { return left + time * zoom; }
  double find_time(double place) const { return (place - left) / zoom; }
};

// returns the note under the pointer, or -1; mouse is a position in the view
int draw_strings(const note_scene& scene, const roll_view& view, const time_axis& axis, const point& mouse,
                 bool resonance);
