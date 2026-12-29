#pragma once

#include "box.h"
#include "gfx_types.h"

// maps song time to places in a view
struct time_axis {
  double left;  // of time 0
  double zoom;
  double now;

  double find_place(double time) const { return left + time * zoom; }
  double find_time(double place) const { return (place - left) / zoom; }
  // seconds since the now line passed a place
  double find_age(double place) const;
  // from 1 around the now line to less further away
  float find_focus(double place, double length) const;
};

// where notes move to
enum class roll_direction { LEFT, RIGHT, DOWN, UP };

// positions go along time and across the keys, high keys first, in every direction
class roll_view {
 public:
  // top is below the menus and the sheet, and left is the width of a keyboard beside the notes
  roll_view(int width, int top, int bottom, int left, int menu_height, roll_direction direction);

  // whether notes move up or down
  bool is_upright() const { return direction == roll_direction::DOWN || direction == roll_direction::UP; }

  // in pixels
  int get_length() const {
    return is_upright() ? bottom - top : direction == roll_direction::RIGHT ? width - left : width;
  }
  int get_breadth() const { return is_upright() ? width : bottom; }
  // where the keys begin
  int get_top() const { return is_upright() ? 0 : top; }

  // near edge and thickness of the bars of a key
  double find_row(int key) const;
  double get_row_size() const;
  // distance between neighboring keys, and what it is when notes move sideways
  double get_step() const;
  double get_side_step() const;
  // center of the lines and dots of a key
  double find_line(int key) const;

  // left edge of a key at the back of a keyboard, where each is a semitone wide
  static double find_slot(int key, double width);
  static double get_slot_width(double width);

  vec2 to_window(double along, double across) const;
  point from_window(const point& position) const;
  bool contains(const point& position) const;

  // until end, shapes are drawn at positions in the view
  void begin() const;
  void end() const;

 private:
  // whether keys are where a keyboard has them
  bool has_slots() const { return is_upright() || left > 0; }
  int get_key_room() const { return is_upright() ? width : bottom - top; }

  int width;
  int top;
  int bottom;
  int left;
  int menu_height;
  roll_direction direction;
};
