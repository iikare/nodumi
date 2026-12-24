#include "orbit.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "define.h"
#include "lerp.h"
#include "wrap.h"

using std::pair;
using std::string;
using std::vector;

namespace {

// how many turns notes take to fade
constexpr double trail_turns = 3;
constexpr double hole_share = 0.12;
constexpr int label_margin = 26;

// time in measures, where the whole part is the index of one
class turn_map {
 public:
  turn_map() : measures(ctr.getStream().measureMap) {}

  double get_start(int measure) const {
    return measure < static_cast<int>(measures.size()) ? measures[measure].getLocation() : find_end();
  }
  double find_turn(double time) const {
    if (measures.empty()) {
      return 0;
    }
    const int measure = std::max(1, ctr.getStream().findMeasure(time)) - 1;
    const double start = get_start(measure);
    const double length = get_start(measure + 1) - start;
    return measure + (length > 0 ? std::clamp((time - start) / length, 0.0, 1.0) : 0);
  }
  int count_beats(int measure) const {
    if (measure >= static_cast<int>(measures.size())) {
      return 4;
    }
    const auto& time = measures[measure].currentTime;
    return std::max(1, time.getTop());
  }
  int get_count() const { return measures.size(); }

 private:
  double find_end() const {
    if (measures.empty()) {
      return 0;
    }
    const auto& last = measures.back();
    return last.beats.empty() ? ctr.getLastTime() : last.beats.back();
  }

  const deque<measureController>& measures;
};

// where the keys go in a circle
struct key_rings {
  vec2 center;
  double radius;
  int lowest;
  int highest;

  double get_hole() const { return radius * hole_share; }
  double get_step() const { return (radius - get_hole()) / (highest - lowest + 1); }
  double find_radius(int key) const { return get_hole() + (key - lowest + 0.5) * get_step(); }
};

void draw_centered(const string& msg, double x, double y, int size, float alpha) {
  const vec2 extent = measureTextEx(msg, size);
  drawTextEx(msg, std::lround(x - extent.x / 2), std::lround(y - extent.y / 2), ctr.bgColor2, alpha, size);
}

vec2 find_spoke(const vec2& center, double turn, double distance) {
  return {static_cast<float>(center.x + distance * std::sin(2 * M_PI * turn)),
          static_cast<float>(center.y - distance * std::cos(2 * M_PI * turn))};
}

void draw_side(const note_scene& scene, const turn_map& turns, const key_rings& rings, int measure,
               double shown, bool numbers) {
  const vec2& center = rings.center;
  draw_gradient_arc(center, rings.radius, 1, 0, 1, ctr.bgMeasure, 90 * shown, ctr.bgMeasure, 90 * shown);
  const float thick = std::clamp(0.9 * rings.get_step(), 1.3, 4.0);
  const double left = turns.get_start(measure);
  const double right = turns.get_start(measure + 1);
  for (const auto& [first, last] : scene.find_notes(left, right)) {
    for (int i = first; i < last; i++) {
      const note& n = scene.notes[i];
      if (n.x >= right || n.x + n.duration <= left) {
        continue;
      }
      const double start = std::max(0.0, turns.find_turn(n.x) - measure);
      const double end = std::min(1.0, turns.find_turn(n.x + n.duration) - measure);
      const colorRGB& col = scene.get_color(i, false);
      draw_gradient_arc(center, rings.find_radius(n.y), thick, start, std::max(end, start + 0.01), col,
                        255 * shown, col, 255 * shown);
    }
  }
  if (numbers) {
    constexpr int label_size = 14;
    draw_centered(std::to_string(measure + 1), center.x, center.y + rings.radius + label_size, label_size,
                  170 * shown);
  }
}

}  // namespace

void orbit_mode::find_range(const note_scene& scene) {
  if (ctr.getLiveState() || scene.notes.empty()) {
    lowest = MIN_NOTE_IDX;
    highest = MAX_NOTE_IDX;
    ranged_count = 0;
    return;
  }
  if (ranged_count == scene.notes.size()) {
    return;
  }
  ranged_count = scene.notes.size();
  const auto [low, high] = std::ranges::minmax(scene.notes, {}, &note::y);
  // short ranges stay readable as well
  constexpr int least_range = 24;
  const int spare = std::max(0, least_range - (high.y - low.y));
  lowest = low.y - spare / 2;
  highest = high.y + spare / 2;
}

int orbit_mode::render(const note_scene& scene, const rect& area, const point& mouse,
                       const orbit_style& style) {
  find_range(scene);
  const turn_map turns;
  const double turn = turns.find_turn(scene.offset);
  const int measure = turn;

  constexpr double widest = 0.32;
  double radius = area.height / 2.0 - label_margin;
  if (style.sides > 0) {
    radius = std::min(radius, widest * area.width);
  }
  const vec2 center = {area.x + area.width / 2.0f, area.y + area.height / 2.0f};
  const key_rings rings = {center, radius, lowest, highest};
  const double hole = rings.get_hole();
  if (radius < 2 * label_margin) {
    return -1;
  }

  // octaves and beats
  if (style.beats) {
    for (int key = 0; key <= highest; key += TONIC_COUNT) {
      if (key >= lowest) {
        const float octave = hole + (key - lowest) * rings.get_step();
        draw_gradient_arc(center, octave, 1, 0, 1, ctr.bgMeasure, 60, ctr.bgMeasure, 60);
      }
    }
    draw_gradient_arc(center, radius, 1, 0, 1, ctr.bgMeasure, 90, ctr.bgMeasure, 90);
    const int beats = turns.count_beats(measure);
    for (int beat = 0; beat < beats; beat++) {
      const double at = static_cast<double>(beat) / beats;
      const vec2 inner = find_spoke(center, at, hole);
      const vec2 outer = find_spoke(center, at, radius + 6);
      draw_line_smooth(inner.x, inner.y, outer.x, outer.y, 1, ctr.bgMeasure, beat == 0 ? 170 : 100);
      if (style.numbers) {
        const vec2 label = find_spoke(center, at, radius + 16);
        draw_centered(std::to_string(beat + 1), label.x, label.y, 14, 150);
      }
    }
  }

  struct arc {
    int index;
    double start;
    double end;
  };
  vector<arc> arcs;
  const double oldest = turns.get_start(std::max(0, static_cast<int>(turn - trail_turns)));
  for (const auto& [first, last] : scene.find_notes(oldest, scene.offset)) {
    for (int i = first; i < last; i++) {
      const note& n = scene.notes[i];
      if (n.x > scene.offset || n.y < lowest || n.y > highest) {
        continue;
      }
      const double end = turns.find_turn(std::min(n.x + n.duration, scene.offset));
      const double start = std::max(turns.find_turn(n.x), end - 1);
      if (turn - end < trail_turns) {
        arcs.push_back({i, start, end});
      }
    }
  }
  // newer turns cover older ones, and notes that sound cover all others
  std::ranges::stable_sort(
      arcs, {}, [&](const arc& a) { return pair<bool, double>{scene.is_sounding(a.index), a.start}; });

  const float thick = std::clamp(1.4 * rings.get_step(), 4.0, 14.0);
  int hovered = -1;
  const double mouse_x = mouse.x - center.x;
  const double mouse_y = mouse.y - center.y;
  const double mouse_radius = std::hypot(mouse_x, mouse_y);
  if (mouse_radius < radius) {
    const double mouse_turn = std::atan2(mouse_x, -mouse_y) / (2 * M_PI);
    for (const arc& a : arcs) {
      if (std::abs(rings.find_radius(scene.notes[a.index].y) - mouse_radius) > thick / 2 + 1) {
        continue;
      }
      // the last time the hand passed the pointer before the note ended
      const double passed = a.end - (a.end - mouse_turn - std::floor(a.end - mouse_turn));
      if (passed >= a.start) {
        hovered = a.index;
      }
    }
  }

  const auto find_alpha = [&](double at) {
    return 255 * std::pow(std::max(0.0, 1 - (turn - at) / trail_turns), 1.5);
  };
  // notes dim soon after they end, so that the ones that sound stand out
  constexpr double settle_turns = 0.15;
  constexpr double settled_alpha = 0.7;
  const auto find_settled = [&](double at) { return smooth_step((turn - at) / settle_turns); };
  for (const arc& a : arcs) {
    const bool sounding = scene.is_sounding(a.index);
    const bool swapped = a.index == hovered;
    const colorRGB& on = scene.get_color(a.index, !swapped);
    const colorRGB& off = scene.get_color(a.index, swapped);
    const float at = rings.find_radius(scene.notes[a.index].y);
    ctr.gfx.set_light(scene.find_light(a.index));
    // a gap between notes that follow each other
    const double gap = std::min(1.2 / (2 * M_PI * at), (a.end - a.start) / 4);
    const double settled = sounding ? 0 : find_settled(a.end);
    if (!sounding) {
      const colorRGB col = colorLERP(on, off, settled);
      const double dim = 1 - (1 - settled_alpha) * settled;
      draw_gradient_arc(center, at, thick, a.start + gap, a.end - gap, col, dim * find_alpha(a.start), col,
                        dim * find_alpha(a.end));
      continue;
    }
    // with a core that is brightest at the hand
    const vec2 head = find_spoke(center, a.end, at);
    const colorRGB core = colorLERP(on, ctr.bgColor2, 0.75);
    draw_gradient_arc(center, at, thick * 1.6f, a.start + gap, a.end, on, 220, on, 255);
    draw_gradient_arc(center, at, thick * 0.5f, a.start + gap, a.end, core, 0, core, 255);
    drawRing(head, 0, thick * 1.2f, on);
    drawRing(head, 0, thick * 0.65f, core);
    ctr.particle.add_emitter(a.index, {head.x, head.y, 0, 0, on, off});
  }
  ctr.gfx.set_light(0);

  if (style.hand) {
    const vec2 inner = find_spoke(center, turn, hole);
    const vec2 outer = find_spoke(center, turn, radius + 6);
    draw_line_smooth(inner.x, inner.y, outer.x, outer.y, 1.5, ctr.bgNow, 220);
  }
  if (style.numbers && turns.get_count() > 0) {
    const int size = std::clamp(static_cast<int>(hole * 0.8), 14, 60);
    draw_centered(std::to_string(measure + 1), center.x, center.y, size, 255);
  }

  if (style.sides > 0 && turns.get_count() > 0) {
    draw_sides(scene, area, radius, measure, style);
  }
  return hovered;
}

void orbit_mode::draw_sides(const note_scene& scene, const rect& area, double radius, int measure,
                            const orbit_style& style) {
  constexpr double fade_s = 0.4;
  if (measure != shown_measure) {
    last_measure = shown_measure;
    shown_measure = measure;
    fade = last_measure == -1 ? 1 : 0;
  }
  else {
    fade = std::min(1.0, fade + ctr.window.get_frame_time() / fade_s);
  }

  // they shrink with distance, and spread over the room there is
  constexpr double shrink = 0.78;
  constexpr double most_share = 0.46;
  constexpr double least_gap = 14;
  constexpr double least_radius = 16;
  double total = 0;
  for (int i = 0; i < style.sides; i++) {
    total += 2 * std::pow(shrink, i);
  }
  const double room = area.width / 2.0 - radius - label_margin;
  const double side_radius = std::min(most_share * radius, (room - least_gap * (style.sides + 1)) / total);
  if (side_radius < least_radius) {
    return;
  }
  const double gap = (room - total * side_radius) / (style.sides + 1);

  const turn_map turns;
  const int newest = ctr.getLiveState() ? measure : turns.get_count() - 1;
  const vec2 center = {area.x + area.width / 2.0f, area.y + area.height / 2.0f};
  double x = radius + label_margin;
  for (int i = 1; i <= style.sides; i++) {
    const double own = side_radius * std::pow(shrink, i - 1);
    x += gap + own;
    for (const int side : {-1, 1}) {
      const key_rings rings = {{static_cast<float>(center.x + side * x), center.y}, own, lowest, highest};
      const double strength = side < 0 ? 0.75 : 1;
      const auto draw = [&](int shown, double alpha) {
        if (shown >= 0 && shown <= newest && alpha > 0) {
          draw_side(scene, turns, rings, shown, strength * alpha, style.numbers);
        }
      };
      if (last_measure != -1) {
        draw(last_measure + side * i, 1 - smooth_step(fade));
      }
      draw(measure + side * i, smooth_step(fade));
    }
    x += own;
  }
}
