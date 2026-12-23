#include "rhythm.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace {

constexpr float never = 1e9f;
constexpr int step_len = 8;  // 64ths, the shortest stretch written in one way

// a stretch of a measure split into equal parts
struct tuplet_shape {
  int len;  // in 64ths
  int actual;
  int normal;
  int unit;    // written length of a part, in 64ths
  float cost;  // of using it at all
  float part_cost;
  int kind;  // shapes of one kind follow each other easily
  bool compound;
};

constexpr int kind_plain = 0;
constexpr int kind_other = 4;
constexpr int kind_count = 5;

constexpr tuplet_shape shapes[] = {
    {16, 3, 2, 8, 1.6f, 0.7f, 1, false},  {16, 6, 4, 4, 1.8f, 0.75f, 1, false},
    {32, 3, 2, 16, 2.4f, 0.7f, 1, false}, {8, 3, 2, 4, 2.2f, 0.8f, 1, false},
    {8, 6, 4, 2, 3.5f, 0.85f, 1, false},  {64, 3, 2, 32, 3.5f, 0.8f, 1, false},
    {16, 5, 4, 4, 3.2f, 1.0f, 2, false},  {32, 5, 4, 8, 3.6f, 1.0f, 2, false},
    {8, 5, 4, 2, 4.5f, 1.2f, 2, false},   {16, 7, 4, 4, 3.8f, 1.1f, 3, false},
    {32, 7, 4, 8, 4.2f, 1.1f, 3, false},  {8, 7, 4, 2, 5.0f, 1.2f, 3, false},
    {16, 9, 8, 2, 5.0f, 0.8f, 4, false},  {16, 10, 8, 2, 5.0f, 0.8f, 4, false},
    {16, 11, 8, 2, 5.4f, 0.8f, 4, false}, {16, 12, 8, 2, 5.0f, 0.8f, 4, false},
    {16, 13, 8, 2, 5.6f, 0.8f, 4, false}, {16, 14, 8, 2, 5.6f, 0.8f, 4, false},
    {16, 15, 8, 2, 5.6f, 0.8f, 4, false}, {32, 9, 8, 4, 5.2f, 0.8f, 4, false},
    {32, 10, 8, 4, 5.4f, 0.8f, 4, false}, {32, 11, 8, 4, 5.6f, 0.8f, 4, false},
    {32, 13, 8, 4, 5.8f, 0.8f, 4, false}, {32, 14, 8, 4, 5.8f, 0.8f, 4, false},
    {32, 15, 8, 4, 5.8f, 0.8f, 4, false}, {8, 3, 2, 4, 2.2f, 0.8f, 1, true},
    {8, 6, 4, 2, 3.5f, 0.85f, 1, true},   {24, 4, 3, 8, 2.6f, 0.9f, 4, true},
    {24, 5, 6, 4, 3.4f, 1.0f, 2, true},   {24, 7, 6, 4, 3.8f, 1.1f, 3, true},
};
constexpr int shape_count = std::size(shapes);

bool is_compound(const timeSig& time) {
  return time.getTop() % 3 == 0 && time.getTop() > 3 && time.getBottom() >= 8;
}

// how much a position off the beat complicates what is written, by the values needed to reach it
float find_position_cost(int pos, const timeSig& time) {
  const int unit = 64 / std::max(1, time.getBottom());
  if (is_compound(time) && unit > 0) {
    if (pos % (3 * unit) == 0) {
      return 0;
    }
    if (pos % unit == 0) {
      return 0.4f;
    }
  }
  if (pos % 16 == 0) {
    return 0;
  }
  return pos % 8 == 0 ? 0.4f : pos % 4 == 0 ? 1.0f : pos % 2 == 0 ? 2.5f : 4.5f;
}

// notes far off their place are not much less likely than those a little off
float find_error_cost(double error, double spread) {
  constexpr double bend = 1.5;
  const double e = std::abs(error) / spread;
  return e <= bend ? e * e / 2 : bend * e - bend * bend / 2;
}

// places on eighths, sixteenths, and finer ones, which a performance hardly ever means for a note on its own
constexpr int level_count = 3;
constexpr double lone_gap[level_count] = {0, 10, 3.5};  // in 64ths
constexpr float lone_cost[level_count] = {0, 1, 4};

constexpr float most_crowd_cost = 8;  // for two strikes on one place

int find_level(int pos) { return pos % 8 == 0 ? 0 : pos % 4 == 0 ? 1 : 2; }

// the cheapest way to put consecutive strikes on rising places
struct placement {
  float cost[2] = {never, never};  // without and with a strike on the last place
  std::array<vector<int>, 2> places;
};

placement place_strikes(const vector<strike>& strikes, int first, int last, const vector<double>& at,
                        const vector<float>& place_cost, const vector<int>& level, bool start_taken,
                        double spread, double near) {
  const int count = last - first;
  const int place_count = at.size();
  placement result;
  if (count == 0) {
    result.cost[0] = 0;
    return result;
  }

  vector<float> best(count * place_count, never);
  vector<int> from(count * place_count, -1);
  for (int k = 0; k < count; ++k) {
    // those of a performance may share a place when too close to write apart
    const int before_strike = first + k - 1;
    const double apart = before_strike >= 0 ? strikes[first + k].at - strikes[before_strike].at : near;
    const float crowd_cost = most_crowd_cost * (apart < near ? std::pow(apart / near, 2) : 1);

    // the cheapest place for the strike before, among those up to each place
    float before = k == 0 ? 0 : never;
    int before_place = -1;
    for (int p = 0; p < place_count; ++p) {
      const strike& s = strikes[first + k];
      const float cost = place_cost[p] + find_error_cost(s.at - at[p], spread) +
                         (s.gap >= lone_gap[level[p]] ? lone_cost[level[p]] : 0);
      const bool taken = p == 0 && start_taken;
      float total = before + cost + (taken ? crowd_cost : 0);
      int origin = before_place;
      if (k > 0) {
        const float same = best[(k - 1) * place_count + p];
        if (same + crowd_cost + cost < total) {
          total = same + crowd_cost + cost;
          origin = p;
        }
        if (same < before) {
          before = same;
          before_place = p;
        }
      }
      best[k * place_count + p] = total;
      from[k * place_count + p] = origin;
    }
  }

  const float* final_row = &best[(count - 1) * place_count];
  const int inner = std::min_element(final_row, final_row + place_count - 1) - final_row;
  for (int taken = 0; taken < 2; ++taken) {
    int place = taken ? place_count - 1 : inner;
    result.cost[taken] = final_row[place];
    result.places[taken].resize(count);
    for (int k = count - 1; k >= 0; --k) {
      result.places[taken][k] = place;
      place = from[k * place_count + place];
    }
  }
  return result;
}

// what a tuplet costs on top of its parts, for a place it reads badly with
float find_shape_penalty(const tuplet_shape& shape, const vector<int>& places) {
  constexpr float silent_start_cost = 1;  // it starts with a tie or a rest
  constexpr float halves_cost = 3;        // two triplets of half its length read better
  const auto has = [&](int place) { return std::ranges::find(places, place) != places.end(); };
  float cost = has(0) ? 0 : silent_start_cost;
  if (shape.actual == 6 && !(has(2) && has(4))) {
    cost += halves_cost;
  }
  // half as many parts of twice the length would do
  if (shape.actual > 6 && shape.actual % 2 == 0 &&
      std::ranges::all_of(places, [](int p) { return p % 2 == 0; })) {
    cost = never;
  }
  return cost;
}

// one way to reach a position of the measure
struct route {
  float cost = never;
  int from = 0;       // index of the step it comes from
  int from_kind = 0;  // and the route there
  int from_taken = 0;
  int shape = -1;  // -1 for plain values
  vector<int> places;
};

}  // namespace

vector<tuplet> find_rhythm(vector<strike>& strikes, int len, const timeSig& time, const rhythm_options& opt) {
  vector<tuplet> found;
  const int count = strikes.size();
  const int grid = std::max(1, opt.grid);
  if (count == 0) {
    return found;
  }

  // most measures of a score hold nothing but plain values
  const auto is_plain = [&](const strike& s) {
    constexpr double fit = 0.02;
    const int coarse = std::max(4, grid);
    return std::abs(s.at - std::round(s.at / coarse) * coarse) < fit;
  };
  if (opt.exact && std::ranges::all_of(strikes, is_plain)) {
    for (strike& s : strikes) {
      s.pos = std::clamp(static_cast<int>(std::lround(s.at)), 0, len) * unit_64th;
    }
    return found;
  }

  const bool compound = is_compound(time);
  const int step_count = (len + step_len - 1) / step_len;
  const auto step_at = [&](int step) { return std::min(step * step_len, len); };
  const auto first_strike = [&](int pos) {
    // everything played before the measure belongs to its start
    return pos <= 0 ? 0
                    : static_cast<int>(
                          std::ranges::lower_bound(strikes, static_cast<double>(pos), {}, &strike::at) -
                          strikes.begin());
  };

  using step_routes = std::array<std::array<route, 2>, kind_count>;
  vector<step_routes> routes(step_count + 1);
  routes[0][kind_plain][0].cost = 0;

  vector<double> at;
  vector<float> place_cost;
  vector<int> level;
  double spread = opt.spread;
  constexpr double near_share = 0.65;  // of a 16th or the grid
  const double near = opt.exact ? 0 : near_share * std::max(grid, 4);
  for (int step = 0; step < step_count; ++step) {
    const int begin = step_at(step);
    const int first = first_strike(begin);

    const auto extend = [&](int next, int shape, int kind, float cost) {
      const int last = next == step_count ? count : first_strike(step_at(next));
      for (int taken = 0; taken < 2; ++taken) {
        const auto open = [&](const std::array<route, 2>& r) { return r[taken].cost < never; };
        if (std::ranges::none_of(routes[step], open)) {
          continue;
        }
        const placement placed =
            place_strikes(strikes, first, last, at, place_cost, level, taken, spread, near);
        for (int k = 0; k < kind_count; ++k) {
          const route& before = routes[step][k][taken];
          if (before.cost >= never) {
            continue;
          }
          constexpr float follow_scale = 0.4f;
          const bool follows = shape >= 0 && k == kind && kind != kind_other;
          for (int end_taken = 0; end_taken < 2; ++end_taken) {
            route& best = routes[next][kind][end_taken];
            const float total =
                before.cost + cost * (follows ? follow_scale : 1) + placed.cost[end_taken] +
                (shape >= 0 ? find_shape_penalty(shapes[shape], placed.places[end_taken]) : 0);
            if (total < best.cost) {
              best = {total, step, k, taken, shape, placed.places[end_taken]};
            }
          }
        }
      }
    };

    const int end = step_at(step + 1);
    at.clear();
    place_cost.clear();
    level.clear();
    for (int pos = begin; pos < end; pos += grid) {
      at.push_back(pos);
      place_cost.push_back(find_position_cost(pos, time));
      level.push_back(find_level(pos));
    }
    at.push_back(end);
    place_cost.push_back(0);
    level.push_back(0);
    spread = opt.spread;
    extend(step + 1, -1, kind_plain, 0);

    for (int i = 0; i < shape_count; ++i) {
      const tuplet_shape& shape = shapes[i];
      constexpr int max_loose_parts = 7;
      if (shape.compound != compound || shape.unit < grid ||
          (!compound && begin % std::min(shape.len, 16) != 0) || begin + shape.len > len ||
          (!opt.exact && shape.actual > max_loose_parts)) {
        continue;
      }
      if (compound && shape.len == 24 && begin % 24 != 0) {
        continue;
      }
      constexpr float across_cost = 1.5f;
      const float across = begin % shape.len != 0 ? across_cost : 0;
      // enough of the parts must be played to tell
      const int shape_end = begin + shape.len;
      const double part = static_cast<double>(shape.len) / shape.actual;
      const int inner = first_strike(shape_end) - first;
      const int inside = std::count_if(
          strikes.begin() + first, strikes.begin() + first + inner,
          [&](const strike& s) { return s.at > begin + part / 2 && s.at < shape_end - part / 2; });
      const int least = shape.actual > max_loose_parts ? shape.actual - 3 : (shape.actual - 1) / 2;
      if (inside < std::max(1, least)) {
        continue;
      }

      at.clear();
      place_cost.clear();
      for (int p = 0; p <= shape.actual; ++p) {
        at.push_back(begin + p * part);
        place_cost.push_back(p == 0 || p == shape.actual ? 0 : shape.part_cost);
      }
      level.assign(at.size(), 0);
      // a performance is less sure to mean it, most of all for the rarer ones
      constexpr float loose_cost = 1.5f;
      constexpr float loose_rare_cost = 2.0f;
      const float loose = opt.exact ? 0 : loose_cost + (shape.kind > 1 ? loose_rare_cost : 0);
      // swung eighths can come early, where they would take a 32nd to write
      constexpr double swing_begin = 9.5;
      constexpr double swing_end = 11;
      constexpr double swing_spread = 1;
      constexpr float swing_cost = 1;
      const auto is_swung = [&](const strike& s) {
        return s.at >= begin + swing_begin && s.at <= begin + swing_end;
      };
      // one of a wider triplet has the next note of that soon after the beat
      constexpr double beat_near = 3;
      constexpr double beat_far = 8;
      const auto is_late = [&](const strike& s) {
        return s.at > shape_end + beat_near && s.at < shape_end + beat_far;
      };
      const auto next = strikes.begin() + first + inner;
      const bool swung = grid <= 2 && shape.len == 16 && shape.actual == 3 && inside == 1 &&
                         std::any_of(strikes.begin() + first, next, is_swung) &&
                         (next == strikes.end() || !is_late(*next));
      spread = swung ? std::max(swing_spread, opt.spread) : opt.spread;
      extend(step + shape.len / step_len, i, shape.kind, swung ? swing_cost : shape.cost + loose + across);
    }
  }

  // follow the cheapest route back from the end
  int kind = 0;
  int taken = 0;
  for (int k = 0; k < kind_count; ++k) {
    for (int t = 0; t < 2; ++t) {
      if (routes[step_count][k][t].cost < routes[step_count][kind][taken].cost) {
        kind = k;
        taken = t;
      }
    }
  }
  int last = count;
  for (int step = step_count; step > 0;) {
    const route& r = routes[step][kind][taken];
    const int begin = step_at(r.from);
    const int first = last - static_cast<int>(r.places.size());
    const bool plain = r.shape < 0;
    bool inside = false;
    for (int k = first; k < last; ++k) {
      const int place = r.places[k - first];
      if (plain) {
        strikes[k].pos = std::min(begin + place * grid, step_at(step)) * unit_64th;
      }
      else {
        const tuplet_shape& shape = shapes[r.shape];
        strikes[k].pos =
            begin * unit_64th + static_cast<int64_t>(shape.len) * unit_64th * place / shape.actual;
        inside |= place > 0 && place < shape.actual;
      }
    }
    if (inside) {
      const tuplet_shape& shape = shapes[r.shape];
      found.push_back(
          {begin * unit_64th, shape.len * unit_64th, shape.actual, shape.normal, shape.unit * unit_64th, 0});
    }
    last = first;
    kind = r.from_kind;
    taken = r.from_taken;
    step = r.from;
  }
  std::ranges::reverse(found);
  return found;
}
