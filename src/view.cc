#include "view.h"

#include <cmath>

#include "data.h"
#include "define.h"

namespace {

constexpr int white_key_count = 52;
constexpr double white_keys_per_octave = 7;
constexpr int first_c = 24;
// white keys left of it
constexpr int first_c_place = 2;

}  // namespace

roll_view::roll_view(int width, int top, int bottom, int menu_height, roll_direction direction)
    : width(width), top(top), bottom(bottom), menu_height(menu_height), direction(direction) {}

double roll_view::find_slot(int key, double width) {
  const double white_width = width / white_key_count;
  return white_width * (first_c_place + (key - first_c) * white_keys_per_octave / TONIC_COUNT);
}

double roll_view::get_slot_width(double width) {
  return width / white_key_count * white_keys_per_octave / TONIC_COUNT;
}

double roll_view::find_row(int key) const {
  if (is_upright()) {
    return width - find_slot(key + 1, width);
  }
  return bottom - (bottom - top) * static_cast<double>(key - MIN_NOTE_IDX + 3) / (NOTE_RANGE + 4);
}

double roll_view::get_row_size() const {
  if (is_upright()) {
    // a gap between neighbors
    return get_slot_width(width) - 1;
  }
  return (bottom - menu_height) / static_cast<double>(NOTE_RANGE);
}

double roll_view::get_step() const { return is_upright() ? get_slot_width(width) : get_side_step(); }

double roll_view::get_side_step() const { return (bottom - top) / static_cast<double>(NOTE_RANGE + 4); }

double roll_view::find_line(int key) const {
  return is_upright() ? find_row(key) + get_slot_width(width) / 2 : find_row(key);
}

vec2 roll_view::to_window(double along, double across) const {
  if (!is_upright()) {
    return {static_cast<float>(along), static_cast<float>(across)};
  }
  const double y = direction == roll_direction::DOWN ? bottom - along : top + along;
  return {static_cast<float>(width - across), static_cast<float>(y)};
}

point roll_view::from_window(const point& position) const {
  if (!is_upright()) {
    return position;
  }
  return {direction == roll_direction::DOWN ? bottom - position.y : position.y - top, width - position.x};
}

bool roll_view::contains(const point& position) const {
  return position.y < bottom && (!is_upright() || position.y >= top);
}

void roll_view::begin() const {
  if (is_upright()) {
    const bool down = direction == roll_direction::DOWN;
    // time goes up from the bottom when notes fall
    ctr.gfx.begin_turn({static_cast<float>(width), static_cast<float>(down ? bottom : top)}, down);
  }
}

void roll_view::end() const { ctr.gfx.end_turn(); }
