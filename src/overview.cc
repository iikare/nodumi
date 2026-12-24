#include "overview.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <string>

#include "colorgen.h"
#include "define.h"
#include "lerp.h"
#include "misc.h"
#include "wrap.h"

using std::string;

namespace {

constexpr int arc_top = 5;
constexpr int arc_height = 42;
constexpr int base = arc_top + arc_height;  // where the arcs stand
constexpr int roll_top = base + 5;
constexpr int roll_bottom = overview_strip::height - 5;

double find_measure_start(int measure) {
  const auto& measures = ctr.getStream().measureMap;
  return measure < static_cast<int>(measures.size()) ? measures[measure].getLocation() : ctr.getLastTime();
}

float find_place(double time, int width) { return width * std::clamp(time / ctr.getLastTime(), 0.0, 1.0); }

}  // namespace

void overview_strip::reset() {
  repeats.clear();
  found = false;
  drawn = false;
}

void overview_strip::unload() {
  ctr.gfx.unload_target(layer);
  ctr.gfx.unload_target(current_layer);
  drawn = false;
}

double overview_strip::find_time(const rect& area, int x) const {
  return ctr.getLastTime() * std::clamp((x - area.x) / static_cast<double>(area.width), 0.0, 1.0);
}

bool overview_strip::are_alike(const measure_print& a, const measure_print& b) {
  constexpr unsigned int least_notes = 3;
  if (a.notes.size() < least_notes || b.notes.size() < least_notes) {
    return false;
  }
  // three quarters of the notes of both have to be shared, so at most a seventh of each is not
  const int most_different = (a.notes.size() + b.notes.size()) / 7;
  int different = 0;
  for (int i = 0; i < 4; i++) {
    different += std::popcount(a.mask[i] ^ b.mask[i]);
  }
  if (different > most_different) {
    return false;
  }
  different = 0;
  auto left = a.notes.begin();
  auto right = b.notes.begin();
  while (left != a.notes.end() && right != b.notes.end()) {
    if (*left == *right) {
      ++left;
      ++right;
      continue;
    }
    different++;
    if (*left < *right) {
      ++left;
    }
    else {
      ++right;
    }
  }
  different += (a.notes.end() - left) + (b.notes.end() - right);
  return different <= most_different;
}

vector<overview_strip::measure_print> overview_strip::make_prints() const {
  // places are 16ths
  constexpr int places_per_beat = 4;
  midi& song = ctr.getStream();
  const auto& measures = song.measureMap;
  vector<measure_print> prints(measures.size());
  for (const note& n : song.notes) {
    const auto next = std::ranges::upper_bound(measures, n.tick, {},
                                               [](const measureController& m) { return m.getTick(); });
    if (next == measures.begin() || n.is_drum) {
      continue;
    }
    const int measure = next - measures.begin() - 1;
    const double place =
        places_per_beat * (n.tick - measures[measure].getTick()) / static_cast<double>(song.getTPQ());
    prints[measure].notes.push_back(static_cast<int>(std::lround(place)) * KEY_COUNT + n.y);
  }
  for (measure_print& print : prints) {
    std::ranges::sort(print.notes);
    print.notes.erase(std::unique(print.notes.begin(), print.notes.end()), print.notes.end());
    for (const int value : print.notes) {
      const uint64_t hash = (static_cast<uint64_t>(value) * 0x9E3779B97F4A7C15ull) >> 56;
      print.mask[hash / 64] |= 1ull << (hash % 64);
    }
  }
  return prints;
}

void overview_strip::find_repeats() {
  if (found) {
    return;
  }
  found = true;
  repeats.clear();

  const vector<measure_print> prints = make_prints();
  const int count = prints.size();
  constexpr int most_measures = 6000;
  constexpr int least_length = 2;
  if (count > most_measures) {
    return;
  }
  vector<repeat> runs;
  for (int gap = 1; gap < count; gap++) {
    for (int from = 0; from + gap < count;) {
      int length = 0;
      while (length < gap && from + gap + length < count &&
             are_alike(prints[from + length], prints[from + gap + length])) {
        length++;
      }
      if (length >= least_length) {
        runs.push_back({from, from + gap, length, from});
      }
      from += std::max(1, length);
    }
  }

  // the longest passages first, each joined to the last time it was heard
  std::ranges::sort(runs, [](const repeat& a, const repeat& b) {
    if (a.count != b.count) {
      return a.count > b.count;
    }
    return a.to - a.from != b.to - b.from ? a.to - a.from < b.to - b.from : a.from < b.from;
  });
  constexpr unsigned int most_repeats = 48;
  vector<bool> joined(count, false);
  for (const repeat& run : runs) {
    const int taken = std::count(joined.begin() + run.to, joined.begin() + run.to + run.count, true);
    if (2 * taken >= run.count) {
      continue;
    }
    std::fill_n(joined.begin() + run.to, run.count, true);
    repeats.push_back(run);
    if (repeats.size() == most_repeats) {
      break;
    }
  }

  // passages keep the color of their first time
  std::ranges::sort(repeats, {}, &repeat::to);
  vector<int> origin(count);
  for (int i = 0; i < count; i++) {
    origin[i] = i;
  }
  for (repeat& r : repeats) {
    r.first = origin[r.from];
    for (int i = 0; i < r.count; i++) {
      origin[r.to + i] = origin[r.from + i];
    }
  }
  // wide arcs go under narrow ones
  std::ranges::stable_sort(repeats, [](const repeat& a, const repeat& b) {
    return a.to + a.count - a.from > b.to + b.count - b.from;
  });
}

void overview_strip::draw_arc(const repeat& r, int width, float alpha, bool on_dark) const {
  const float left = find_place(find_measure_start(r.from), width);
  const float inner_left = find_place(find_measure_start(r.from + r.count), width);
  const float inner_right = find_place(find_measure_start(r.to), width);
  const float right = find_place(find_measure_start(r.to + r.count), width);

  // far fewer pixels high than wide, so short arcs are raised
  const float share = std::sqrt((right - left) / width);
  const float outer_height = arc_height * share;
  const float inner_height = outer_height * std::max(0.0f, inner_right - inner_left) / (right - left);

  constexpr int shade_count = 24;
  const vector<colorRGB> shades = make_color_loop(shade_count, ctr.setTrackOn, on_dark);
  // half of the loop, as the other half has the same hues
  const int shade =
      std::lround((shade_count / 2.0) * r.first / std::max(1, ctr.getMeasureCount()) + shade_count * 0.75);
  const colorRGB& col = shades[shade % shade_count];

  constexpr float bottom = base;
  constexpr int steps = 48;
  vec2 rungs[2 * steps + 2];
  for (int i = 0; i <= steps; i++) {
    const double angle = M_PI * (1 - static_cast<double>(i) / steps);
    const float across = (1 + std::cos(angle)) / 2;
    const float up = std::sin(angle);
    rungs[2 * i] = {left + (right - left) * across, bottom - outer_height * up};
    rungs[2 * i + 1] = {inner_left + (inner_right - inner_left) * across, bottom - inner_height * up};
  }
  ctr.gfx.solid_strip(rungs, 2 * steps + 2,
                      {static_cast<unsigned char>(col.r), static_cast<unsigned char>(col.g),
                       static_cast<unsigned char>(col.b), static_cast<unsigned char>(alpha)});
}

void overview_strip::fit_layer(render_target& target, int width) {
  if (target.tex.width == width) {
    return;
  }
  ctr.gfx.unload_target(target);
  target = ctr.gfx.load_smooth_target(width, height);
  target.smooth = target.sample_id != 0;
}

void overview_strip::draw_song(const note_scene& scene, int width) {
  const vector<colorRGB>& colors = scene.colors_off;
  const int tonic = scene.find_tonic(0);
  const int scaling = ctr.option.get(OPTION::SCALE_VELOCITY);
  drawn = drawn && layer.tex.width == width;
  fit_layer(layer, width);
  if (drawn && drawn_colors == colors && drawn_parts == ctr.setTrackOn && drawn_paper == ctr.bgColor &&
      drawn_mode == scene.color_mode && drawn_tonic == tonic && drawn_scaling == scaling) {
    return;
  }
  drawn = true;
  drawn_current.clear();
  drawn_colors = colors;
  drawn_parts = ctr.setTrackOn;
  drawn_paper = ctr.bgColor;
  drawn_mode = scene.color_mode;
  drawn_tonic = tonic;
  drawn_scaling = scaling;

  const bool on_dark = get_brightness(ctr.bgColor) < 0.5;
  ctr.pushTextureMode("FB_OVERVIEW", &layer);
  clearBackground(colorLERP(ctr.bgColor, ctr.bgColor2, 0.06));

  constexpr float idle_alpha = 92;
  for (const repeat& r : repeats) {
    draw_arc(r, width, idle_alpha, on_dark);
  }
  drawRectangle(0, base, width, 1, ctr.bgMeasure, 110);
  // as many ticks as fit, in steps of whole phrases
  const int measures = ctr.getMeasureCount();
  int tick_step = 4;
  while (static_cast<double>(measures) / tick_step * 12 > width) {
    tick_step *= 2;
  }
  for (int i = 0; i < measures; i += tick_step) {
    drawRectangle(std::floor(find_place(find_measure_start(i), width)), base, 1, 4, ctr.bgMeasure, 170);
  }

  const auto [low, high] = std::ranges::minmax(scene.notes, {}, &note::y);
  constexpr float least_size = 1.6;
  const float room = roll_bottom - roll_top - least_size;
  const float step = std::min(room / std::max(1, high.y - low.y), 2.0f);
  const float bottom = (roll_top + roll_bottom + step * (high.y - low.y) + least_size) / 2;
  for (unsigned int i = 0; i < scene.notes.size(); i++) {
    const note& n = scene.notes[i];
    const float left = find_place(n.x, width);
    const float right = find_place(n.x + n.duration, width);
    drawRectangle(left, bottom - least_size - step * (n.y - low.y), std::max(1.0f, right - left), least_size,
                  scene.get_color(i, false));
  }
  ctr.popTextureMode();
  ctr.gfx.resolve(layer);
}

bool overview_strip::draw_current(int measure, int width) {
  vector<int> current;
  for (unsigned int i = 0; i < repeats.size(); i++) {
    const repeat& r = repeats[i];
    if ((measure >= r.from && measure < r.from + r.count) || (measure >= r.to && measure < r.to + r.count)) {
      current.push_back(i);
    }
  }
  if (current.empty()) {
    return false;
  }
  if (drawn_current != current) {
    drawn_current = current;
    fit_layer(current_layer, width);
    const bool on_dark = get_brightness(ctr.bgColor) < 0.5;
    ctr.pushTextureMode("FB_OVERVIEW", &current_layer);
    clearBackground();
    for (const int i : current) {
      draw_arc(repeats[i], width, 150, on_dark);
    }
    ctr.popTextureMode();
    ctr.gfx.resolve(current_layer);
  }
  return true;
}

void overview_strip::render(const note_scene& scene, const rect& area, int pointer) {
  find_repeats();
  draw_song(scene, area.width);

  draw_target(layer, {static_cast<float>(area.x), static_cast<float>(area.y)});

  if (draw_current(std::max(1, ctr.findCurrentMeasure(scene.offset)) - 1, area.width)) {
    ctr.gfx.begin_premultiplied_blend();
    draw_target(current_layer, {static_cast<float>(area.x), static_cast<float>(area.y)});
    ctr.gfx.end_blend();
  }
  drawRectangle(area.x, area.y, area.width, 1, ctr.bgMeasure, 150);

  const float now = area.x + find_place(scene.offset, area.width);
  drawRectangle(area.x, area.y + 1, now - area.x, area.height - 1, ctr.bgColor2, 14);
  drawRectangle(std::floor(now) - 1, area.y + 1, 2, area.height - 1, ctr.bgNow, 230);

  if (pointer >= 0) {
    const double time = find_time(area, pointer);
    const string label = std::to_string(std::max(1, ctr.findCurrentMeasure(time))) + " | " +
                         toMinutes(std::floor(time / UNIT_TPS));
    constexpr int margin = 4;
    const vec2 extent = measureTextEx(label);
    // on the side with room for it
    const bool fits = pointer + 2 * margin + extent.x < area.x + area.width;
    const float x = fits ? pointer + 1 : pointer - extent.x - 2 * margin;
    drawRectangle(pointer, area.y + 1, 1, area.height - 1, ctr.bgColor2, 150);
    drawRectangle(x, area.y + 1, extent.x + 2 * margin, extent.y + margin, ctr.bgColor, 200);
    drawTextEx(label, x + margin, area.y + 1 + margin / 2, ctr.bgColor2);
  }
}
