#pragma once

#include <array>
#include <deque>
#include <vector>

#include "log.h"
#include "note.h"
#include "sheetnote.h"
#include "timekey.h"
#include "tuplet.h"

using std::deque;
using std::vector;

class measureController {
 public:
  measureController() {
    location = -1;
    number = -1;
    tick = -1;
    tickLength = 0;
    notes = {};
    timeSignatures = {};
    keySignatures = {};
    currentTime = timeSig();
    currentKey = keySig();
  }
  measureController(int num, double loc, int tk, int tkl, const timeSig& cTime, const keySig& cKey) {
    location = loc;
    number = num;
    tick = tk;
    tickLength = tkl;
    notes = {};
    timeSignatures = {};
    keySignatures = {};
    currentTime = cTime;
    currentKey = cKey;
  }

  void clear();

  double getLocation() const { return location; }
  int getNumber() const { return number; }
  int getTick() const { return tick; }
  int getTickLen() const { return tickLength; }

  void addNote(note& note);

  // persistent qualities to render
  vector<int> notes;
  vector<timeSig> timeSignatures;
  vector<keySig> keySignatures;

  double looseness = 1;  // share of the usual that notes played live fall from their place

  // notes sustained across the start or end of this measure
  vector<int> tie_in_notes;
  vector<int> tie_out_notes;

  // adjustments for sheet rendering, rebuilt from the note lists by the sheet controller
  deque<sheetNote> displayNotes;
  vector<tuplet> tuplets;
  std::array<int, 2> clefs = {CLEF_TREBLE, CLEF_BASS};  // of each stave at the start
  std::array<int, 2> last_clefs = clefs;
  std::array<int, 2> clef_turns = {};  // where last_clefs start, as in sheetNote::displayBegin

  // when each beat starts and the last ends, in seconds times UNIT_TPS, only for live measures
  vector<double> beats;

  // transient qualities not present in measure itself
  timeSig currentTime;
  keySig currentKey;

 private:
  double location;
  int number;
  int tick;
  int tickLength;
};
