#pragma once

#include <deque>
#include <vector>

#include "measure.h"

// time in measures, where the whole part is the index of one
class turn_map {
 public:
  turn_map();

  double get_start(int measure) const;
  double find_turn(double time) const;
  int count_beats(int measure) const;
  // in ticks
  int find_length(int measure) const;
  int get_count() const { return measures.size(); }

 private:
  double find_end() const;

  const std::deque<measureController>& measures;
};

// turns of one measure each, or of 2, 4, 8, or 16 where measures are short
class turn_groups {
 public:
  // turns last at least this many seconds, or one measure each for 0
  explicit turn_groups(double least_s);

  double get_start(int turn) const;
  double find_turn(double time) const;
  int get_count() const { return firsts.size(); }

  int get_first(int turn) const;
  // measures there are in a turn
  int count_measures(int turn) const;
  // where a measure starts within its turn, from 0 to 1
  double find_place(int turn, int measure) const;

  const turn_map measures;

 private:
  struct first_measure {
    int measure;
    int count;
  };
  int find_group(int measure) const;

  std::vector<first_measure> firsts;
};
