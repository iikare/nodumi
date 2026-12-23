#pragma once

#include <vector>

#include "timekey.h"
#include "tuplet.h"

using std::vector;

// a chord or note struck at one time
struct strike {
  double at;    // in 64ths from the start of the measure
  int pos = 0;  // where it is written, up to the end of the measure
  double gap = 0;  // to whatever is struck nearest to it by either hand, when that is a performance
};

struct rhythm_options {
  int grid = 1;       // shortest value to write, in 64ths
  double spread = 1;  // how far notes are usually played from where they are written, in 64ths
  bool exact = true;  // the notes come from a score, not a performance
};

// writes the strikes of one hand in a measure on the grid or in the tuplets that explain them best
vector<tuplet> find_rhythm(vector<strike>& strikes, int len, const timeSig& time, const rhythm_options& opt);
