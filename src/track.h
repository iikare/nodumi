#pragma once

#include <limits>
#include <map>
#include <vector>

#include "line.h"
#include "log.h"
#include "note.h"

using std::vector;

class trackController {
 public:
  trackController() {
    n_vec = nullptr;
    note_idx = {};
    noteCount = 0;
    noteSum = 0;
  }

  void setNoteVector(vector<note>* vec) { n_vec = vec; };
  void insert(unsigned int n);
  void remove(unsigned int n);
  void reset();
  int getNoteCount() const { return noteCount; }
  double getAverageY() const { return static_cast<double>(noteSum) / noteCount; }

  // joins notes from a time on to those before them; returns when the first line that can differ starts
  double build_lines(double from = std::numeric_limits<double>::lowest());

  friend class midi;

 private:
  // how many notes back a line can start
  static constexpr int most_back = 48;

  // notes are named by their place in note_idx
  const note& get_note(int i) const { return (*n_vec)[note_idx[i]]; }
  double find_end(int i) const {
    const note& n = get_note(i);
    return n.isOn ? std::numeric_limits<double>::max() : n.x + n.duration;
  }

  void find_chords(int first);
  // usual time between chords after one that starts at a note, which rests change slowly
  double find_pace(int first) const;
  double find_silence(int a, int b) const;
  bool can_link(int a, int b) const;
  // how unlike a voice it is to go from one note to another
  double find_cost(int a, int b) const;
  // whether a line between two notes would cross another
  bool is_crossing(int a, int b) const;
  // adds a note to a voice, where links to notes before first are kept
  void link_note(int added, int first);
  // joins what is left by wider leaps
  void link_leaps(int first);
  // nearest note of the same chord and length that has a link
  int find_neighbor(int i, const vector<int>& links) const;
  void add_lines(int first);

  vector<note>* n_vec;
  vector<unsigned int> note_idx;
  vector<lineData> lines;
  // index of the chord of each note, and the notes its voice comes from and goes to, or -1
  vector<int> chord_of;
  // number of lower notes in the chord of each note, and of all its notes
  vector<int> rank_of;
  vector<int> size_of;
  // time between chords around each note
  vector<double> pace_of;
  vector<int> previous;
  vector<int> next;
  int noteCount;
  int noteSum;
};
