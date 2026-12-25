#include "spectrum.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "define.h"
#include "wrap.h"

using std::vector;

int draw_spectrum(const fftController& fft, const note_scene& scene, const rect& area, const point& mouse,
                  int selected) {
  // scaled so the bars average about the height the old spectrum's did
  const float most = 0.135 * area.height;
  const float base = area.y + area.height;
  const vector<float>& heights = fft.get_heights();
  const vector<float>& peaks = fft.get_peaks();
  const auto& parts = fft.get_parts();
  const auto exists = [&](const fftController::bin_part& part) { return part.note < ctr.getNoteCount(); };
  const auto find_x = [&](int bin) { return area.x + fftController::bin_spacing * (bin + 1); };

  int hovered = -1;
  for (int bin = 0; bin < fft.get_bin_count() && hovered == -1; bin++) {
    if (std::abs(mouse.x - find_x(bin)) > fftController::bin_spacing / 2) {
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

  constexpr int half_width = 1;
  constexpr int width = 2 * half_width + 1;
  // bars are darker towards the bottom
  constexpr float base_alpha = 120;
  const auto find_shade = [](const colorRGB& col, float alpha) {
    return rgba{static_cast<unsigned char>(col.r), static_cast<unsigned char>(col.g),
                static_cast<unsigned char>(col.b), static_cast<unsigned char>(alpha)};
  };
  for (int bin = 0; bin < fft.get_bin_count(); bin++) {
    const float left = find_x(bin) - half_width;
    const float right = left + width;
    const float height = heights[bin] * most;
    // each note's share stacks from the bottom
    float below = 0;
    for (const auto& part : parts[bin]) {
      const float bottom = base - below * height;
      const float low_alpha = std::lerp(base_alpha, 255.0f, std::min(below, 1.0f));
      below += part.share;
      const float top = base - below * height;
      if (!exists(part) || height <= 0) {
        continue;
      }
      const colorRGB& col = scene.get_color(part.note, part.note != selected);
      const rgba low = find_shade(col, low_alpha);
      const rgba high = find_shade(col, std::lerp(base_alpha, 255.0f, std::min(below, 1.0f)));
      ctr.gfx.solid_quad({left, top}, {left, bottom}, {right, bottom}, {right, top}, high, low, low, high);
    }

    // recent peaks float above, in the color of the top note
    const float gap = (peaks[bin] - heights[bin]) * most;
    if (gap > 2 && !parts[bin].empty() && exists(parts[bin].back())) {
      const float alpha = 255 * std::min(1.0f, (gap - 2) / 4);
      drawRectangle(left, std::round(base - peaks[bin] * most), width, 2,
                    scene.get_color(parts[bin].back().note, true), alpha);
    }
  }
  return hovered;
}
