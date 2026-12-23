#pragma once

#include <vector>

#include "note.h"

using std::vector;

// the track of each note from the first one given on, 0 for the left hand and 1 for the right, as part of all
// notes in the order they were played
vector<int> find_hand_tracks(const vector<note>& notes, int first = 0);
