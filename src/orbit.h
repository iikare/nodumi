#pragma once

#include <cstddef>

#include "box.h"
#include "scene.h"

struct orbit_style {
  bool hand;
  bool beats;
  bool numbers;
  // small measures on either side
  int sides;
};

// a turn for each measure, with low keys near the center
class orbit_mode {
 public:
  // for when the notes change
  void reset() { ranged_count = 0; }

  // returns the note under the pointer, or -1
  int render(const note_scene& scene, const rect& area, const point& mouse, const orbit_style& style);

 private:
  void find_range(const note_scene& scene);

  int lowest = 0;
  int highest = 0;
  size_t ranged_count = 0;
};
