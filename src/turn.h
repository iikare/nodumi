#pragma once

#include <deque>

#include "measure.h"

// time in measures, where the whole part is the index of one
class turn_map {
 public:
  turn_map();

  double get_start(int measure) const;
  double find_turn(double time) const;
  int count_beats(int measure) const;
  int get_count() const { return measures.size(); }

 private:
  double find_end() const;

  const std::deque<measureController>& measures;
};
