#include "orbit.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "define.h"
#include "draw.h"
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

vec2 find_spoke(const vec2& center, double turn, double distance) {
  return {static_cast<float>(center.x + distance * std::sin(2 * M_PI * turn)),
          static_cast<float>(center.y - distance * std::cos(2 * M_PI * turn))};
}

void draw_side(const note_scene& scene, const turn_groups& turns, const key_rings& rings, int turn,
               double shown, bool numbers) {
  const vec2& center = rings.center;
  draw_gradient_arc(center, rings.radius, 1, 0, 1, ctr.bgMeasure, 90 * shown, ctr.bgMeasure, 90 * shown);
  const float thick = std::clamp(0.9 * rings.get_step(), 1.3, 4.0);
  const double left = turns.get_start(turn);
  const double right = turns.get_start(turn + 1);
  for (const auto& [first, last] : scene.find_notes(left, right)) {
    for (int i = first; i < last; i++) {
      const note& n = scene.notes[i];
      if (n.x >= right || n.x + n.duration <= left) {
        continue;
      }
      const double start = std::max(0.0, turns.find_turn(n.x) - turn);
      const double end = std::min(1.0, turns.find_turn(n.x + n.duration) - turn);
      const colorRGB& col = scene.get_color(i, false);
      draw_gradient_arc(center, rings.find_radius(n.y), thick, start, std::max(end, start + 0.01), col,
                        255 * shown, col, 255 * shown);
    }
  }
  if (numbers) {
    constexpr int label_size = 14;
    const int first = turns.get_first(turn) + 1;
    const int last = first + turns.count_measures(turn) - 1;
    const string label = std::to_string(first) + (last > first ? "-" + std::to_string(last) : "");
    draw_centered(label, center.x, center.y + rings.radius + label_size, label_size, 170 * shown);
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
  const turn_groups turns(style.least_turn);
  if (style.least_turn != shown_least) {
    shown_least = style.least_turn;
    shown_turn = -1;
  }
  const double turn = turns.find_turn(scene.offset);
  const int measure = turns.measures.find_turn(scene.offset);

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
  for (int key = 0; key <= highest; key += TONIC_COUNT) {
    if (key >= lowest) {
      const float octave = hole + (key - lowest) * rings.get_step();
      draw_gradient_arc(center, octave, 1, 0, 1, ctr.bgMeasure, 60, ctr.bgMeasure, 60);
    }
  }
  draw_gradient_arc(center, radius, 1, 0, 1, ctr.bgMeasure, 90, ctr.bgMeasure, 90);
  const int first_shown = turns.get_first(turn);
  const int measures = std::max(1, turns.count_measures(turn));
  for (int shown = first_shown; shown < first_shown + measures; shown++) {
    const double left = turns.find_place(turn, shown);
    const double right = turns.find_place(turn, shown + 1);
    const int beats = turns.measures.count_beats(shown);
    constexpr int most_with_beats = 4;
    for (int beat = 0; beat < (measures > most_with_beats ? 1 : beats); beat++) {
      const double at = std::lerp(left, right, static_cast<double>(beat) / beats);
      const vec2 inner = find_spoke(center, at, hole);
      const vec2 outer = find_spoke(center, at, radius + (beat == 0 || measures == 1 ? 6 : 0));
      const int beat_alpha = measures == 1 ? 100 : 60;
      draw_line_smooth(inner.x, inner.y, outer.x, outer.y, 1, ctr.bgMeasure, beat == 0 ? 170 : beat_alpha);
      if (!style.numbers || (measures > 1 && beat > 0)) {
        continue;
      }
      // numbers of beats, or of measures when there are several
      const vec2 label = find_spoke(center, at, radius + 16);
      const int number = measures == 1 ? beat + 1 : shown + 1;
      draw_centered(std::to_string(number), label.x, label.y, 14,
                    measures > 1 && shown == measure ? 255 : 150);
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
  if (style.numbers && turns.measures.get_count() > 0) {
    const int size = std::clamp(static_cast<int>(hole * 0.8), 14, 60);
    draw_centered(std::to_string(measure + 1), center.x, center.y, size, 255);
  }

  if (style.sides > 0 && turns.measures.get_count() > 0) {
    draw_sides(scene, turns, area, radius, turn, style);
  }
  return hovered;
}

void orbit_mode::draw_sides(const note_scene& scene, const turn_groups& turns, const rect& area,
                            double radius, int turn, const orbit_style& style) {
  constexpr double fade_s = 0.4;
  if (turn != shown_turn) {
    last_turn = shown_turn;
    shown_turn = turn;
    fade = last_turn == -1 ? 1 : 0;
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

  const vec2 center = {area.x + area.width / 2.0f, area.y + area.height / 2.0f};
  double x = radius + label_margin;
  for (int i = 1; i <= style.sides; i++) {
    const double own = side_radius * std::pow(shrink, i - 1);
    x += gap + own;
    for (const int side : {-1, 1}) {
      const key_rings rings = {{static_cast<float>(center.x + side * x), center.y}, own, lowest, highest};
      const double strength = side < 0 ? 0.75 : 1;
      const auto draw = [&](int middle, double alpha) {
        const int shown = middle + side * i;
        const int newest = ctr.getLiveState() ? middle : turns.get_count() - 1;
        if (shown >= 0 && shown <= newest && alpha > 0) {
          draw_side(scene, turns, rings, shown, strength * alpha, style.numbers);
        }
      };
      if (last_turn != -1) {
        draw(last_turn, 1 - smooth_step(fade));
      }
      draw(turn, smooth_step(fade));
    }
    x += own;
  }
}
