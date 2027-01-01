#pragma once

#include <vector>

#include "dynamics.h"

using std::vector;

// the notes one hand strikes together
struct struck_chord {
  int tick;
  int velocity;  // of its loudest note
  int weight;    // higher on stronger beats of the bar, 0 between beats
};

struct chord_accent {
  int softest = 0;  // velocity accented in the chord, or 0 without an accent
  int level = 0;    // velocity of the chords around an accent
};

// the accent of each chord of a hand; chords are in time order
vector<chord_accent> find_accents(const vector<struck_chord>& chords, const vector<struck_chord>& other_hand,
                                  const vector<dynamic_mark>& marks, int tpq, bool is_played);
