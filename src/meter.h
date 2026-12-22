#pragma once

#include <vector>

using std::vector;

// a note placed on the beat, all in beats
struct beat_note {
  double begin;
  double length;
  int key;
};

struct bar {
  int begin;
  int beats;
  int missing;  // beats that would make it whole, when it ends in silence
};

// finds the bars that fit notes best, in three or four beats, where the first can begin ahead of them, but
// likely goes on from bars of a meter when one is given, and later ones likely fall in line with a bar found
// before
vector<bar> find_bars(const vector<beat_note>& notes, int last_meter = 0, const bar& before = {});

// how long the bar from a beat on is
int find_bar_beats(const vector<bar>& bars, int begin);
