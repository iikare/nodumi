#include "lines.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "define.h"
#include "draw.h"
#include "lerp.h"
#include "wrap.h"

using std::pair;
using std::vector;

namespace {

// wider than the rings around notes
constexpr double margin = 72;

struct shown_line {
  int note;
  int next;
  vec2 from;
  vec2 to;
  bool on;  // under the now line

  float find_ratio(double place) const {
    return to.x > from.x ? std::clamp((place - from.x) / (to.x - from.x), 0.0, 1.0) : 1;
  }
  vec2 find_point(double ratio) const {
    return {static_cast<float>(std::lerp(from.x, to.x, ratio)),
            static_cast<float>(std::lerp(from.y, to.y, ratio))};
  }
};

vector<shown_line> find_shown(const roll_view& view, const time_axis& axis) {
  vector<shown_line> shown;
  const vector<lineData>& lines = ctr.getStream().getLines();
  unsigned int i = ctr.getLiveState() ? 0 : ctr.getStream().find_first_line(axis.find_time(-margin));
  for (; i < lines.size(); i++) {
    const lineData& line = lines[i];
    const float left = axis.find_place(line.x_l);
    const float right = line.in_progress ? axis.now : axis.find_place(line.x_r);
    if (left > view.get_length() + margin) {
      break;
    }
    if (right < -margin) {
      continue;
    }
    shown.push_back({static_cast<int>(line.idx),
                     line.next,
                     {left, static_cast<float>(view.find_line(line.y_l))},
                     {right, static_cast<float>(view.find_line(line.y_r))},
                     left <= axis.now && (line.in_progress || right > axis.now)});
  }
  return shown;
}

int find_hovered(const vector<shown_line>& lines, const point& mouse, bool curved) {
  int hovered = -1;
  for (const shown_line& line : lines) {
    if (is_near_line(mouse, line.from, line.to, curved)) {
      hovered = line.note;
    }
  }
  return hovered;
}

// even silent notes keep some of their color
colorRGB find_shade(const note_scene& scene, int note, double lit, bool swapped) {
  return colorLERP(scene.get_color(note, swapped), scene.get_color(note, !swapped), 0.5 + 0.5 * lit);
}

// colors along a line, between the notes at both ends and between silent and sounding
class line_colors {
 public:
  line_colors(const note_scene& scene, const shown_line& line, bool swapped)
      : silent(find_shade(scene, line.note, 0, swapped)),
        lit(find_shade(scene, line.note, 1, swapped)),
        is_even(line.next == -1 || scene.find_color(line.next) == scene.find_color(line.note)) {
    if (!is_even) {
      next_silent = find_shade(scene, line.next, 0, swapped);
      next_lit = find_shade(scene, line.next, 1, swapped);
    }
  }

  colorRGB find(double ratio, double light) const {
    const colorRGB col = find_light(silent, lit, light);
    return is_even ? col : colorLERP(col, find_light(next_silent, next_lit, light), ratio);
  }

 private:
  static colorRGB find_light(const colorRGB& from, const colorRGB& to, double light) {
    return light <= 0 ? from : light >= 1 ? to : colorLERP(from, to, light);
  }

  colorRGB silent;
  colorRGB lit;
  bool is_even;
  colorRGB next_silent;
  colorRGB next_lit;
};

float find_radius(const note& n, double zoom) { return 2.2 + 0.55 * std::log2(1 + n.duration * zoom); }

void emit(const note_scene& scene, const roll_view& view, int note, const vec2& at) {
  if (scene.is_sounding(note)) {
    const vec2 place = view.to_window(at.x, at.y);
    ctr.particle.add_emitter(
        note, {place.x, place.y, 0, 0, scene.get_color(note, true), scene.get_color(note, false)});
  }
}

template <class F>
void for_each_note(const note_scene& scene, const roll_view& view, const time_axis& axis, const F& visit) {
  for (const auto& [first, last] :
       scene.find_notes(axis.find_time(-margin), axis.find_time(view.get_length() + margin))) {
    for (int i = first; i < last; i++) {
      const vec2 at = {static_cast<float>(axis.find_place(scene.notes[i].x)),
                       static_cast<float>(view.find_line(scene.notes[i].y))};
      if (at.x > -margin && at.x < view.get_length() + margin) {
        visit(i, at);
      }
    }
  }
}

}  // namespace

int draw_lines(const note_scene& scene, const roll_view& view, const time_axis& axis, const point& mouse) {
  const vector<shown_line> lines = find_shown(view, axis);
  const int hovered = find_hovered(lines, mouse, true);
  const double length = view.get_length();

  // the played part stays lit for a while
  constexpr double lit_s = 1.8;
  const double lit_length = lit_s * UNIT_TPS * axis.zoom;
  // notes that a line leads to
  vector<int> led_to;
  for (const shown_line& line : lines) {
    led_to.push_back(line.next);
  }
  std::ranges::sort(led_to);

  vector<strip_point> core;
  vector<strip_point> band;
  const auto draw_part = [&](const shown_line& line, const line_colors& colors, double start, double end,
                             bool played) {
    if (end < start) {
      return;
    }
    // enough points for the bend, and for the light to fade evenly
    const double height = std::abs(line.to.y - line.from.y);
    const double span = std::max(1.0f, line.to.x - line.from.x);
    const double bend = std::sqrt(std::min(1.5 * height, 0.61 * std::sqrt(span * height)) / 0.2);
    const double lit_part = played ? std::max(0.0, end - std::max(start, axis.now - lit_length)) : 0;
    const int count =
        1 + std::min(24.0, bend * (end - start) / span + (lit_part > 0 ? 2 + lit_part / 24 : 0));
    const bool opens = lit_part > 0 && !std::ranges::binary_search(led_to, line.note);
    const float start_focus = axis.find_focus(start, length);
    const float end_focus = axis.find_focus(end, length);
    core.clear();
    band.clear();
    for (int i = 0; i <= count; i++) {
      const float part = static_cast<float>(i) / count;
      const double place = std::lerp(start, end, part);
      const double ratio = line.find_ratio(place);
      const float lit = lit_part > 0 ? 1 - smooth_step(axis.find_age(place) / lit_s) : 0;
      const float focus = std::lerp(start_focus, end_focus, part);
      const vec2 at = {static_cast<float>(place),
                       static_cast<float>(std::lerp(line.from.y, line.to.y, ease_cubic(ratio)))};
      const colorRGB col = colors.find(ratio, lit);
      core.push_back({at, 1.8f + 0.9f * lit, col, 255 * focus});
      if (lit_part <= 0) {
        // the glow is too faint to show fewer points
        if (i % 2 == 0 || i == count) {
          band.push_back({at, 11, col, 60 * focus});
        }
        continue;
      }
      // glows less at the ends of a phrase
      constexpr double taper = 16;
      const double from_start = opens ? (place - line.from.x) / taper : 1;
      const double from_end = line.next == -1 ? (line.to.x - place) / taper : 1;
      const float shown = std::clamp(std::min(from_start, from_end), 0.25, 1.0);
      band.push_back({at, 11 + 11 * lit * shown, col, (60 + 90 * lit) * focus * shown});
    }
    draw_gradient_strip(band, true);
    ctr.gfx.set_light(played ? scene.find_light(line.note) : 0);
    draw_gradient_strip(core);
    ctr.gfx.set_light(0);
  };

  vector<node> heads;
  for (const shown_line& line : lines) {
    const line_colors colors(scene, line, line.note == hovered);
    const double middle = std::clamp<double>(axis.now, line.from.x, std::max(line.from.x, line.to.x));
    if (middle > line.from.x || !line.on) {
      const bool played = line.from.x <= axis.now;
      draw_part(line, colors, line.from.x, played ? middle : line.to.x, played);
    }
    if (line.on) {
      draw_part(line, colors, middle, line.to.x, false);
      const double ratio = line.find_ratio(axis.now);
      const vec2 at = {static_cast<float>(axis.now),
                       static_cast<float>(std::lerp(line.from.y, line.to.y, ease_cubic(ratio)))};
      const float level = scene.find_level(line.note);
      const colorRGB col = colors.find(ratio, 1);
      const float radius = 2.4f + 2.6f * level;
      draw_halo(at, radius, col, level, scene.find_light(line.note));
      heads.push_back({at, radius, col, 1});
      emit(scene, view, line.note, at);
    }
  }
  draw_nodes(heads);
  return hovered;
}

int draw_pulses(const note_scene& scene, const roll_view& view, const time_axis& axis, const point& mouse,
                double pause_offset) {
  const vector<shown_line> lines = find_shown(view, axis);
  const int hovered = find_hovered(lines, mouse, false);
  const double length = view.get_length();
  // leaps are wider than keys are high, so pulses are as long as they would be sideways
  const double sideways = view.get_side_step() / view.get_step();

  vector<strip_point> points;
  for (const shown_line& line : lines) {
    const bool swapped = line.note == hovered;
    const line_colors colors(scene, line, swapped);
    points.clear();
    for (const vec2& end : {line.from, line.to}) {
      const double ratio = points.size();
      points.push_back({end, swapped ? 2.4f : 1.2f, colors.find(ratio, 0),
                        (swapped ? 255 : 130) * axis.find_focus(end.x, length)});
    }
    draw_gradient_strip(points);
  }

  vector<node> nodes;
  vector<node> heads;
  for (const shown_line& line : lines) {
    if (!line.on) {
      continue;
    }
    const float ratio = line.find_ratio(axis.now);
    const vec2 at = line.find_point(ratio);
    const double span = std::hypot(line.to.x - line.from.x, line.to.y - line.from.y);
    const double reach =
        span > 0 ? std::hypot(line.to.x - line.from.x, (line.to.y - line.from.y) * sideways) / span : 1;
    // the pulse leaves its note slowly, and slows down before the next one
    const auto find_end = [&](const vec2& end, int type) {
      const double share = reach * floatLERP(0, 0.5, ratio, type);
      return vec2{static_cast<float>(at.x - share * (at.x - end.x)),
                  static_cast<float>(at.y - share * (at.y - end.y))};
    };
    const vec2 back = find_end(line.from, INT_SINE);
    const vec2 front = find_end(line.to, INT_ISINE);
    const colorRGB col = line_colors(scene, line, line.note == hovered).find(ratio, 1);
    const float level = scene.find_level(line.note);
    ctr.gfx.set_light(scene.find_light(line.note));
    draw_gradient_strip({{back, 1, col, 0}, {at, 2.4f, col, 190}, {front, 3.6f, col, 255}});
    ctr.gfx.set_light(0);
    draw_halo(front, 3.4f, col, 0.35f + 0.65f * level, scene.find_light(line.note));
    heads.push_back({front, 2.4f + 1.2f * level, col, 1});
    emit(scene, view, line.note, front);
  }

  constexpr double ring_s = 0.9;
  for_each_note(scene, view, axis, [&](int i, const vec2& at) {
    const note& n = scene.notes[i];
    const bool swapped = i == hovered;
    const float level = scene.find_level(i);
    const float focus = axis.find_focus(at.x, length);
    const float lit = smooth_step(2.5 * level);
    const float radius = find_radius(n, axis.zoom) * (1 + 0.25f * level);
    const colorRGB col = find_shade(scene, i, lit, swapped);
    const bool played = at.x <= axis.now;
    nodes.push_back({at, radius, col, std::max(lit, played ? 0.45f : 0.0f), 255 * focus});
    draw_halo(at, radius, col, 0.8f * level, scene.find_light(i));

    double ratio = (scene.offset - n.x) / UNIT_TPS / ring_s;
    if (n.x < pause_offset && scene.offset >= pause_offset) {
      // rings run on for a second after a pause
      const bool stopped = !ctr.run && scene.offset == pause_offset && ctr.getPauseTime() < 1;
      ratio = stopped && ratio < 1 ? ratio + ctr.getPauseTime() : 1;
    }
    if (ratio <= 0 || ratio >= 1) {
      return;
    }
    const float grown = 1 - (1 - ratio) * (1 - ratio);
    const float left = 1 - ratio;
    const float widest = 14 + 5 * std::log2(1 + n.duration * axis.zoom);
    const float ring = std::lerp(radius, widest, grown);
    const colorRGB& on = scene.get_color(i, true);
    draw_soft_disc(at, ring, on, 70 * left);
    draw_gradient_arc(at, ring, 0.8f + 2.2f * left, 0, 1, on, 230 * left, on, 230 * left);
  });
  draw_nodes(nodes);
  draw_nodes(heads);
  return hovered;
}

int draw_loops(const note_scene& scene, const roll_view& view, const time_axis& axis, const point& mouse) {
  const vector<shown_line> lines = find_shown(view, axis);
  const int hovered = find_hovered(lines, mouse, false);
  const double length = view.get_length();
  constexpr double lit_s = 1.8;
  const auto find_lit = [&](double place) {
    return place > axis.now ? 0 : 1 - smooth_step(axis.find_age(place) / lit_s);
  };

  vector<strip_point> points;
  vector<node> heads;
  const auto find_ring = [&](int i) { return 4.5f + 1.6f * find_radius(scene.notes[i], axis.zoom); };
  for (const shown_line& line : lines) {
    const bool swapped = line.note == hovered;
    const line_colors colors(scene, line, swapped);
    // what is still to come is only hinted at
    const auto draw_part = [&](double start, double end, float thick, float alpha) {
      points.clear();
      const bool is_lit =
          line.from.x <= axis.now && find_lit(line.to.x < axis.now ? line.to.x : axis.now) > 0;
      const int steps = is_lit ? 6 : 1;
      for (int i = 0; i <= steps; i++) {
        const double ratio = std::lerp(start, end, static_cast<double>(i) / steps);
        const vec2 at = line.find_point(ratio);
        const double lit = find_lit(at.x);
        points.push_back({at, thick + static_cast<float>(lit), colors.find(ratio, lit),
                          alpha * axis.find_focus(at.x, length)});
      }
      draw_gradient_strip(points);
    };
    const float ratio = line.on ? line.find_ratio(axis.now) : line.from.x <= axis.now ? 1 : 0;
    if (ratio < 1) {
      draw_part(ratio, 1, 1.2f, swapped ? 255 : 115);
    }
    if (ratio > 0) {
      ctr.gfx.set_light(scene.find_light(line.note));
      draw_part(0, ratio, 1.8f, 230);
      ctr.gfx.set_light(0);
    }
    if (!line.on) {
      continue;
    }
    const vec2 at = line.find_point(ratio);
    const colorRGB col = colors.find(ratio, 1);
    const float level = scene.find_level(line.note);
    draw_halo(at, 3.4f, col, 0.35f + 0.65f * level, scene.find_light(line.note));
    heads.push_back({at, 2.4f + 1.2f * level, col, 1});
    emit(scene, view, line.note, at);
    if (line.next != -1) {
      // closes as the now line gets there
      const colorRGB& next = scene.get_color(line.next, true);
      draw_gradient_arc(line.to, find_ring(line.next), 2, 0, ratio, next, 40, next, 255);
    }
  }

  vector<node> nodes;
  vector<disc> rings;
  for_each_note(scene, view, axis, [&](int i, const vec2& at) {
    const bool swapped = i == hovered;
    const float level = scene.find_level(i);
    const float focus = axis.find_focus(at.x, length);
    const float lit = std::max<float>(smooth_step(2.5 * level), find_lit(at.x));
    const float radius = find_radius(scene.notes[i], axis.zoom) * (1 + 0.25f * level);
    const colorRGB col = find_shade(scene, i, lit, swapped);
    const bool played = at.x <= axis.now;
    nodes.push_back({at, radius, col, std::max(lit, played ? 0.45f : 0.0f), 255 * focus});
    draw_halo(at, radius, col, level, scene.find_light(i));
    if (played) {
      rings.push_back({at, find_ring(i) + 1, col, (110 + 145 * lit) * focus});
    }
  });
  draw_discs(rings, 1.5f);
  draw_nodes(nodes);
  draw_nodes(heads);
  return hovered;
}
