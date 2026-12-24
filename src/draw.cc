#include "draw.h"

#include <algorithm>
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
  // centered by what is drawn of the glyphs rather than by their lines
  const glyph letter = ctr.getFont(DEFAULT_FONT, size).get_glyph(name[0]);
  const int top = std::lround(center.y - letter.height / 2.0);
  if (name.size() < 2) {
    drawTextEx(name, std::lround(center.x - letter.width / 2.0) - letter.offset_x, top - letter.offset_y, col,
               alpha, size);
    return;
  }

  constexpr float symbol_scale = 4.6f;
  const bool is_flat = name[1] == 'b';
  const int symbol = is_flat ? SYM_ACC_FLAT : SYM_ACC_SHARP;
  const int symbol_size = std::lround(symbol_scale * size);
  const glyph accidental = ctr.getFont(GLYPH_FONT, symbol_size).get_glyph(symbol);
  const int gap = std::max(1L, std::lround(0.07 * size));
  const int x = std::lround(center.x - (letter.width + gap + accidental.width) / 2.0);
  drawTextEx(name.substr(0, 1), x - letter.offset_x, top - letter.offset_y, col, alpha, size);
  // sharps are centered on the letter, and flats stand on its baseline
  const int symbol_top = top + (letter.height - accidental.height) / (is_flat ? 1 : 2);
  drawSymbol(symbol, symbol_size, x + letter.width + gap - accidental.offset_x,
             symbol_top - accidental.offset_y, col, alpha);
}

bool is_near_line(const point& at, const vec2& from, const vec2& to, bool curved) {
  constexpr double reach = 4;
  if (at.x < from.x - reach || at.x > to.x + reach) {
    return false;
  }
  const double span_x = std::max(1.0f, to.x - from.x);
  const double span_y = to.y - from.y;
  const auto find_y = [&](double ratio) {
    ratio = std::clamp(ratio, 0.0, 1.0);
    if (curved) {
      ratio = ratio < 0.5 ? 4 * std::pow(ratio, 3) : 1 - std::pow(2 - 2 * ratio, 3) / 2;
    }
    return from.y + span_y * ratio;
  };
  // a steep line passes many rows between two columns
  const double before = find_y((at.x - 1 - from.x) / span_x);
  const double after = find_y((at.x + 1 - from.x) / span_x);
  const double slope = (after - before) / 2;
  const double y = find_y((at.x - from.x) / span_x);
  return std::abs(at.y - y) <= reach * std::sqrt(1 + slope * slope) &&
         at.y >= std::min(from.y, to.y) - reach && at.y <= std::max(from.y, to.y) + reach;
}
