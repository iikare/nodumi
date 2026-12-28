#pragma once

#include <vector>

using std::vector;

// a note as it was struck
struct loud_note {
  int tick;
  int velocity;
};

struct dynamic_mark {
  int tick;
  int level;  // from ppp to fff
};

// the dynamics that fit how hard notes were struck, on the scale of MuseScore; strikes and bars are in time
// order
vector<dynamic_mark> find_dynamics(const vector<loud_note>& strikes, const vector<int>& bars, int tpq,
                                   bool is_played);
