#include "spectrum.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "define.h"
#include "wrap.h"

using std::vector;

namespace {

// between two bars, bottom part first
struct layer {
  colorRGB col;
  float left;
  float right;
};

// through b and c, with a and d on their other sides
float find_curve(float a, float b, float c, float d, float ratio) {
  const float turn = 2 * a - 5 * b + 4 * c - d + ratio * (3 * (b - c) + d - a);
  return std::max(0.0f, b + 0.5f * ratio * (c - a + ratio * turn));
}

rgba find_shade(const colorRGB& col, float alpha) {
  return {static_cast<unsigned char>(col.r), static_cast<unsigned char>(col.g),
          static_cast<unsigned char>(col.b), static_cast<unsigned char>(alpha)};
}

}  // namespace

int draw_spectrum(const fftController& fft, const note_scene& scene, const rect& area, const point& mouse,
                  int selected) {
  // scaled so the bars average about the height the old spectrum's did
  const float most = 0.135 * area.height;
  const float base = area.y + area.height;
  const vector<float>& heights = fft.get_heights();
  const vector<float>& peaks = fft.get_peaks();
  const auto& parts = fft.get_parts();
  const int count = fft.get_bin_count();
  const auto find_x = [&](double bin) {
    return static_cast<float>(area.x + fftController::bin_spacing * (bin + 1));
  };
  const auto find_value = [&](const vector<float>& values, int bin) {
    return bin < 0 || bin >= count ? 0 : values[bin] * most;
  };
  const auto exists = [&](const fftController::bin_part& part) { return part.note < ctr.getNoteCount(); };

  int hovered = -1;
  for (int bin = 0; bin < count && hovered == -1; bin++) {
    if (std::abs(mouse.x - find_x(bin)) > fftController::bin_spacing / 2.0) {
      continue;
    }
    float below = 0;
    for (const auto& part : parts[bin]) {
      const float bottom = base - below * heights[bin] * most;
      below += part.share;
      const float top = base - below * heights[bin] * most;
      if (exists(part) && mouse.y >= top && mouse.y < bottom) {
        hovered = part.note;
        break;
      }
    }
  }
  if (hovered != -1) {
    selected = hovered;
  }

  constexpr int steps = 5;
  constexpr float low_alpha = 40;
  constexpr float high_alpha = 175;
  vector<layer> layers;
  vector<strip_point> crest;
  vector<strip_point> ridge;
  const auto flush = [&](vector<strip_point>& points) {
    draw_gradient_strip(points);
    points.clear();
  };
  for (int bin = 0; bin + 1 < count; bin++) {
    if (heights[bin] <= 0 && heights[bin + 1] <= 0) {
      flush(crest);
      continue;
    }

    // parts are in the same order in every bar
    layers.clear();
    const auto add_layer = [&](const fftController::bin_part& part, float left, float right) {
      const colorRGB col = exists(part) ? scene.get_color(part.note, part.note != selected) : ctr.bgColor2;
      if (!layers.empty() && layers.back().col == col) {
        layers.back().left += left;
        layers.back().right += right;
        return;
      }
      layers.push_back({col, left, right});
    };
    const auto is_before = [](const fftController::bin_part& a, const fftController::bin_part& b) {
      return a.track != b.track ? a.track > b.track : a.note < b.note;
    };
    auto left = heights[bin] > 0 ? parts[bin].begin() : parts[bin].end();
    auto right = heights[bin + 1] > 0 ? parts[bin + 1].begin() : parts[bin + 1].end();
    const bool has_left = left != parts[bin].end();
    const bool has_right = right != parts[bin + 1].end();
    while (left != parts[bin].end() || right != parts[bin + 1].end()) {
      const bool take_left =
          right == parts[bin + 1].end() || (left != parts[bin].end() && !is_before(*right, *left));
      const bool take_right =
          left == parts[bin].end() || (right != parts[bin + 1].end() && !is_before(*left, *right));
      const auto& part = take_left ? *left : *right;
      const float left_share = take_left ? left->share : 0;
      const float right_share = take_right ? right->share : 0;
      // an empty bar takes the parts of its neighbor
      add_layer(part, has_left ? left_share : right_share, has_right ? right_share : left_share);
      left += take_left;
      right += take_right;
    }
    if (layers.empty()) {
      continue;
    }

    const float before = find_value(heights, bin - 1);
    const float from = find_value(heights, bin);
    const float to = find_value(heights, bin + 1);
    const float after = find_value(heights, bin + 2);
    float near_x = find_x(bin);
    float near_h = from;
    for (int step = 1; step <= steps; step++) {
      const float near_ratio = (step - 1) / static_cast<float>(steps);
      const float ratio = step / static_cast<float>(steps);
      const float x = find_x(bin + ratio);
      const float h = find_curve(before, from, to, after, ratio);
      float near_below = 0;
      float below = 0;
      for (const layer& l : layers) {
        const float near_top = std::min(1.0f, near_below + std::lerp(l.left, l.right, near_ratio));
        const float top = std::min(1.0f, below + std::lerp(l.left, l.right, ratio));
        const auto find_col = [&](float place) {
          return find_shade(l.col, std::lerp(low_alpha, high_alpha, place));
        };
        ctr.gfx.solid_quad({near_x, base - near_top * near_h}, {near_x, base - near_below * near_h},
                           {x, base - below * h}, {x, base - top * h}, find_col(near_top),
                           find_col(near_below), find_col(below), find_col(top));
        near_below = near_top;
        below = top;
      }
      if (crest.empty()) {
        crest.push_back({{near_x, base - near_h}, 1.6f, layers.back().col, 255 * std::min(1.0f, near_h / 3)});
      }
      crest.push_back({{x, base - h}, 1.6f, layers.back().col, 255 * std::min(1.0f, h / 3)});
      near_x = x;
      near_h = h;
    }
  }
  flush(crest);

  // recent peaks float above, in the color of the top note
  for (int bin = 0; bin < count; bin++) {
    const float peak = find_value(peaks, bin);
    const bool is_apart = peak > find_value(heights, bin) + 2;
    if (!is_apart || parts[bin].empty() || !exists(parts[bin].back())) {
      flush(ridge);
      continue;
    }
    const colorRGB& col = scene.get_color(parts[bin].back().note, true);
    if (!ridge.empty()) {
      for (int step = 1; step < steps; step++) {
        const float ratio = step / static_cast<float>(steps);
        const float h = find_curve(find_value(peaks, bin - 2), find_value(peaks, bin - 1), peak,
                                   find_value(peaks, bin + 1), ratio);
        ridge.push_back({{find_x(bin - 1 + ratio), base - h}, 1.2f, col, 110});
      }
    }
    ridge.push_back({{find_x(bin), base - peak}, 1.2f, col, 110});
  }
  flush(ridge);
  return hovered;
}
