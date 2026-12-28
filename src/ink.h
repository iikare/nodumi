#pragma once

#include <vector>

#include "box.h"
#include "color.h"
#include "gfx_types.h"

using std::vector;

// counts the pixels drawn on in any part of an area
class ink_map {
 public:
  // pixels come from the bottom row up, as gfx_controller::read_pixels returns them
  ink_map(const vector<rgba>& pixels, const rect& area, const colorRGB& paper, const colorRGB& ink);

  // in window coordinates
  int count(float x0, float y0, float x1, float y1) const;

 private:
  size_t find_place(int x, int y) const { return static_cast<size_t>(y) * (area.width + 1) + x; }

  rect area;
  vector<int> sums;  // of all pixels above and to the left
};
