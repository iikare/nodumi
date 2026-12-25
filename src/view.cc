#include "view.h"

#include <algorithm>
#include <cmath>

#include "data.h"
#include "define.h"
#include "lerp.h"

namespace {

constexpr int white_key_count = 52;
constexpr double white_keys_per_octave = 7;
constexpr int first_c = 24;
// white keys left of it
constexpr int first_c_place = 2;

}  // namespace

double time_axis::find_age(double place) const { return (now - place) / zoom / UNIT_TPS; }

float time_axis::find_focus(double place, double length) const {
  return 1 - 0.35 * smooth_step((std::abs(place - now) / length - 0.1) / 0.8);
}

roll_view::roll_view(int width, int top, int bottom, int left, int menu_height, roll_direction direction)
    : width(width), top(top), bottom(bottom), left(left), menu_height(menu_height), direction(direction) {}

double roll_view::find_slot(int key, double width) {
  const double white_width = width / white_key_count;
  return white_width * (first_c_place + (key - first_c) * white_keys_per_octave / TONIC_COUNT);
}

double roll_view::get_slot_width(double width) {
  return width / white_key_count * white_keys_per_octave / TONIC_COUNT;
}

double roll_view::find_row(int key) const {
  if (has_slots()) {
    return get_breadth() - find_slot(key + 1, get_key_room());
  }
  return bottom - (bottom - top) * static_cast<double>(key - MIN_NOTE_IDX + 3) / (NOTE_RANGE + 4);
}

double roll_view::get_row_size() const {
  if (has_slots()) {
    // a gap between neighbors
    const double size = get_slot_width(get_key_room()) - 1;
    // rows are thin when notes move sideways, where a pixel more or less can be seen
    return is_upright() ? size : std::max(1.0, std::floor(size));
  }
  return (bottom - menu_height) / static_cast<double>(NOTE_RANGE);
}

double roll_view::get_step() const { return has_slots() ? get_slot_width(get_key_room()) : get_side_step(); }

double roll_view::get_side_step() const { return (bottom - top) / static_cast<double>(NOTE_RANGE + 4); }

double roll_view::find_line(int key) const {
  return has_slots() ? find_row(key) + get_step() / 2 : find_row(key);
}

vec2 roll_view::to_window(double along, double across) const {
  switch (direction) {
    case roll_direction::LEFT:
      break;
    case roll_direction::RIGHT:
      return {static_cast<float>(width - along), static_cast<float>(across)};
    case roll_direction::DOWN:
      return {static_cast<float>(width - across), static_cast<float>(bottom - along)};
    case roll_direction::UP:
      return {static_cast<float>(width - across), static_cast<float>(top + along)};
  }
  return {static_cast<float>(along), static_cast<float>(across)};
}

point roll_view::from_window(const point& position) const {
  switch (direction) {
    case roll_direction::LEFT:
      break;
    case roll_direction::RIGHT:
      return {width - position.x, position.y};
    case roll_direction::DOWN:
      return {bottom - position.y, width - position.x};
    case roll_direction::UP:
      return {position.y - top, width - position.x};
  }
  return position;
}

bool roll_view::contains(const point& position) const {
  return position.y < bottom && position.x >= left && (!is_upright() || position.y >= top);
}

void roll_view::begin() const {
  const auto corner = to_window(0, 0);
  if (is_upright()) {
    // time goes up from the bottom when notes fall
    ctr.gfx.begin_turn(corner, direction == roll_direction::DOWN);
  }
  else if (direction == roll_direction::RIGHT) {
    ctr.gfx.begin_mirror(corner);
  }
}

void roll_view::end() const { ctr.gfx.end_turn(); }
