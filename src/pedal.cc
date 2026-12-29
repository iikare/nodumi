#include "pedal.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "define.h"
#include "enum.h"
#include "wrap.h"

namespace {

constexpr int strip_thickness = 4;
constexpr double deepest = 127;

string get_percent(int depth) { return std::to_string(std::lround(100 * depth / deepest)) + "%"; }

// a pedal that is up is as dark as the background
int get_alpha(int depth) { return std::lround(255 * std::min(depth / deepest, 1.0)); }

}  // namespace

void add_pedal_change(vector<pedal_change>& changes, double time, int depth) {
  // the last of several at once counts
  if (!changes.empty() && changes.back().time >= time) {
    changes.pop_back();
  }
  if (depth != (changes.empty() ? 0 : changes.back().depth)) {
    changes.push_back({time, depth});
  }
}

int find_pedal_depth(const vector<pedal_change>& changes, double time) {
  const auto next = std::ranges::upper_bound(changes, time, {}, &pedal_change::time);
  return next == changes.begin() ? 0 : std::prev(next)->depth;
}

void draw_pedal_strip(const vector<pedal_change>& changes, const roll_view& view, const time_axis& axis) {
  constexpr int gap = 2;  // least room between two presses
  const int length = view.get_length();
  // measure numbers are along the lowest keys when notes fall
  const double across = view.is_upright() ? 0 : view.get_breadth() - strip_thickness;
  // ends exactly between two pixels would flicker
  constexpr double tie_offset = 0.1;
  const auto find_column = [&](double time) {
    return static_cast<int>(std::lround(std::clamp(axis.find_place(time) - tie_offset, -1.0, length + 1.0)));
  };

  auto change = std::ranges::upper_bound(changes, axis.find_time(0), {}, &pedal_change::time);
  if (change != changes.begin()) {
    --change;
  }
  int column = -1;
  int deepest_here = 0;  // since the last column drawn
  for (; change != changes.end() && column < length; ++change) {
    const auto next = std::next(change);
    if (change->depth == 0) {
      column = find_column(change->time);
      continue;
    }
    // a pedal still held in live play is known up to the now line
    int right = find_column(next != changes.end() ? next->time : axis.find_time(axis.now));
    const bool is_end = next == changes.end() || next->depth == 0;
    if (is_end && next != changes.end() && std::next(next) != changes.end()) {
      right = std::min(right, find_column(std::next(next)->time) - gap);
    }
    if (deepest_here == 0) {
      column = find_column(change->time);
    }
    deepest_here = std::max(deepest_here, change->depth);
    if (is_end) {
      right = std::max(right, column + 1);
    }
    if (right > column) {
      drawRectangle(column, across, right - column, strip_thickness, ctr.bgColor2, get_alpha(deepest_here));
      column = right;
      deepest_here = 0;
    }
  }
}

void draw_pedal_depth(int depth, const roll_view& view, const time_axis& axis) {
  if (depth == 0) {
    return;
  }
  constexpr double gap = 4;
  const string label = get_percent(depth);
  const vec2 size = measureTextEx(label);
  const bool upright = view.is_upright();
  const double length = upright ? size.y : size.x;
  const double breadth = upright ? size.x : size.y;
  // in live play, the now line can be at the end of the view
  const bool has_room = axis.now + gap + length <= view.get_length();
  const double along = has_room ? axis.now + gap : axis.now - gap - length;
  const double inset = strip_thickness + gap;
  const double across = upright ? inset : view.get_breadth() - inset - breadth;
  const vec2 near = view.to_window(along, across);
  const vec2 far = view.to_window(along + length, across + breadth);
  drawTextEx(label, std::lround(std::min(near.x, far.x)), std::lround(std::min(near.y, far.y)), ctr.bgColor2);
}

void draw_pedal_sign(const rect& area, int depth) {
  if (depth == 0) {
    return;
  }
  constexpr int size = 120;
  constexpr int margin = 10;
  constexpr double ascent = 0.5;  // share of the size over the baseline
  const int y = area.y + area.height - margin - static_cast<int>(std::lround(ascent * size));
  drawSymbol(SYM_PEDAL, size, area.x + margin, y, ctr.bgColor2, get_alpha(depth));
  constexpr int gap = 6;
  const string label = get_percent(depth);
  const glyph& sign = ctr.getFont(GLYPH_FONT, size).get_glyph(SYM_PEDAL);
  drawTextEx(label, area.x + margin + sign.offset_x + sign.width + gap,
             area.y + area.height - margin - static_cast<int>(std::lround(measureTextEx(label).y)),
             ctr.bgColor2);
}
