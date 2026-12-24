#include "strings.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

#include "define.h"
#include "lerp.h"
#include "wrap.h"

using std::pair;
using std::vector;

namespace {

// how long a struck string takes to reach its full swing, and to stop
constexpr double attack_s = 0.03;
constexpr double release_s = 0.16;
// swings below this many pixels look still
constexpr double least_swing = 0.08;
// of the loudest note, for quiet notes to stay visible
constexpr double least_velocity = 0.2;
// a string is quiet after this long
constexpr double longest_swing = 6 * UNIT_TPS;

struct struck_note {
  int index;
  double gain;
  bool own;  // its own string rather than a related one
};

double find_end(const note& n) { return n.x + std::max(n.duration, n.ring); }

// how much a string slows down per second
double find_decay(int key) {
  return 0.6 + 1.6 * std::clamp((key - MIN_NOTE_IDX) / static_cast<double>(NOTE_RANGE), 0.0, 1.0);
}

// swing of a string at even steps, with the note behind most of it
class string_trace {
 public:
  void start(double first, double step, int count) {
    this->first = first;
    this->step = step;
    swings.assign(count, 0);
    leaders.assign(count, -1);
    strongest.assign(count, 0);
  }

  void add(const note_scene& scene, const time_axis& axis, const struck_note& struck, double loudest) {
    const note& n = scene.notes[struck.index];
    const double span = step / axis.zoom / UNIT_TPS;
    const double start = axis.find_time(first);
    const double end = find_end(n);
    const double decay = find_decay(n.y);
    int i = std::max(0, static_cast<int>(std::ceil((axis.find_place(n.x) - first) / step)));
    double elapsed = (start - n.x) / UNIT_TPS + i * span;
    const double length = (end - n.x) / UNIT_TPS;
    const double strength = std::pow(std::clamp(n.velocity / loudest, least_velocity, 1.0), 1.8);
    // stopped before the first step
    const double stopped = n.isOn ? 0 : std::max(0.0, elapsed - length);
    double swing = struck.gain * strength * std::exp(-decay * elapsed - stopped / release_s);
    const double held_step = std::exp(-decay * span);
    const double stopped_step = std::exp(-(decay + 1 / release_s) * span);
    for (; i < static_cast<int>(swings.size()); i++) {
      const double value = swing * std::min(1.0, elapsed / attack_s);
      swings[i] += value;
      if (value > strongest[i]) {
        strongest[i] = value;
        leaders[i] = struck.index;
      }
      elapsed += span;
      swing *= !n.isOn && elapsed > length ? stopped_step : held_step;
      if (swing < 1e-3) {
        break;
      }
    }
  }

  int get_count() const { return swings.size(); }
  double get_swing(int i) const { return swings[i]; }
  int get_leader(int i) const { return leaders[i]; }

 private:
  double first = 0;
  double step = 1;
  vector<double> swings;
  vector<int> leaders;
  vector<double> strongest;
};

struct trace_point {
  vec2 at;
  colorRGB col;
  float alpha;
};

void draw_trace(const vector<trace_point>& points, float thick) {
  const int count = points.size();
  if (count < 2) {
    return;
  }
  const auto find_side = [&](int i) {
    const vec2& before = points[std::max(0, i - 1)].at;
    const vec2& after = points[std::min(count - 1, i + 1)].at;
    const float x = after.x - before.x;
    const float y = after.y - before.y;
    const float scale = thick / 2 / std::max(1e-3f, std::hypot(x, y));
    return vec2{y * scale, -x * scale};
  };
  const auto find_col = [&](int i) {
    const trace_point& p = points[i];
    return rgba{static_cast<unsigned char>(p.col.r), static_cast<unsigned char>(p.col.g),
                static_cast<unsigned char>(p.col.b), static_cast<unsigned char>(p.alpha)};
  };
  vec2 last_side = find_side(0);
  rgba last_col = find_col(0);
  for (int i = 1; i < count; i++) {
    const vec2 side = find_side(i);
    const rgba col = find_col(i);
    const vec2& from = points[i - 1].at;
    const vec2& to = points[i].at;
    ctr.gfx.solid_quad({from.x + last_side.x, from.y + last_side.y},
                       {from.x - last_side.x, from.y - last_side.y}, {to.x - side.x, to.y - side.y},
                       {to.x + side.x, to.y + side.y}, last_col, last_col, col, col);
    last_side = side;
    last_col = col;
  }
}

}  // namespace

int draw_strings(const note_scene& scene, const roll_view& view, const time_axis& axis, const point& mouse,
                 bool resonance) {
  const double row = std::abs(view.find_row(MIN_NOTE_IDX) - view.find_row(MIN_NOTE_IDX + 1));
  const double half_row = view.get_row_size() / 2;
  const auto find_rest = [&](int key) { return view.find_row(key) + half_row; };
  const double length = view.get_length();
  // the string swings on past the now line, and far enough to be seen if nothing is left of it
  const double tail = axis.now < 0.08 * length ? 0.45 * length : 36;

  for (int key = MIN_NOTE_IDX; key <= MAX_NOTE_IDX; key++) {
    drawRectangle(0, std::floor(find_rest(key)), length, 1, ctr.bgMeasure, 34);
  }

  const vector<pair<int, int>> ranges =
      scene.find_notes(axis.find_time(0) - LONGEST_RING, axis.find_time(length + row));
  int hovered = -1;
  for (const auto& [first, last] : ranges) {
    for (int i = first; i < last; i++) {
      const note& n = scene.notes[i];
      if (std::abs(mouse.y - find_rest(n.y)) < std::max(5.0, row / 2) && mouse.x > axis.find_place(n.x) - 4 &&
          mouse.x < axis.find_place(find_end(n)) + 4) {
        hovered = i;
      }
    }
  }

  std::array<vector<struck_note>, KEY_COUNT> struck;
  constexpr pair<int, double> related[] = {{12, 0.26}, {19, 0.18}, {24, 0.11}};
  for (const auto& [first, last] : ranges) {
    for (int i = first; i < last; i++) {
      const note& n = scene.notes[i];
      if (n.x > scene.offset || axis.find_place(n.x + longest_swing) < 0) {
        continue;
      }
      struck[std::clamp(n.y, 0, KEY_COUNT - 1)].push_back({i, 1, true});
      for (const auto& [steps, gain] : related) {
        if (resonance && n.y + steps <= MAX_NOTE_IDX) {
          struck[n.y + steps].push_back({i, gain, false});
        }
      }
    }
  }

  const double loudest = ctr.getLiveState() ? 127 : std::max(1, ctr.getStream().velocityBounds.second);
  std::array<float, KEY_COUNT> now_swing = {};
  string_trace trace;
  vector<trace_point> points;
  for (int key = MIN_NOTE_IDX; key <= MAX_NOTE_IDX; key++) {
    if (struck[key].empty()) {
      continue;
    }
    const double wave = 34 * std::pow(2.0, -(key - MIN_NOTE_IDX) / 30.0);
    // steps end at the now line, and the wave moves along with the notes
    const double step = std::clamp(wave / 9, 0.75, 3.0);
    const int count = std::ceil(axis.now / step) + 1;
    const double start = axis.now - (count - 1) * step;
    trace.start(start, step, count);
    for (const struck_note& note : struck[key]) {
      trace.add(scene, axis, note, loudest);
    }

    const double rest = find_rest(key);
    const double most = 1.9 * row;
    const auto find_swing = [&](double swing) { return most * std::tanh(0.75 * swing); };
    const auto find_offset = [&](double place) { return std::sin(2 * M_PI * (place - axis.left) / wave); };
    const bool own = std::ranges::any_of(struck[key], &struck_note::own);
    const auto flush = [&]() {
      draw_trace(points, own ? 1.7f : 1.1f);
      points.clear();
    };
    const auto add_point = [&](double place, double swing, int leader) {
      const bool swapped = leader == hovered;
      const double settled = smooth_step((axis.now - place) / axis.zoom / (1.6 * UNIT_TPS));
      const bool is_related = scene.notes[leader].y != key;
      const float alpha = (is_related ? 110 : 255) * std::min(1.0, swing / 0.8);
      points.push_back(
          {{static_cast<float>(place), static_cast<float>(rest + swing * find_offset(place))},
           colorLERP(scene.get_color(leader, !swapped), scene.get_color(leader, swapped), 0.85 * settled),
           alpha});
    };
    for (int i = 0; i < trace.get_count(); i++) {
      const double swing = find_swing(trace.get_swing(i));
      if (swing < least_swing || trace.get_leader(i) == -1) {
        flush();
        continue;
      }
      add_point(start + i * step, swing, trace.get_leader(i));
    }
    if (!points.empty()) {
      const int leader = trace.get_leader(trace.get_count() - 1);
      const double swing = find_swing(trace.get_swing(trace.get_count() - 1));
      now_swing[key] = swing * find_offset(axis.now);
      for (double along = step; along < tail && leader != -1; along += step) {
        const double left = 1 - along / tail;
        add_point(axis.now + along, swing * left * left, leader);
      }
    }
    flush();
  }

  // what is still to come, and the notes on the now line
  for (const auto& [first, last] : ranges) {
    for (int i = first; i < last; i++) {
      const note& n = scene.notes[i];
      const bool sounding = scene.is_sounding(i);
      if (!sounding && n.x <= scene.offset) {
        continue;
      }
      const bool swapped = i == hovered;
      const colorRGB& col = scene.get_color(i, sounding != swapped);
      const float rest = find_rest(n.y);
      const float from = sounding ? axis.now : axis.find_place(n.x);
      const float until = axis.find_place(n.x + n.duration);
      const float size = std::clamp(0.4 * row, 2.5, 5.0);
      const float shift = sounding && n.y >= 0 && n.y < KEY_COUNT ? now_swing[n.y] : 0;
      ctr.gfx.set_light(scene.find_light(i));
      if (until > from) {
        draw_line_smooth(from, rest, until, rest, 1.6, col, sounding ? 120 : 200);
      }
      drawRing({from, rest + shift}, 0, sounding ? 1.45f * size : size, col);
      ctr.gfx.set_light(0);
      if (sounding) {
        const vec2 at = view.to_window(from, rest + shift);
        ctr.particle.add_emitter(i, {at.x, at.y, 0, 0, col, scene.get_color(i, sounding == swapped)});
      }
    }
  }
  return hovered;
}
