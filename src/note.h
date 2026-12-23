#pragma once

#include <set>
#include <vector>

#include "data.h"
#include "enum.h"
#include "timekey.h"

using std::set;

struct tickCmp;  // for note comparison with the tick-to-length set (comparator
                 // struct)

class note {
 public:
  note() {
    number = -1;
    size = 0;
    tick = 0;
    tickDuration = 0;
    written_ticks = 0;
    track = 0;
    measure = 0;

    duration = 0;
    ring = 0;
    x = 0;

    y = 0;
    velocity = 0;

    isOn = false;
    is_drum = false;
  }

  void findSize(const set<pair<int, int>, tickCmp>& tickSet);
  bool hasDot() const;

  int number;
  int size;
  int tick;
  int tickDuration;
  int written_ticks;  // how much of it is written on the sheet
  int track;
  int measure;
  double duration;
  double ring;  // how long the pedal lets it sound, or 0 without one
  double x;
  int y;
  int velocity;
  bool isOn;
  bool is_drum;  // percussion, which has no place on the sheet

  int type = NOTE_NONE;
  int accType = ACC_NONE;
  int sheetY = MIN_STAVE_IDX;

  friend class trackController;
};
