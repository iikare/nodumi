#include "tonnetz.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <utility>

#include "colorgen.h"
#include "define.h"
#include "draw.h"
#include "lerp.h"
#include "misc.h"
#include "turn.h"
#include "wrap.h"

using std::array;
using std::pair;
using std::string;

namespace {

const float row_height = std::sqrt(3.0f) / 2;

int wrap_pitch(int pitch) { return (pitch % TONIC_COUNT + TONIC_COUNT) % TONIC_COUNT; }

// name of a pitch class with the accidentals that suit a key
string find_name(int pitch, int accidentals) {
  constexpr const char* letters = "FCGDAEB";
  constexpr int letter_count = 7;
  // place in the line of fifths, where C is 0
  const int first = std::clamp(accidentals - 4, -7, -1);
  const int fifths = first + wrap_pitch(pitch * letter_count - first);
  const int from_f = fifths + 1 + letter_count;
  const string letter(1, letters[from_f % letter_count]);
  const int sharps = from_f / letter_count - 1;
  return sharps == 0 ? letter : letter + (sharps > 0 ? "#" : "b");
}

}  // namespace

void tonnetz_mode::reset() {
  chords.clear();
  weights = {};
  found_until = 0;
  found_all = false;
}

int tonnetz_mode::find_pitch(const place& at) { return wrap_pitch(7 * at.fifths + 4 * at.thirds); }

vec2 tonnetz_mode::find_position(const place& at) {
  return {at.fifths + at.thirds / 2.0f, -row_height * at.thirds};
}

array<tonnetz_mode::place, 3> tonnetz_mode::find_corners(const chord& c) {
  const auto& [fifths, thirds] = c.at;
  const place third = c.is_minor ? place{fifths + 1, thirds - 1} : place{fifths, thirds + 1};
  return {c.at, place{fifths + 1, thirds}, third};
}

vec2 tonnetz_mode::find_middle(const chord& c) {
  vec2 middle;
  for (const place& corner : find_corners(c)) {
    const vec2 at = find_position(corner);
    middle.x += at.x / 3;
    middle.y += at.y / 3;
  }
  return middle;
}

void tonnetz_mode::add_span(const note_scene& scene, double left, double right) {
  constexpr double kept = 0.4;
  for (double& weight : weights) {
    weight *= kept;
  }
  int bass = std::numeric_limits<int>::max();
  for (const auto& [first, last] : scene.find_notes(left, right)) {
    for (int i = first; i < last; i++) {
      const note& n = scene.notes[i];
      const double length = std::min(right, n.x + n.duration) - std::max(left, n.x);
      if (length <= 0 || n.is_drum) {
        continue;
      }
      weights[wrap_pitch(n.y)] += length / (right - left);
      bass = std::min(bass, n.y);
    }
  }
  double total = 0;
  for (const double weight : weights) {
    total += weight;
  }
  if (total <= 0) {
    return;
  }

  const auto& measures = ctr.getStream().measureMap;
  const int accidentals = measures.empty() ? 0 : ctr.find_key_sig(left).getAcc();
  const auto find_score = [&](int root, bool is_minor) {
    constexpr double least_share = 0.04;
    constexpr double bass_bonus = 0.12;
    constexpr double key_bonus = 0.03;
    // chords are often played without a fifth, and rarely without a third
    const pair<int, double> tones[] = {{0, 1}, {is_minor ? 3 : 4, 0.25}, {7, 0.08}};
    double score = 0;
    bool in_key = true;
    for (const auto& [step, penalty] : tones) {
      const int pitch = wrap_pitch(root + step);
      const double share = weights[pitch] / total;
      score += share < least_share ? -penalty : share;
      // seven fifths in a row, from the fourth of the major key
      in_key = in_key && wrap_pitch(7 * pitch - accidentals + 1) < 7;
    }
    return score + (in_key ? key_bonus : 0) +
           (bass != std::numeric_limits<int>::max() && wrap_pitch(bass) == root ? bass_bonus : 0);
  };
  constexpr double least_score = 0.6;
  // a new chord has to be clearer than the last one
  constexpr double least_gain = 0.08;
  double best = least_score;
  if (!chords.empty()) {
    best = std::max(best, find_score(chords.back().root, chords.back().is_minor) + least_gain);
  }
  chord found = {left, -1, false, {}};
  for (int root = 0; root < TONIC_COUNT; root++) {
    for (const bool is_minor : {false, true}) {
      const double score = find_score(root, is_minor);
      if (score > best) {
        best = score;
        found.root = root;
        found.is_minor = is_minor;
      }
    }
  }
  if (found.root == -1 ||
      (!chords.empty() && chords.back().root == found.root && chords.back().is_minor == found.is_minor)) {
    return;
  }

  // the nearest of its places
  const place around = chords.empty() ? place{} : chords.back().at;
  const vec2 from = chords.empty() ? vec2{} : find_middle(chords.back());
  double nearest = std::numeric_limits<double>::max();
  constexpr int reach = 6;
  chord candidate = found;
  for (int thirds = around.thirds - reach; thirds <= around.thirds + reach; thirds++) {
    for (int fifths = around.fifths - reach; fifths <= around.fifths + reach; fifths++) {
      candidate.at = {fifths, thirds};
      if (find_pitch(candidate.at) != found.root) {
        continue;
      }
      const vec2 middle = find_middle(candidate);
      const double distance = std::hypot(middle.x - from.x, middle.y - from.y);
      if (distance < nearest - 1e-4) {
        nearest = distance;
        found.at = candidate.at;
      }
    }
  }
  chords.push_back(found);
}

void tonnetz_mode::find_chords(const note_scene& scene) {
  if (ctr.getLiveState()) {
    constexpr double live_span = 0.4 * UNIT_TPS;
    if (scene.offset < found_until) {
      reset();
    }
    while (found_until + live_span <= scene.offset) {
      add_span(scene, found_until, found_until + live_span);
      found_until += live_span;
    }
    return;
  }
  if (found_all) {
    return;
  }
  found_all = true;
  const auto& measures = ctr.getStream().measureMap;
  for (unsigned int m = 0; m < measures.size(); m++) {
    const double left = measures[m].getLocation();
    const double right = m + 1 < measures.size() ? measures[m + 1].getLocation() : ctr.getLastTime();
    const int top = measures[m].currentTime.getTop();
    const bool is_compound = measures[m].currentTime.getBottom() >= 8 && top > 3 && top % 3 == 0;
    const int beats = std::max(1, is_compound ? top / 3 : top);
    const double length = (right - left) / beats;
    for (int beat = 0; beat < beats && length > 0; beat++) {
      add_span(scene, left + beat * length, left + (beat + 1) * length);
    }
  }
}

vec2 tonnetz_mode::follow(int newest, double offset, double rate) const {
  if (newest < 0) {
    return chords.empty() ? vec2{} : find_middle(chords.front());
  }
  // settled long before the oldest of these
  constexpr int history = 16;
  const int oldest = std::max(0, newest - history);
  vec2 at = find_middle(chords[oldest]);
  vec2 speed;
  for (int i = oldest; i <= newest; i++) {
    const vec2 goal = find_middle(chords[i]);
    const double end = i < newest ? chords[i + 1].start : offset;
    const float elapsed = (end - chords[i].start) / UNIT_TPS;
    const float fade = std::exp(-rate * elapsed);
    const auto step = [&](float& value, float& value_speed, float value_goal) {
      const float gap = value - value_goal;
      const float pull = value_speed + rate * gap;
      value = value_goal + (gap + pull * elapsed) * fade;
      value_speed = (pull - rate * (gap + pull * elapsed)) * fade;
    };
    step(at.x, speed.x, goal.x);
    step(at.y, speed.y, goal.y);
  }
  return at;
}

int tonnetz_mode::render(const note_scene& scene, const rect& area, const point& mouse, bool show_path,
                         bool show_measure) {
  find_chords(scene);
  const int newest = std::ranges::upper_bound(chords, scene.offset, {}, &chord::start) - chords.begin() - 1;

  // how much each pitch class sounds, and its loudest note
  array<double, TONIC_COUNT> levels = {};
  array<int, TONIC_COUNT> loudest;
  loudest.fill(-1);
  constexpr double release_s = 0.35;
  constexpr double settle_s = 0.3;
  for (const auto& [first, last] : scene.find_notes(scene.offset - LONGEST_RING, scene.offset)) {
    for (int i = first; i < last; i++) {
      const note& n = scene.notes[i];
      if (n.x > scene.offset || n.is_drum) {
        continue;
      }
      const double elapsed = (scene.offset - n.x) / UNIT_TPS;
      const double after = scene.is_sounding(i) ? 0 : elapsed - std::max(n.duration, n.ring) / UNIT_TPS;
      const double level = (0.45 + 0.55 * std::clamp(n.velocity / 127.0, 0.0, 1.0)) *
                           (0.6 + 0.4 * std::exp(-elapsed / settle_s)) * (scene.is_sounding(i) ? 1 : 0.7) *
                           (1 - smooth_step(after / release_s));
      const int pitch = wrap_pitch(n.y);
      if (level > levels[pitch]) {
        levels[pitch] = level;
        loudest[pitch] = i;
      }
    }
  }

  // neighbors in fifths look alike
  const bool on_dark = get_brightness(ctr.bgColor) < 0.5;
  const bool by_part = scene.color_mode == COLOR_PART;
  const bool is_default = by_part && ctr.has_default_tracks();
  const auto find_loop = [&](const vector<colorRGB>& own, bool is_lit) {
    return is_default ? make_soft_loop(TONIC_COUNT, is_lit, on_dark)
           : by_part  ? join_colors(TONIC_COUNT, own, on_dark)
                      : own;
  };
  const vector<colorRGB> loop_on = find_loop(scene.colors_on, true);
  const vector<colorRGB> loop_off = find_loop(scene.colors_off, false);
  array<colorRGB, TONIC_COUNT> colors;
  for (int pitch = 0; pitch < TONIC_COUNT; pitch++) {
    int place = wrap_pitch(7 * pitch);
    if (scene.color_mode == COLOR_TONIC) {
      place = scene.find_tonic(pitch);
    }
    else if (scene.color_mode == COLOR_VELOCITY) {
      place = loudest[pitch] == -1 ? loop_off.size() / 2 : scene.find_color(loudest[pitch]);
    }
    colors[pitch] = colorLERP(loop_off[place], loop_on[place], smooth_step(2.5 * levels[pitch]));
  }

  constexpr double camera_rate = 2.2;
  const vec2 camera = follow(newest, scene.offset, camera_rate);
  const float scale = std::clamp(area.height / 6.2, 84.0, 200.0);
  const vec2 center = {area.x + area.width / 2.0f, area.y + area.height / 2.0f};
  const auto to_window = [&](const vec2& at) {
    return vec2{center.x + (at.x - camera.x) * scale, center.y + (at.y - camera.y) * scale};
  };
  const measure_ring ring = find_ring(area);
  // the grid and the path make room for the measure
  const auto find_room = [&](const vec2& at) {
    const double distance = std::hypot(at.x - ring.center.x, at.y - ring.center.y);
    return show_measure ? static_cast<float>(smooth_step((distance - ring.radius) / (0.6 * scale))) : 1;
  };
  // the middle of the view stands out
  const double half_size = std::hypot(area.width, area.height) / 2;
  const auto find_focus = [&](const vec2& at) {
    const double distance = std::hypot(at.x - center.x, at.y - center.y) / half_size;
    return static_cast<float>(1 - 0.9 * smooth_step((distance - 0.1) / 0.6)) * find_room(at);
  };

  const int rows = std::ceil(area.height / 2.0 / (scale * row_height)) + 1;
  const int columns = std::ceil(area.width / 2.0 / scale) + 1;
  const int middle_row = std::lround(-camera.y / row_height);
  const auto for_each_place = [&](const auto& visit) {
    for (int thirds = middle_row - rows; thirds <= middle_row + rows; thirds++) {
      const int middle_column = std::lround(camera.x - thirds / 2.0);
      for (int fifths = middle_column - columns; fifths <= middle_column + columns; fifths++) {
        visit(place{fifths, thirds});
      }
    }
  };
  const auto draw_chord = [&](const chord& c, float alpha, bool by_level) {
    color_corner corners[3];
    const array<place, 3> places = find_corners(c);
    for (int i = 0; i < 3; i++) {
      const vec2 at = to_window(find_position(places[i]));
      corners[i] = {at, colors[find_pitch(places[i])], alpha * (by_level ? find_focus(at) : find_room(at))};
    }
    draw_gradient_triangle(corners[0], corners[1], corners[2]);
  };

  for_each_place([&](const place& at) {
    for (const bool is_minor : {false, true}) {
      const chord c = {0, 0, is_minor, at};
      double lowest_level = 1;
      for (const place& corner : find_corners(c)) {
        lowest_level = std::min(lowest_level, levels[find_pitch(corner)]);
      }
      constexpr double idle_alpha = 26;
      constexpr double lit_alpha = 120;
      draw_chord(c, idle_alpha + lit_alpha * lowest_level, true);
    }
  });

  constexpr int path_length = 8;
  constexpr double arrive_s = 0.3;
  const double arrived =
      newest < 0 ? 0 : smooth_step((scene.offset - chords[newest].start) / UNIT_TPS / arrive_s);
  // chords grow older as the next one arrives
  const auto find_age = [&](int i) { return newest - i - 1 + arrived; };
  if (show_path) {
    for (int i = std::max(0, newest - path_length); i < newest; i++) {
      draw_chord(chords[i], 95 * std::max(0.0, 1 - find_age(i) / path_length), false);
    }
  }
  if (newest >= 0) {
    draw_chord(chords[newest], 190 * arrived, false);
  }

  for_each_place([&](const place& at) {
    const vec2 from = to_window(find_position(at));
    const int pitch = find_pitch(at);
    for (const place& next : {place{at.fifths + 1, at.thirds}, place{at.fifths, at.thirds + 1},
                              place{at.fifths + 1, at.thirds - 1}}) {
      const vec2 to = to_window(find_position(next));
      const int next_pitch = find_pitch(next);
      const double level = std::min(levels[pitch], levels[next_pitch]);
      const colorRGB col =
          colorLERP(ctr.bgColor2, colorLERP(colors[pitch], colors[next_pitch], 0.5), smooth_step(3 * level));
      draw_line_smooth(from.x, from.y, to.x, to.y, 1 + 2 * level, col, (34 + 170 * level) * find_focus(from));
    }
  });

  if (show_path && newest >= 0) {
    constexpr double head_rate = 9;
    const vec2 head = to_window(follow(newest, scene.offset, head_rate));
    for (int i = std::max(0, newest - path_length); i <= newest; i++) {
      const float alpha = 235 * std::max(0.0, 1 - std::max(0.0, find_age(i)) / path_length);
      const vec2 from = to_window(find_middle(chords[i]));
      // the last line is drawn by the dot at its head
      const vec2 to = i + 1 < newest ? to_window(find_middle(chords[i + 1])) : head;
      if (i < newest) {
        draw_line_smooth(from.x, from.y, to.x, to.y, 2.5, ctr.bgColor2,
                         alpha * std::min(find_room(from), find_room(to)));
        drawRing(from, 0, 4, ctr.bgColor2, alpha * find_room(from));
      }
    }
    drawRing(head, 0, 7, ctr.bgColor2);
  }

  const int accidentals = ctr.find_key_sig(scene.offset).getAcc();
  const float idle_radius = 0.165f * scale;
  // images show through
  const float paper_alpha = ctr.image.exists() ? 130 : 255;
  int hovered = -1;
  array<double, TONIC_COUNT> source_distance;
  source_distance.fill(std::numeric_limits<double>::max());
  array<vec2, TONIC_COUNT> source_at;
  for_each_place([&](const place& at) {
    const vec2 where = to_window(find_position(at));
    const int pitch = find_pitch(at);
    const double level = levels[pitch];
    const float focus = find_focus(where);
    const float radius = idle_radius * (1 + 0.32 * level);
    const colorRGB& col = colors[pitch];
    const double lit = smooth_step(2.5 * level);
    if (level > 0.01) {
      draw_soft_disc(where, radius * (1.9 + 0.8 * level), col, 170 * level * focus);
      const bool on_node = std::hypot(mouse.x - where.x, mouse.y - where.y) < radius;
      if (on_node) {
        hovered = loudest[pitch];
        drawRing(where, 0, radius + 3, ctr.bgColor2);
      }
      ctr.gfx.set_light(scene.find_light(loudest[pitch]) * focus);
    }
    // idle ones hide the lines under them
    drawRing(where, 0, radius, ctr.bgColor, paper_alpha * (ctr.image.exists() ? focus : 1));
    drawRing(where, 0, radius, col, 40 * focus + (215 * focus) * lit);
    ctr.gfx.set_light(0);
    drawRing(where, radius - 1.5f, radius, col, (110 + 145 * lit) * focus);

    // dark on light nodes, and the other way around
    const colorRGB node = colorLERP(ctr.bgColor, col, (40 + 215 * lit) / 255 * focus);
    const colorRGB label = get_brightness(node) > 0.55 ? ctr.bgDark : ctr.bgLight;
    draw_key_name(find_name(pitch, accidentals), where, idle_radius * 0.95, label,
                  (150 + 105 * lit) * (0.35 + 0.65 * focus) * find_room(where));

    const double distance = std::hypot(where.x - center.x, where.y - center.y);
    if (distance < source_distance[pitch]) {
      source_distance[pitch] = distance;
      source_at[pitch] = where;
    }
  });
  for (int pitch = 0; pitch < TONIC_COUNT; pitch++) {
    const int i = loudest[pitch];
    if (i != -1 && scene.is_sounding(i)) {
      const vec2& at = source_at[pitch];
      ctr.particle.add_emitter(i, {at.x - idle_radius / 2, at.y - idle_radius / 2, idle_radius, idle_radius,
                                   colors[pitch], colorLERP(colors[pitch], ctr.bgColor, 0.4)});
    }
  }
  if (show_measure) {
    draw_measure(scene, ring);
  }
  return hovered;
}

tonnetz_mode::measure_ring tonnetz_mode::find_ring(const rect& area) {
  constexpr float margin = 14;
  const float radius = std::clamp(area.height / 13.0f, 22.0f, 38.0f);
  return {{area.x + area.width / 2.0f, area.y + radius + margin}, radius};
}

void tonnetz_mode::draw_measure(const note_scene& scene, const measure_ring& ring) {
  const turn_map turns;
  if (turns.get_count() == 0) {
    return;
  }
  const double turn = turns.find_turn(scene.offset);
  const int measure = turn;
  const auto& [center, radius] = ring;

  drawRing(center, 0, radius + 6, ctr.bgColor, 215);
  constexpr float thick = 3;
  draw_gradient_arc(center, radius, thick, 0, 1, ctr.bgMeasure, 90, ctr.bgMeasure, 90);
  draw_gradient_arc(center, radius, thick, 0, turn - measure, ctr.bgColor2, 230, ctr.bgColor2, 230);
  const int beats = turns.count_beats(measure);
  for (int beat = 0; beat < beats; beat++) {
    const double angle = 2 * M_PI * beat / beats;
    const vec2 at = {static_cast<float>(center.x + radius * std::sin(angle)),
                     static_cast<float>(center.y - radius * std::cos(angle))};
    drawRing(at, 0, thick, ctr.bgColor2);
  }

  const string number = std::to_string(measure + 1);
  int size = radius;
  while (size > 14 && measureTextEx(number, size).x > 1.5 * radius) {
    size--;
  }
  draw_centered(number, center.x, center.y, size, 255);
}
