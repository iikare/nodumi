#include "piano.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

#include "define.h"
#include "lerp.h"
#include "view.h"
#include "wrap.h"

namespace {

constexpr int white_count = 52;
constexpr bool is_black(int key) { return (0b010101001010 >> (key % TONIC_COUNT)) & 1; }

const colorRGB white_col(236, 234, 230);
const colorRGB black_col(24, 24, 27);
const colorRGB gap_col(70, 70, 74);

}  // namespace

int find_piano_height(int width, int room) {
  constexpr double length = 4.2;  // of a white key, in widths
  constexpr double most_room = 0.24;
  return std::min(length * width / white_count, most_room * room);
}

void draw_piano(const note_scene& scene, const rect& area) {
  // the newest note of each key
  std::array<int, KEY_COUNT> lit;
  lit.fill(-1);
  for (const auto& [first, last] : scene.find_notes(scene.offset - 1, scene.offset)) {
    for (int i = first; i < last; i++) {
      const note& n = scene.notes[i];
      if (scene.is_sounding(i) && n.y >= 0 && n.y < KEY_COUNT &&
          (lit[n.y] == -1 || n.x > scene.notes[lit[n.y]].x)) {
        lit[n.y] = i;
      }
    }
  }

  const double white_width = static_cast<double>(area.width) / white_count;
  const float bottom = area.y + area.height;
  drawRectangle(area.x, area.y, area.width, area.height, gap_col);
  int place = 0;
  for (int key = MIN_NOTE_IDX; key <= MAX_NOTE_IDX; key++) {
    if (is_black(key)) {
      continue;
    }
    const int left = std::lround(area.x + place * white_width);
    const int right = std::lround(area.x + (place + 1) * white_width);
    place++;
    const bool down = lit[key] != -1;
    // the front edge can't be seen on a key that is down
    const int edge = down ? 1 : 3;
    const colorRGB col = down ? scene.get_color(lit[key], true) : white_col;
    drawRectangle(left, area.y, right - left - 1, area.height, colorLERP(col, black_col, 0.25));
    drawRectangle(left, area.y, right - left - 1, area.height - edge, col);

    constexpr int label_size = 13;
    constexpr int least_width = 20;
    if (key % TONIC_COUNT == 0 && right - left >= least_width) {
      const string label = "C" + std::to_string(key / TONIC_COUNT - 1);
      const vec2 extent = measureTextEx(label, label_size);
      drawTextEx(label, std::lround((left + right - 1 - extent.x) / 2.0), bottom - edge - extent.y - 3,
                 black_col, 170, label_size);
    }
  }
  const double black_width = roll_view::get_slot_width(area.width);
  const int black_height = std::lround(0.62 * area.height);
  for (int key = MIN_NOTE_IDX; key <= MAX_NOTE_IDX; key++) {
    if (!is_black(key)) {
      continue;
    }
    const double slot = area.x + roll_view::find_slot(key, area.width);
    const int left = std::lround(slot);
    const int right = std::lround(slot + black_width);
    const bool down = lit[key] != -1;
    const int edge = down ? 2 : 5;
    const colorRGB col = down ? scene.get_color(lit[key], true) : black_col;
    drawRectangle(left, area.y, right - left, black_height, black_col);
    drawRectangle(left + 1, area.y, right - left - 2, black_height - edge,
                  down ? col : colorLERP(col, white_col, 0.12));
  }
  // what stands behind the keys leaves a shadow
  constexpr int shadow = 4;
  for (int i = 0; i < shadow; i++) {
    drawRectangle(area.x, area.y + i, area.width, 1, black_col, 150 - 36 * i);
  }
}
