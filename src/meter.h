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

struct bar_start {
  int meter = 0;         // of the bars before, 0 for none
  bool goes_on = false;  // whether the first bar follows them without a silence
};

// finds the bars that fit notes best, in three or four beats, where the first can begin ahead of them, and
// later ones likely fall in line with a bar found before, and how far they lead over any others
vector<bar> find_bars(const vector<beat_note>& notes, const bar_start& start = {}, const bar& before = {},
                      double* lead = nullptr);

// whether bars of three beats are felt in two halves instead, unless about as much as before
bool are_in_two(const vector<beat_note>& notes, const vector<bar>& bars, bool before);

// how long the bar from a beat on is, less than two beats only for an upbeat
int find_bar_beats(const vector<bar>& bars, int begin);
