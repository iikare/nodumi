#include "dynamics.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

namespace {

constexpr int level_count = 8;
constexpr float level_velocity[level_count] = {16, 33, 49, 64, 80, 96, 112, 126};

// how loud the notes of one beat are
struct beat_sound {
  float beat;
  float loudness;
  bool starts_bar;
  int first;  // strikes in it
  int last;
};

// all in velocity summed over beats
struct dynamic_costs {
  float change;
  float off_bar;  // more for a change inside a bar
  float ramp;
  int least_rise;  // levels a hairpin goes through
};
constexpr dynamic_costs written_costs = {40, 8, 46, 1};
// free playing needs clearer changes
constexpr dynamic_costs played_costs = {60, 12, 90, 2};

constexpr float shortest_ramp = 2;  // in beats
constexpr float longest_ramp = 32;
constexpr float ramp_reach = 12;  // furthest its ends are from their levels

struct step {
  float cost;
  int from;   // the beat it goes on from
  int level;  // and the level there
};

vector<beat_sound> find_beats(const vector<loud_note>& strikes, const vector<int>& bars, int tpq) {
  const int early = tpq / 12;  // notes just ahead of a beat are part of it
  vector<beat_sound> beats;
  vector<int> velocities;
  size_t bar = 0;
  for (size_t first = 0, last = 0; first < strikes.size(); first = last) {
    const int tick = strikes[first].tick + early;
    while (bar + 1 < bars.size() && bars[bar + 1] <= tick) {
      ++bar;
    }
    const int start = bars.empty() ? 0 : bars[bar];
    const int index = std::max(0, tick - start) / tpq;
    int end = start + (index + 1) * tpq;
    if (bar + 1 < bars.size()) {
      end = std::min(end, bars[bar + 1]);
    }

    velocities.clear();
    for (last = first; last < strikes.size() && (last == first || strikes[last].tick + early < end); ++last) {
      velocities.push_back(strikes[last].velocity);
    }
    // the louder half, as an accompaniment is softer than the tune
    std::ranges::sort(velocities, std::greater<>());
    const int count = (velocities.size() + 1) / 2;
    float sum = 0;
    for (int i = 0; i < count; ++i) {
      sum += velocities[i];
    }
    beats.push_back({(start + index * tpq) / static_cast<float>(tpq), sum / count, index == 0,
                     static_cast<int>(first), static_cast<int>(last)});
  }
  return beats;
}

}  // namespace

vector<dynamic_mark> find_dynamics(const vector<loud_note>& strikes, const vector<int>& bars, int tpq,
                                   bool is_played) {
  const vector<beat_sound> beats = find_beats(strikes, bars, std::max(1, tpq));
  const dynamic_costs& costs = is_played ? played_costs : written_costs;
  const int count = beats.size();
  if (count == 0) {
    return {};
  }

  // the cheapest way to each level at each beat, by staying, changing at once, or along a hairpin
  const auto find_error = [&](int k, int level) {
    return std::abs(beats[k].loudness - level_velocity[level]);
  };
  vector<std::array<step, level_count>> best(count);
  for (int level = 0; level < level_count; ++level) {
    best[0][level] = {find_error(0, level), 0, level};
  }
  for (int k = 1; k < count; ++k) {
    const float change = costs.change + (beats[k].starts_bar ? 0 : costs.off_bar);
    const auto& before = best[k - 1];
    const int cheapest = std::ranges::min_element(before, {}, &step::cost) - before.begin();
    for (int level = 0; level < level_count; ++level) {
      step& s = best[k][level];
      s = {before[level].cost, k - 1, level};
      if (before[cheapest].cost + change < s.cost) {
        s = {before[cheapest].cost + change, k - 1, cheapest};
      }
      const float error = find_error(k, level);
      for (int i = k - 2; error <= ramp_reach && i >= 0; --i) {
        const float length = beats[k].beat - beats[i].beat;
        if (length > longest_ramp) {
          break;
        }
        if (length < shortest_ramp) {
          continue;
        }
        for (int from = 0; from < level_count; ++from) {
          if (std::abs(level - from) < costs.least_rise || find_error(i, from) > ramp_reach) {
            continue;
          }
          float cost = best[i][from].cost + costs.ramp;
          for (int m = i + 1; m < k && cost < s.cost; ++m) {
            const float along = (beats[m].beat - beats[i].beat) / length;
            cost +=
                std::abs(beats[m].loudness - std::lerp(level_velocity[from], level_velocity[level], along));
          }
          if (cost < s.cost) {
            s = {cost, i, from};
          }
        }
      }
      s.cost += error;
    }
  }

  // from the end back to the start
  vector<dynamic_mark> marks;
  int level = std::ranges::min_element(best[count - 1], {}, &step::cost) - best[count - 1].begin();
  for (int k = count - 1; k > 0;) {
    const step& s = best[k][level];
    if (s.level != level) {
      const bool ramp = s.from < k - 1;
      int first = beats[k].first;
      // a change inside a beat starts after the last chord closer to the level before
      for (int i = beats[k].last - 1; !ramp && i > beats[k].first; --i) {
        const float velocity = strikes[i - 1].velocity;
        if (strikes[i - 1].tick < strikes[i].tick &&
            std::abs(velocity - level_velocity[s.level]) < std::abs(velocity - level_velocity[level])) {
          first = i;
          break;
        }
      }
      marks.push_back({strikes[first].tick, level, 0});
      if (ramp) {
        marks.push_back({strikes[beats[s.from].first].tick, no_level, level > s.level ? 1 : -1});
      }
    }
    k = s.from;
    level = s.level;
  }
  marks.push_back({strikes[0].tick, level, 0});
  std::ranges::reverse(marks);

  // a hairpin that starts where a mark is belongs to it
  vector<dynamic_mark> joined;
  for (const dynamic_mark& mark : marks) {
    if (!joined.empty() && mark.level == no_level && joined.back().tick == mark.tick) {
      joined.back().slope = mark.slope;
    }
    else {
      joined.push_back(mark);
    }
  }
  return joined;
}
