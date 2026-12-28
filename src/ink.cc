#include "ink.h"

#include <algorithm>
#include <cmath>

ink_map::ink_map(const vector<rgba>& pixels, const rect& area, const colorRGB& paper, const colorRGB& ink)
    : area(area), sums(static_cast<size_t>(area.width + 1) * (area.height + 1)) {
  constexpr double faint = 3;  // least share of ink in a pixel that counts, as one in this many
  const auto find_distance = [&](const auto& col) {
    return std::abs(col.r - paper.r) + std::abs(col.g - paper.g) + std::abs(col.b - paper.b);
  };
  const double least = find_distance(ink) / faint;
  for (int y = 0; y < area.height; ++y) {
    const rgba* pixel = &pixels[static_cast<size_t>(area.height - 1 - y) * area.width];
    int row = 0;
    for (int x = 0; x < area.width; ++x) {
      row += find_distance(pixel[x]) > least;
      sums[find_place(x + 1, y + 1)] = sums[find_place(x + 1, y)] + row;
    }
  }
}

int ink_map::count(float x0, float y0, float x1, float y1) const {
  const int left = std::clamp(static_cast<int>(std::floor(x0)) - area.x, 0, area.width);
  const int right = std::clamp(static_cast<int>(std::ceil(x1)) - area.x, left, area.width);
  const int top = std::clamp(static_cast<int>(std::floor(y0)) - area.y, 0, area.height);
  const int bottom = std::clamp(static_cast<int>(std::ceil(y1)) - area.y, top, area.height);
  return sums[find_place(right, bottom)] - sums[find_place(left, bottom)] - sums[find_place(right, top)] +
         sums[find_place(left, top)];
}
