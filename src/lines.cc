#include "lines.h"

#include <algorithm>
#include <cmath>
#include <limits>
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
  float end;  // of its note
  bool on;    // under the now line

  float find_ratio(double place) const {
    return to.x > from.x ? std::clamp((place - from.x) / (to.x - from.x), 0.0, 1.0) : 1;
  }
  // how far a place is from where a line that leads nowhere ends, from 0 to 1
  float find_left(float place) const {
    constexpr float reach = 36;
    return next != -1 || on
               ? 1
               : std::clamp((to.x - place) / std::min(reach, 0.6f * (to.x - from.x)), 0.0f, 1.0f);
  }
  // how far a place is from both notes in the silence between them
  float find_silence(float place) const { return std::max(0.0f, std::min(place - end, to.x - place)); }
  vec2 find_point(double ratio) const {
    return {static_cast<float>(std::lerp(from.x, to.x, ratio)),
            static_cast<float>(std::lerp(from.y, to.y, ratio))};
  }
};

vector<shown_line> find_shown(const roll_view& view, const time_axis& axis) {
  vector<shown_line> shown;
  const vector<lineData>& lines = ctr.getStream().getLines();
  const auto find_end = [&](const lineData& line) {
    const note& n = ctr.getNotes()[line.idx];
    return static_cast<float>(n.isOn ? std::numeric_limits<float>::max() : axis.find_place(n.x + n.duration));
  };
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
                     find_end(line),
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

// silent notes keep most of their own color, so that sounding ones stand out
colorRGB find_shade(const note_scene& scene, int note, double lit, bool swapped) {
  constexpr double least = 0.25;
  return colorLERP(scene.get_color(note, swapped), scene.get_color(note, !swapped),
                   least + (1 - least) * lit);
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

// a plain dot for every note, a little larger while it sounds
void draw_dots(const note_scene& scene, const roll_view& view, const time_axis& axis, int hovered) {
  constexpr float radius = 3;
  static vector<disc> silent;
  static vector<disc> lit;
  silent.clear();
  lit.clear();
  for_each_note(scene, view, axis, [&](int i, const vec2& at) {
    const float level = scene.find_level(i);
    const bool swapped = i == hovered;
    const colorRGB col = find_shade(scene, i, smooth_step(2.5 * level), swapped);
    (level > 0 || swapped ? lit : silent)
        .push_back(
            {at, radius + 1.2f * level + swapped, col, 255 * axis.find_focus(at.x, view.get_length())});
  });
  draw_discs(silent);
  draw_discs(lit);
}

// a dot that moves with the now line
void draw_head(const note_scene& scene, const roll_view& view, int note, const vec2& at,
               const colorRGB& col) {
  constexpr float radius = 3;
  const float level = scene.find_level(note);
  draw_soft_disc(at, 9, col, 110 * level);
  ctr.gfx.set_light(scene.find_light(note));
  drawRing(at, 0, radius, col);
  ctr.gfx.set_light(0);
  emit(scene, view, note, at);
}

}  // namespace

int draw_lines(const note_scene& scene, const roll_view& view, const time_axis& axis, const point& mouse) {
  const vector<shown_line> lines = find_shown(view, axis);
  const int hovered = find_hovered(lines, mouse, true);
  const double length = view.get_length();

  // the played part stays lit for a while
  constexpr double lit_s = 1;
  const double lit_start = axis.now - lit_s * UNIT_TPS * axis.zoom;

  vector<strip_point> points;
  const auto draw_part = [&](const shown_line& line, const line_colors& colors, double start, double end,
                             bool is_lit) {
    if (end < start) {
      return;
    }
    // enough points for the bend, and for the light to fade evenly
    const double height = std::abs(line.to.y - line.from.y);
    const double span = std::max(1.0f, line.to.x - line.from.x);
    const double bend = std::sqrt(std::min(1.5 * height, 0.61 * std::sqrt(span * height)) / 0.2);
    // silence between notes shows as a fainter part
    constexpr float quiet_reach = 14;
    constexpr float quiet_share = 0.6;
    const bool has_silence = line.find_silence((line.end + line.to.x) / 2) > 2;
    const bool has_end = line.next == -1;
    const int count =
        1 + std::min(has_silence ? 48.0 : 24.0,
                     bend * (end - start) / span + (has_silence || has_end ? (end - start) / (quiet_reach / 2)
                                                    : is_lit               ? (end - start) / 24
                                                                           : 0));
    const float start_focus = axis.find_focus(start, length);
    const float end_focus = axis.find_focus(end, length);
    points.clear();
    for (int i = 0; i <= count; i++) {
      const float part = static_cast<float>(i) / count;
      const double place = std::lerp(start, end, part);
      const double ratio = line.find_ratio(place);
      const float lit = is_lit ? 1 - smooth_step(axis.find_age(place) / lit_s) : 0;
      const float quiet = quiet_share * smooth_step(line.find_silence(place) / quiet_reach);
      points.push_back({{static_cast<float>(place),
                         static_cast<float>(std::lerp(line.from.y, line.to.y, ease_cubic(ratio)))},
                        1.6f + 1.2f * lit,
                        colors.find(ratio, lit),
                        255 * (1 - quiet) * line.find_left(place) * std::lerp(start_focus, end_focus, part)});
    }
    draw_gradient_strip(points);
  };

  for (const bool is_lit : {false, true}) {
    for (const shown_line& line : lines) {
      const double from = line.from.x;
      const double to = std::max(line.from.x, line.to.x);
      const bool has_light = from <= axis.now && to > lit_start;
      const line_colors colors(scene, line, line.note == hovered);
      if (!is_lit) {
        if (!has_light) {
          draw_part(line, colors, from, to, false);
          continue;
        }
        draw_part(line, colors, from, lit_start, false);
        if (line.on) {
          draw_part(line, colors, axis.now, to, false);
        }
      }
      else if (has_light) {
        ctr.gfx.set_light(scene.find_light(line.note));
        draw_part(line, colors, std::max(from, lit_start), std::min<double>(to, axis.now), true);
        ctr.gfx.set_light(0);
      }
    }
  }
  for (const shown_line& line : lines) {
    if (line.on) {
      const double ratio = line.find_ratio(axis.now);
      const vec2 at = {static_cast<float>(axis.now),
                       static_cast<float>(std::lerp(line.from.y, line.to.y, ease_cubic(ratio)))};
      draw_head(scene, view, line.note, at, line_colors(scene, line, line.note == hovered).find(ratio, 1));
    }
  }
  return hovered;
}

int draw_pulses(const note_scene& scene, const roll_view& view, const time_axis& axis, const point& mouse,
                double pause_offset) {
  const vector<shown_line> lines = find_shown(view, axis);
  const int hovered = find_hovered(lines, mouse, false);
  // leaps are wider than keys are high, so pulses are as long as they would be sideways
  const double sideways = view.get_side_step() / view.get_step();

  // grow from a note as it starts, less for short ones, which often follow each other closely
  vector<disc> rings;
  for (const auto& [first, last] : scene.find_notes(scene.offset - UNIT_TPS, scene.offset)) {
    for (int i = first; i < last; i++) {
      const note& n = scene.notes[i];
      const double width = n.duration * axis.zoom;
      const double ring_s = std::clamp(0.35 + 0.8 * n.duration / UNIT_TPS, 0.35, 0.9);
      double ratio = (scene.offset - n.x) / UNIT_TPS / ring_s;
      if (n.x < pause_offset && scene.offset >= pause_offset) {
        // rings run on for a second after a pause
        const bool stopped = !ctr.run && scene.offset == pause_offset && ctr.getPauseTime() < 1;
        ratio = stopped && ratio < 1 ? ratio + ctr.getPauseTime() : 1;
      }
      if (ratio <= 0 || ratio >= 1) {
        continue;
      }
      const float left = (1 - ratio) * (1 - ratio);
      const float widest = 6 + 3 * std::log2(1 + width);
      rings.push_back({{static_cast<float>(axis.find_place(n.x)), static_cast<float>(view.find_line(n.y))},
                       std::lerp(widest, 3.0f, left),
                       scene.get_color(i, true),
                       255 * (1 - static_cast<float>(ratio))});
    }
  }

  draw_dots(scene, view, axis, hovered);
  draw_discs(rings, 1.6f);
  for (const shown_line& line : lines) {
    const line_colors colors(scene, line, line.note == hovered);
    if (line.note == hovered) {
      draw_gradient_strip({{line.from, 2.4f, colors.find(0, 0)}, {line.to, 2.4f, colors.find(1, 0)}});
    }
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
    const colorRGB col = colors.find(ratio, 1);
    ctr.gfx.set_light(scene.find_light(line.note));
    draw_gradient_strip({{back, 1.6f, col, 60}, {at, 2.6f, col, 220}, {front, 3, col}});
    ctr.gfx.set_light(0);
    draw_head(scene, view, line.note, front, col);
  }
  return hovered;
}

int draw_loops(const note_scene& scene, const roll_view& view, const time_axis& axis, const point& mouse) {
  const vector<shown_line> lines = find_shown(view, axis);
  const int hovered = find_hovered(lines, mouse, false);

  // the path taken fades out behind the now line
  constexpr double lit_s = 1.8;
  const double lit_start = axis.now - lit_s * UNIT_TPS * axis.zoom;
  vector<strip_point> points;
  for (const shown_line& line : lines) {
    const line_colors colors(scene, line, line.note == hovered);
    if (line.note == hovered) {
      draw_gradient_strip({{line.from, 2.4f, colors.find(0, 0)}, {line.to, 2.4f, colors.find(1, 0)}});
    }
    if (line.from.x > axis.now || line.to.x < lit_start) {
      continue;
    }
    const double start = line.find_ratio(lit_start);
    const double end = line.on ? line.find_ratio(axis.now) : 1;
    const int steps = 1 + std::min(6.0, (line.to.x - line.from.x) * (end - start) / 24);
    points.clear();
    for (int i = 0; i <= steps; i++) {
      const double ratio = std::lerp(start, end, static_cast<double>(i) / steps);
      const vec2 at = line.find_point(ratio);
      const float left = 1 - std::clamp(axis.find_age(at.x) / lit_s, 0.0, 1.0);
      points.push_back({at, 1.4f + 1.2f * left, colors.find(ratio, left), 230 * left});
    }
    ctr.gfx.set_light(scene.find_light(line.note));
    draw_gradient_strip(points);
    ctr.gfx.set_light(0);
  }

  draw_dots(scene, view, axis, hovered);

  // a ring closes around the next note as the now line gets there, and opens again once it starts
  constexpr float ring_radius = 6.5f;
  constexpr float ring_thick = 1.5f;
  constexpr double open_s = 0.35;
  vector<disc> rings;
  for (const auto& [first, last] : scene.find_notes(scene.offset - open_s * UNIT_TPS, scene.offset)) {
    for (int i = first; i < last; i++) {
      const note& n = scene.notes[i];
      const double ratio = (scene.offset - n.x) / UNIT_TPS / open_s;
      if (ratio >= 0 && ratio < 1) {
        const float left = (1 - ratio) * (1 - ratio);
        rings.push_back({{static_cast<float>(axis.find_place(n.x)), static_cast<float>(view.find_line(n.y))},
                         ring_radius + 5 * (1 - left),
                         scene.get_color(i, true),
                         255 * left});
      }
    }
  }
  draw_discs(rings, ring_thick);

  // several lines can lead to the same note
  vector<pair<int, const shown_line*>> closing;
  for (const shown_line& line : lines) {
    if (line.on && line.next != -1) {
      closing.push_back({line.next, &line});
    }
  }
  std::ranges::sort(closing, [](const auto& a, const auto& b) {
    return a.first != b.first ? a.first < b.first : a.second->from.x < b.second->from.x;
  });
  for (unsigned int i = 0; i < closing.size(); i++) {
    if (i > 0 && closing[i].first == closing[i - 1].first) {
      continue;
    }
    const auto& [note, line] = closing[i];
    // short lines would only flash
    const double span_s = (line->to.x - line->from.x) / axis.zoom / UNIT_TPS;
    const float alpha = 255 * std::clamp(span_s / 0.25, 0.2, 1.0);
    const colorRGB& col = scene.get_color(note, true);
    draw_gradient_arc(line->to, ring_radius, ring_thick, 0, line->find_ratio(axis.now), col, 0.3f * alpha,
                      col, alpha);
  }

  for (const shown_line& line : lines) {
    if (line.on) {
      const float ratio = line.find_ratio(axis.now);
      draw_head(scene, view, line.note, line.find_point(ratio),
                line_colors(scene, line, line.note == hovered).find(ratio, 1));
    }
  }
  return hovered;
}
