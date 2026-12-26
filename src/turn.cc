#include "turn.h"

#include <algorithm>
#include <cmath>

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
  if (measures.empty()) {
    return 4;
  }
  const int last = measures.size() - 1;
  return std::max(1, measures[std::min(measure, last)].currentTime.getTop());
}

int turn_map::find_length(int measure) const {
  if (measures.empty()) {
    return 1;
  }
  const int last = measures.size() - 1;
  return std::max(1, measures[std::min(measure, last)].getTickLen());
}

double turn_map::find_end() const {
  if (measures.empty()) {
    return 0;
  }
  const auto& last = measures.back();
  return last.beats.empty() ? ctr.getLastTime() : last.beats.back();
}

turn_groups::turn_groups() {
  constexpr double least_s = 1.8;
  constexpr double most_s = 2.2;  // for half as many measures to do
  constexpr int most_measures = 8;
  constexpr int reach = 8;
  const int total = measures.get_count();
  const bool is_live = ctr.getLiveState();
  int count = 1;
  for (int measure = 0; measure < total; measure += count) {
    // measures to come decide, or during live input the ones before
    const int from = is_live ? std::max(0, measure - reach) : measure;
    const int to = is_live ? measure : std::min(total, measure + reach);
    if (to > from) {
      const double usual_s = (measures.get_start(to) - measures.get_start(from)) / UNIT_TPS / (to - from);
      while (count < most_measures && count * usual_s < least_s) {
        count *= 2;
      }
      while (count > 1 && count / 2 * usual_s > most_s) {
        count /= 2;
      }
    }
    firsts.push_back({measure, count});
  }
  if (firsts.empty()) {
    firsts.push_back({0, 1});
  }
}

int turn_groups::find_group(int measure) const {
  const auto next = std::ranges::upper_bound(firsts, measure, {}, &first_measure::measure);
  return std::max<int>(0, next - firsts.begin() - 1);
}

int turn_groups::get_first(int turn) const {
  return turn < get_count() ? firsts[turn].measure : measures.get_count();
}

int turn_groups::count_measures(int turn) const {
  // during live input, the rest of the last turn is yet to come
  return ctr.getLiveState() && turn < get_count() ? firsts[turn].count
                                                  : get_first(turn + 1) - get_first(turn);
}

double turn_groups::get_start(int turn) const { return measures.get_start(get_first(turn)); }

double turn_groups::find_place(int turn, int measure) const {
  if (turn >= get_count()) {
    return 0;
  }
  const auto& [first, count] = firsts[turn];
  double before = 0;
  double length = 0;
  for (int i = first; i < first + count; i++) {
    before += i < measure ? measures.find_length(i) : 0;
    length += measures.find_length(i);
  }
  return before / length;
}

double turn_groups::find_turn(double time) const {
  const double at = measures.find_turn(time);
  const int measure = at;
  const int turn = find_group(measure);
  return turn + std::lerp(find_place(turn, measure), find_place(turn, measure + 1), at - measure);
}
