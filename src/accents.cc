#include "accents.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

struct accent_rules {
  float rise;        // least rise over the chords around, as a share of the velocity
  float least_rise;  // in velocity
  float spread;      // in times the usual difference between those chords
  float share;       // of them that are softer
  int most_chords;   // compared on each side
  float reach;       // furthest of them, in beats
  int longest_run;   // accents in a row
};
// notation programs play an accent about a fifth louder
constexpr accent_rules written_rules = {0.11f, 6, 3, 0.5f, 12, 8, 4};
// free playing needs clearer ones
constexpr accent_rules played_rules = {0.2f, 12, 2, 0.8f, 12, 8, 2};

constexpr int least_chords = 4;   // to compare with, from further away where a hand plays few
constexpr float far_reach = 16;   // furthest of those
constexpr float longest_run = 3;  // from first to last, in beats
constexpr float meter_reach = 16;
constexpr int meter_beats = 3;      // least strong beats that show a steady meter
constexpr float meter_loud = 0.6f;  // least share of loud chords on them
constexpr float meter_soft = 0.1f;  // and most on the others

struct surroundings {
  int count = 0;
  float level = 0;
  float spread = 0;
};

// the lowest value that at least a share of them are no higher than
float find_quantile(vector<int>& values, float share) {
  const int at = std::ceil(values.size() * share) - 1;
  std::ranges::nth_element(values, values.begin() + at);
  return values[at];
}

surroundings find_surroundings(vector<int>& velocities, float share) {
  surroundings result;
  result.count = velocities.size();
  if (velocities.empty()) {
    return result;
  }
  result.level = find_quantile(velocities, share);
  const int middle = find_quantile(velocities, 0.5f);
  for (int& velocity : velocities) {
    velocity = std::abs(velocity - middle);
  }
  result.spread = find_quantile(velocities, 0.5f);
  return result;
}

int find_level(const vector<dynamic_mark>& marks, int tick) {
  int level = no_level;
  for (const dynamic_mark& mark : marks) {
    if (mark.tick > tick) {
      break;
    }
    level = mark.level != no_level ? mark.level : level;
  }
  return level;
}

}  // namespace

vector<chord_accent> find_accents(const vector<struck_chord>& chords, const vector<struck_chord>& other_hand,
                                  const vector<dynamic_mark>& marks, int tpq, bool is_played) {
  const accent_rules& rules = is_played ? played_rules : written_rules;
  const int count = chords.size();
  const auto find_beats = [&](int from, int to) {
    return static_cast<float>(chords[to].tick - chords[from].tick) / std::max(1, tpq);
  };

  vector<chord_accent> accents(count);
  vector<int> velocities;
  for (int i = 0; i < count; ++i) {
    const int velocity = chords[i].velocity;
    const float rise = std::max(rules.rise * velocity, rules.least_rise);
    const auto is_loud = [&](int k) { return chords[k].velocity > velocity - rise; };

    // chords about as loud right beside it share its accent, unless they go on for long
    int first = i;
    int last = i;
    while (first > 0 && i - first < rules.longest_run && is_loud(first - 1)) {
      --first;
    }
    while (last + 1 < count && last - i < rules.longest_run && is_loud(last + 1)) {
      ++last;
    }
    if (last - first >= rules.longest_run || find_beats(first, last) >= longest_run) {
      continue;
    }

    const auto look_around = [&](int edge, int step) {
      velocities.clear();
      for (int k = edge + step; k >= 0 && k < count; k += step) {
        const int known = velocities.size();
        const float reach = known < least_chords ? far_reach : rules.reach;
        if (known == rules.most_chords || std::abs(find_beats(edge, k)) > reach) {
          break;
        }
        velocities.push_back(chords[k].velocity);
      }
      return find_surroundings(velocities, rules.share);
    };
    const surroundings before = look_around(first, -1);
    const surroundings after = look_around(last, 1);
    if (before.count + after.count < least_chords) {
      continue;
    }
    const float level = std::max(before.level, after.level);
    const float spread = rules.spread * std::max(before.spread, after.spread);
    if (velocity < level + std::max(rise, spread)) {
      continue;
    }

    // a dynamic mark for these chords alone says the same
    const int marked = find_level(marks, chords[i].tick);
    if (first > 0 && last + 1 < count && marked > find_level(marks, chords[first - 1].tick) &&
        marked > find_level(marks, chords[last + 1].tick)) {
      continue;
    }

    // a long note is part of a louder passage when the other hand is louder all through it
    const int begin = chords[first].tick;
    const int end = last + 1 < count ? chords[last + 1].tick : std::numeric_limits<int>::max();
    const int reach = rules.reach * tpq;
    vector<int> during;
    vector<int> around;
    for (const struck_chord& chord : other_hand) {
      if (chord.tick >= begin && chord.tick < end) {
        during.push_back(chord.velocity);
      }
      else if (chord.tick >= begin - reach && chord.tick - reach <= end) {
        around.push_back(chord.velocity);
      }
    }
    if (static_cast<int>(during.size()) > rules.longest_run && !around.empty() &&
        find_quantile(during, 0.5f) >= find_quantile(around, 0.5f) + rise) {
      continue;
    }

    // strong beats that are always louder follow the meter
    const auto follows_meter = [&](int step) {
      int loud[2] = {0, 0};
      int all[2] = {0, 0};
      for (int k = i + step; k >= 0 && k < count && std::abs(find_beats(i, k)) <= meter_reach; k += step) {
        const bool strong = chords[k].weight >= chords[i].weight;
        loud[strong] += is_loud(k);
        ++all[strong];
      }
      return all[0] > 0 && all[1] >= meter_beats && loud[1] >= meter_loud * all[1] &&
             loud[0] <= meter_soft * all[0];
    };
    if (follows_meter(-1) || follows_meter(1)) {
      continue;
    }
    accents[i] = {std::max(1, static_cast<int>(std::ceil(velocity - rise))), static_cast<int>(level)};
  }
  return accents;
}
