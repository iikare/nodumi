#include "note.h"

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
