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

bool is_pedal_down(const vector<pedal_span>& spans, double time);

// a strip along the lowest keys, filled while the pedal is down
void draw_pedal_strip(const vector<pedal_span>& spans, const roll_view& view, const time_axis& axis);

// the pedal mark of sheet music in a corner, lit while the pedal is down
void draw_pedal_sign(const rect& area, bool down);
