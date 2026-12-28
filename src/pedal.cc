#include "pedal.h"

#include <algorithm>
#include <cmath>

#include "define.h"
#include "enum.h"
#include "wrap.h"

bool is_pedal_down(const vector<pedal_span>& spans, double time) {
  const auto next = std::ranges::upper_bound(spans, time, {}, &pedal_span::begin);
  return next != spans.begin() && time < std::prev(next)->end;
}

void draw_pedal_strip(const vector<pedal_span>& spans, const roll_view& view, const time_axis& axis) {
  constexpr int thickness = 4;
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
    drawRectangle(left, view.get_breadth() - thickness, std::max(1, right - left), thickness, ctr.bgMeasure,
                  held ? 255 : alpha);
  }
}

void draw_pedal_sign(const rect& area, bool down) {
  constexpr int size = 120;
  constexpr int margin = 10;
  constexpr double ascent = 0.5;  // share of the size over the baseline
  constexpr int alpha = 50;
  const int y = area.y + area.height - margin - static_cast<int>(std::lround(ascent * size));
  drawSymbol(SYM_PEDAL, size, area.x + margin, y, ctr.bgColor2, down ? 255 : alpha);
}
