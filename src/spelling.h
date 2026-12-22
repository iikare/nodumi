#pragma once

#include <deque>
#include <vector>

#include "measure.h"
#include "note.h"

using std::deque;
using std::vector;

// names the pitches of notes by the harmony around them and the key signature of their measure, starting with
// the first note given, with no later note before it in time
void spell_notes(vector<note>& notes, int first, const deque<measureController>& measures);

// the accidental a key signature puts on a line, counted in steps from any c
int find_key_accidental(const keySig& key, int sheet_y);
