#include "note.h"

#include <bitset>
#include <cmath>

#include "data.h"
#include "log.h"
#include "midi.h"

void note::findSize(const set<pair<int, int>, tickCmp>& tickSet) {
  auto it = tickSet.lower_bound(make_pair(tickDuration, 0));

  // logQ(tickDuration, "map to notevalue", it->second, "- eighth:", NOTE_8);
  // anything longer than the largest value clamps to it
  type = it != tickSet.end() ? it->second : NOTE_LARGE;
}

bool note::hasDot() const {
  switch (type) {
    case NOTE_WHOLE_DOT:
    case NOTE_HALF_DOT:
    case NOTE_QUARTER_DOT:
    case NOTE_8_DOT:
    case NOTE_16_DOT:
      return true;
    default:
      return false;
  }
}
