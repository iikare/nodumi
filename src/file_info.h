#pragma once

#include <array>
#include <string>
#include <vector>

#include "box.h"
#include "data.h"

using std::string;
using std::vector;

// figures and charts about the open file or live input
class file_info {
 public:
  // for when the notes change
  void reset() { counted = -1; }
  void render(const rect& area);

 private:
  struct part {
    int count = 0;
    int lowest = 0;
    int highest = 0;
  };

  void count_notes();
  // label and value, first those of the left column
  vector<std::array<string, 2>> make_facts() const;
  void draw_pitches(const rect& area) const;
  void draw_parts(const rect& area) const;

  int counted = -1;
  part all;
  vector<part> parts;
  std::array<int, TONIC_COUNT> pitches = {};
  int softest = 0;
  int loudest = 0;
  double mean_velocity = 0;
  double mean_length = 0;  // seconds
  double end = 0;          // seconds
  int most_sounding = 0;
  int most_per_second = 0;
};
