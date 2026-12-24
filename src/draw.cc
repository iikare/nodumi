#include "draw.h"

#include <cmath>

// valid label format:
//   | label[0]    | key
//   | label[1]    | accidental (if exist, "#" or "b")
//   | label[2..n] | not considered
void drawNoteLabel(string label, int x, int y, int size, int sym_size, const colorRGB& col) {
  if (label.length() > 0 && any_of(label[1], 'b', '#')) {
    drawTextEx(label.substr(0, 1), x, y, col);
    x += measureTextEx(label.substr(0, 0)).x + 6;

    int ksSym = SYM_ACC_SHARP;
    int ksWidth = 5;
    int ksYOffset = 31;
    if (label[1] == 'b') {
      ksSym = SYM_ACC_FLAT;
      ksWidth = 4;
      ksYOffset = 29;
    }
    drawSymbol(ksSym, sym_size, x, y - ksYOffset, col);
    x += ksWidth;

    drawTextEx(label.substr(2, label.length() - 1), x, y, col, 255, size);
  }
  else {
    drawTextEx(label, x, y, col, 255, size);
  }
}

void draw_key_name(const string& name, const vec2& center, int size, const colorRGB& col,
                   unsigned char alpha) {
  const string letter = name.substr(0, 1);
  const vec2 extent = measureTextEx(letter, size);
  const bool has_accidental = name.size() > 1;
  const float accidental_width = has_accidental ? 0.36f * size : 0;
  const int x = std::lround(center.x - (extent.x + accidental_width) / 2);
  const int y = std::lround(center.y - extent.y / 2);
  drawTextEx(letter, x, y, col, alpha, size);
  if (has_accidental) {
    // sized and placed as in drawNoteLabel
    constexpr float symbol_scale = 5.3f;
    const bool is_flat = name[1] == 'b';
    const float up = (is_flat ? 2.07f : 2.21f) * size;
    drawSymbol(is_flat ? SYM_ACC_FLAT : SYM_ACC_SHARP, std::lround(symbol_scale * size),
               x + extent.x + 0.04f * size, y - up, col, alpha);
  }
}
