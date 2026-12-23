#pragma once

#include <vector>

using std::vector;

struct hand_note {
  double begin;  // in quarter notes, no earlier than the note before it
  double end;
  int key;
};

// the hand of each note, 0 for the right one, split at a pitch that moves with the music
vector<char> find_hands(const vector<hand_note>& notes);
