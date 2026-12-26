#pragma once

#include <cstddef>

#include "box.h"
#include "scene.h"
#include "turn.h"

struct orbit_style {
  bool hand;
  bool numbers;
  // small turns on either side
  int sides;
  // least length of a turn in seconds, or 0 for one measure each
  double least_turn;
};

// a turn for each measure or for several short ones, with low keys near the center
class orbit_mode {
 public:
  // for when the notes change
  void reset() {
    ranged_count = 0;
    shown_turn = -1;
  }

  // returns the note under the pointer, or -1
  int render(const note_scene& scene, const rect& area, const point& mouse, const orbit_style& style);

 private:
  void find_range(const note_scene& scene);
  // small turns on either side, which fade to the next ones as the turn changes
  void draw_sides(const note_scene& scene, const turn_groups& turns, const rect& area, double radius,
                  int turn, const orbit_style& style);

  int lowest = 0;
  int highest = 0;
  size_t ranged_count = 0;
  int shown_turn = -1;
  int last_turn = -1;
  double fade = 1;
  double shown_least = 0;
};
