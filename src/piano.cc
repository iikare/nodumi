#include "piano.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

#include "define.h"
#include "lerp.h"
#include "view.h"
#include "wrap.h"

namespace {

constexpr int white_count = 52;
// in widths, where a keyboard below the notes is shorter to leave room for them
constexpr double white_depth = 4.2;
constexpr double upright_depth = 6.5;
constexpr bool is_black(int key) { return (0b010101001010 >> (key % TONIC_COUNT)) & 1; }

const colorRGB white_col(236, 234, 230);
const colorRGB black_col(24, 24, 27);
const colorRGB gap_col(70, 70, 74);

}  // namespace

int find_piano_depth(int length, int room, bool upright) {
  constexpr double most_room = 0.24;
  const double white_width = static_cast<double>(length) / white_count;
  return std::min((upright ? upright_depth : white_depth) * white_width, most_room * room);
}

void draw_piano(const note_scene& scene, const rect& area, bool upright) {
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

  // along the keys from the lowest one, and from their back to the front edge
  const int length = upright ? area.height : area.width;
  const int depth = upright ? area.width : area.height;
  const auto draw_part = [&](int first, int last, int back, int front, const colorRGB& col, int alpha = 255) {
    if (upright) {
      drawRectangle(area.x + depth - front, area.y + length - last, front - back, last - first, col, alpha);
    }
    else {
      drawRectangle(area.x + first, area.y + back, last - first, front - back, col, alpha);
    }
  };

  const double white_width = static_cast<double>(length) / white_count;
  draw_part(0, length, 0, depth, gap_col);

  constexpr int most_size = 13;
  constexpr int least_size = 9;
  constexpr int least_width = 20;
  // leaves a pixel free above and below in a key that lies on its side
  const int label_size = upright ? std::min(most_size, static_cast<int>(white_width) - 2) : most_size;
  const bool has_labels = upright ? label_size >= least_size : white_width >= least_width;
  struct key_label {
    string name;
    double middle;
    int edge;
  };
  std::vector<key_label> labels;

  int place = 0;
  for (int key = MIN_NOTE_IDX; key <= MAX_NOTE_IDX; key++) {
    if (is_black(key)) {
      continue;
    }
    const int first = std::lround(place * white_width);
    const int last = std::lround((place + 1) * white_width);
    place++;
    const bool down = lit[key] != -1;
    // the front edge can't be seen on a key that is down
    const int edge = down ? 1 : 3;
    const colorRGB col = down ? scene.get_color(lit[key], true) : white_col;
    draw_part(first, last - 1, 0, depth, colorLERP(col, black_col, 0.25));
    draw_part(first, last - 1, 0, depth - edge, col);

    if (has_labels && key % TONIC_COUNT == 0) {
      labels.push_back({"C" + std::to_string(key / TONIC_COUNT - 1), (first + last - 1) / 2.0, edge});
    }
  }
  // after all white keys, which would cover what reaches past its own key
  for (const auto& [name, middle, edge] : labels) {
    if (upright) {
      const double top = area.y + length - middle - ctr.getFont(DEFAULT_FONT, label_size).find_middle(name).y;
      drawTextEx(name, area.x + edge + 3, std::lround(top), black_col, 170, label_size);
    }
    else {
      const vec2 extent = measureTextEx(name, label_size);
      drawTextEx(name, std::lround(area.x + middle - extent.x / 2), area.y + depth - edge - extent.y - 3,
                 black_col, 170, label_size);
    }
  }
  const double black_width = roll_view::get_slot_width(length);
  const int black_depth = std::lround(0.62 * depth);
  for (int key = MIN_NOTE_IDX; key <= MAX_NOTE_IDX; key++) {
    if (!is_black(key)) {
      continue;
    }
    const double slot = roll_view::find_slot(key, length);
    const int first = std::lround(slot);
    const int last = std::lround(slot + black_width);
    const bool down = lit[key] != -1;
    const int edge = down ? 2 : 5;
    const colorRGB col = down ? scene.get_color(lit[key], true) : black_col;
    draw_part(first, last, 0, black_depth, black_col);
    draw_part(first + 1, last - 1, 0, black_depth - edge, down ? col : colorLERP(col, white_col, 0.12));
  }
  // what stands behind the keys leaves a shadow
  constexpr int shadow = 4;
  for (int i = 0; i < shadow; i++) {
    draw_part(0, length, i, i + 1, black_col, 150 - 36 * i);
  }
}
