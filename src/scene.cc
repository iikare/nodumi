#include "scene.h"

#include <algorithm>
#include <cmath>

#include "define.h"
#include "lerp.h"

note_scene::note_scene(int color_mode, int tonic_offset, bool has_glow)
    : notes(ctr.getNotes()),
      offset(ctr.timeOffset),
      color_mode(color_mode),
      colors_on(ctr.findColorSet(color_mode, true)),
      colors_off(ctr.findColorSet(color_mode, false)),
      tonic_offset(tonic_offset),
      has_glow(has_glow) {}

vector<pair<int, int>> note_scene::find_notes(double left, double right) const {
  if (ctr.getLiveState()) {
    return {{ctr.getStream().find_first_live(left), ctr.getNoteCount()}};
  }
  return ctr.getStream().find_notes(left, right);
}

bool note_scene::is_sounding(int i) const {
  // isOn is only set by live input
  return notes[i].isOn || (offset >= notes[i].x && offset < notes[i].x + notes[i].duration);
}

float note_scene::find_light(int i) const {
  if (!has_glow || !is_sounding(i)) {
    return 0;
  }
  constexpr double settle_s = 0.25;
  const double elapsed = std::max(0.0, (offset - notes[i].x) / UNIT_TPS);
  const double velocity = std::clamp(notes[i].velocity / 127.0, 0.0, 1.0);
  return (0.4 + 0.6 * velocity) * (0.55 + 0.45 * exp(-elapsed / settle_s));
}

float note_scene::find_level(int i) const {
  constexpr double attack_s = 0.05;
  constexpr double settle_s = 0.4;
  const note& n = notes[i];
  const double elapsed = (offset - n.x) / UNIT_TPS;
  if (elapsed < 0) {
    return 0;
  }
  const double length = n.duration / UNIT_TPS;
  const double held = n.isOn ? elapsed : std::min(elapsed, length);
  const double level = std::min(1.0, held / attack_s) * (0.65 + 0.35 * exp(-held / settle_s));
  return level * (1 - smooth_step((elapsed - held) * UNIT_TPS / fade_time));
}

int note_scene::find_color(int i) const {
  if (i < 0 || i >= static_cast<int>(notes.size())) {
    return 0;
  }
  const note& n = notes[i];
  switch (color_mode) {
    case COLOR_PART:
      return n.track;
    case COLOR_VELOCITY:
      return find_velocity(n.velocity);
    case COLOR_TONIC:
      return find_tonic(n.y);
  }
  return 0;
}

int note_scene::find_velocity(int velocity) const {
  const auto& [softest, loudest] = ctr.getStream().velocityBounds;
  if (ctr.option.get(OPTION::SCALE_VELOCITY) && !ctr.getLiveState() && softest != loudest) {
    return static_cast<int>((velocity - softest) * (127.0 / (loudest - softest)));
  }
  return velocity;
}

int note_scene::find_tonic(int key) const {
  return (key - MIN_NOTE_IDX + 2 * TONIC_COUNT + tonic_offset) % TONIC_COUNT;
}
