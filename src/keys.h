#pragma once

#include <array>
#include <vector>

#include "data.h"

using std::vector;

// how often each pitch is struck in a measure, from c
using pitch_counts = std::array<int, TONIC_COUNT>;

// sharps of the keys that can be found, where fewer than none are flats
inline constexpr int least_sharps = -6;
inline constexpr int most_sharps = 6;
inline constexpr int key_count = most_sharps - least_sharps + 1;
using key_scores = std::array<double, key_count>;

// follows the key of notes played live, which only changes once another has fitted better for long enough
class key_tracker {
 public:
  void start();
  void add_measure(const pitch_counts& counts);
  int find_key() const;
  bool is_known() const { return is_found; }

 private:
  key_scores leads = {};  // over the key so far
  int current = -least_sharps;
  double heard = 0;
  bool is_found = false;
};

// the key of each measure of a file
vector<int> find_keys(const vector<pitch_counts>& measures);
