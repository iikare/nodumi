#include "turn.h"

#include <algorithm>

#include "define.h"

turn_map::turn_map() : measures(ctr.getStream().measureMap) {}

double turn_map::get_start(int measure) const {
  return measure < static_cast<int>(measures.size()) ? measures[measure].getLocation() : find_end();
}

double turn_map::find_turn(double time) const {
  if (measures.empty()) {
    return 0;
  }
  const int measure = std::max(1, ctr.getStream().findMeasure(time)) - 1;
  const double start = get_start(measure);
  const double length = get_start(measure + 1) - start;
  // the last measure doesn't reach the next one
  constexpr double most = 1 - 1e-9;
  return measure + (length > 0 ? std::clamp((time - start) / length, 0.0, most) : 0);
}

int turn_map::count_beats(int measure) const {
  if (measure >= static_cast<int>(measures.size())) {
    return 4;
  }
  return std::max(1, measures[measure].currentTime.getTop());
}

double turn_map::find_end() const {
  if (measures.empty()) {
    return 0;
  }
  const auto& last = measures.back();
  return last.beats.empty() ? ctr.getLastTime() : last.beats.back();
}
