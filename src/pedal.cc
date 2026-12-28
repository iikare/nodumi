#include "pedal.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "define.h"
#include "enum.h"
#include "wrap.h"

namespace {

constexpr int strip_thickness = 4;

string get_percent(int depth) {
  constexpr double deepest = 127;
  return std::to_string(std::lround(100 * depth / deepest)) + "%";
}

}  // namespace

bool is_pedal_down(const vector<pedal_span>& spans, double time) {
  const auto next = std::ranges::upper_bound(spans, time, {}, &pedal_span::begin);
  return next != spans.begin() && time < std::prev(next)->end;
}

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

void draw_pedal_strip(const vector<pedal_span>& spans, const roll_view& view, const time_axis& axis) {
  constexpr int gap = 2;  // least room between two presses
  constexpr int alpha = 100;
  const double now = axis.find_time(axis.now);
  const int length = view.get_length();
  // ends exactly between two pixels would flicker
  constexpr double tie_offset = 0.1;
  const auto find_column = [&](double time) {
    return static_cast<int>(std::lround(std::clamp(axis.find_place(time) - tie_offset, -1.0, length + 1.0)));
  };

  auto span = std::ranges::upper_bound(spans, axis.find_time(0), {}, &pedal_span::end);
  for (; span != spans.end(); ++span) {
    const int left = find_column(span->begin);
    if (left >= length) {
      break;
    }
    int right = find_column(span->end);
    if (const auto next = std::next(span); next != spans.end()) {
      right = std::min(right, find_column(next->begin) - gap);
    }
    const bool held = span->begin <= now && now < span->end;
    drawRectangle(left, view.get_breadth() - strip_thickness, std::max(1, right - left), strip_thickness,
                  ctr.bgMeasure, held ? 255 : alpha);
  }
}

void draw_pedal_depth(int depth, const roll_view& view, const time_axis& axis) {
  if (depth == 0) {
    return;
  }
  constexpr double gap = 4;
  const string label = get_percent(depth);
  const vec2 size = measureTextEx(label);
  // from this corner, the label goes on along time and toward higher keys
  const double across = view.get_breadth() - strip_thickness - gap;
  const vec2 corner = view.to_window(axis.now + gap, across);
  const vec2 inside = view.to_window(axis.now + gap + 1, across - 1);
  const float x = inside.x < corner.x ? corner.x - size.x : corner.x;
  const float y = inside.y < corner.y ? corner.y - size.y : corner.y;
  drawTextEx(label, std::lround(std::clamp(x, 0.0f, ctr.getWidth() - size.x)), std::lround(y), ctr.bgColor2);
}

void draw_pedal_sign(const rect& area, bool down, int depth) {
  constexpr int size = 120;
  constexpr int margin = 10;
  constexpr double ascent = 0.5;  // share of the size over the baseline
  constexpr int alpha = 50;
  const int y = area.y + area.height - margin - static_cast<int>(std::lround(ascent * size));
  drawSymbol(SYM_PEDAL, size, area.x + margin, y, ctr.bgColor2, down ? 255 : alpha);
  if (depth > 0) {
    constexpr int gap = 6;
    const string label = get_percent(depth);
    const glyph& sign = ctr.getFont(GLYPH_FONT, size).get_glyph(SYM_PEDAL);
    drawTextEx(label, area.x + margin + sign.offset_x + sign.width + gap,
               area.y + area.height - margin - static_cast<int>(std::lround(measureTextEx(label).y)),
               ctr.bgColor2);
  }
}
