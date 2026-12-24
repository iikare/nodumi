#include <algorithm>
#include <cmath>
#include <limits>

#include "define.h"
#include "enum.h"
#include "sheetctr.h"
#include "wrap.h"

void sheetController::add_obstacle(float x0, float x1, float top, float bottom, bool octave_line) {
  // only what rises above the treble stave can meet a measure number
  if (top < ctr.menuHeight + ctr.barMargin) {
    label_obstacles.push_back({x0, x1, top, bottom, octave_line});
  }
}

float sheetController::find_label_y(float x, float width, float ink_top, float ink_bottom, float y) const {
  // at its default height a label may sit under floating ties, but once displaced it goes over the whole
  // column, so it never ends up wedged between ties and notes; only octave lines with room under them stay
  // above it
  const auto in_column = [&](const label_obstacle& ob) {
    return ob.x1 >= x - label_pad && ob.x0 <= x + width + label_pad;
  };
  const auto is_clear = [&](float at) {
    return std::ranges::none_of(label_obstacles, [&](const label_obstacle& ob) {
      return in_column(ob) && ob.bottom > at + ink_top - label_pad && ob.top < at + ink_bottom + label_pad;
    });
  };
  if (is_clear(y)) {
    return y;
  }

  float under = y;
  float over = y;
  for (const auto& ob : label_obstacles) {
    if (in_column(ob)) {
      const float on_top = ob.top - ink_bottom - label_pad;
      over = std::min(over, on_top);
      under = ob.octave_line ? under : std::min(under, on_top);
    }
  }
  for (const float at : {under, over}) {
    if (at >= ctr.menuHeight && is_clear(at)) {
      return at;
    }
  }

  // with no room over it, the lowest gap it fits in
  for (float gap = y; gap >= ctr.menuHeight; --gap) {
    if (is_clear(gap)) {
      return gap;
    }
  }
  return over;
}

void sheetController::place_measure_labels() {
  const float default_y = ctr.menuHeight + ctr.barMargin - ctr.barWidth * 1.75f;

  // digits sit well inside the text box, so collide with their ink rather than the box
  font_face& font = ctr.getFont(DEFAULT_FONT, label_size);
  float ink_top = std::numeric_limits<float>::max();
  float ink_bottom = 0;
  for (int digit = '0'; digit <= '9'; ++digit) {
    const glyph& ink = font.get_glyph(digit);
    ink_top = std::min(ink_top, static_cast<float>(ink.offset_y));
    ink_bottom = std::max(ink_bottom, static_cast<float>(ink.offset_y + ink.height));
  }

  for (const auto& label : measure_labels) {
    const string text = to_string(label.number);
    const float width = measureTextEx(text, label_size).x;

    // slide outwards a pixel at a time, across the barline or back over the signatures,
    // and keep the spot that stays closest to the default height
    const float lo = label.first ? label.x - width - label_slide_back : label.barline - width - label_pad;
    const float hi = label.x + label_slide;
    float best_x = label.x;
    float best_y = find_label_y(label.x, width, ink_top, ink_bottom, default_y);
    for (int step = 1; best_y < default_y; ++step) {
      bool in_range = false;
      for (const float x : {label.x - step, label.x + step}) {
        if (x < lo || x > hi) {
          continue;
        }
        in_range = true;
        const float y = find_label_y(x, width, ink_top, ink_bottom, default_y);
        if (y > best_y + 0.5f) {
          best_x = x;
          best_y = y;
        }
      }
      if (!in_range) {
        break;
      }
    }

    drawTextEx(text, {best_x, std::max(best_y, static_cast<float>(ctr.menuHeight))}, ctr.bgSheetNote, 255,
               label_size);
  }
}

void sheetController::draw_tuplet_mark(const sheetMeasure& dm, const tuplet_mark& mark) {
  const int stave = part_stave(mark.part);
  int digits[2] = {SYM_TUPLET_0 + mark.number / 10, SYM_TUPLET_0 + mark.number % 10};
  const bool two_digits = mark.number >= 10;
  const float first_w = two_digits ? getGlyphWidth(digits[0], tuplet_size) : 0;
  const float text_w = first_w + getGlyphWidth(digits[1], tuplet_size);
  const float half = tuplet_text_height / 2;

  const auto draw_number = [&](float x, float y) {
    const int text_y = std::lround(y + half - glyph_baseline * static_cast<float>(tuplet_size) / fSize);
    const int text_x = std::lround(x - text_w / 2);
    if (two_digits) {
      drawSymbol(digits[0], tuplet_size, text_x, text_y, ctr.bgSheetNote);
    }
    drawSymbol(digits[1], tuplet_size, text_x + first_w, text_y, ctr.bgSheetNote);
    if (stave == STAVE_TREBLE) {
      add_obstacle(x - text_w / 2, x + text_w / 2, y - half, y + half);
    }
  };
  // whatever comes further out, such as an octave line, keeps clear of the mark
  const auto claim = [&](float top, float bottom) {
    for (int ch = mark.first; ch <= mark.last; ++ch) {
      if (stave == STAVE_TREBLE) {
        chord_top[ch] = std::min(chord_top[ch], top);
      }
      else {
        chord_bottom[ch] = std::max(chord_bottom[ch], bottom);
      }
    }
  };
  const float edge_top = find_sheet_top() + half;
  const float edge_bottom = find_sheet_bottom() - half;
  // notes and rests of a voice
  const auto find_voice_reach = [&](int ch, int part) {
    const sheetChordData& cd = dm.s_chordData[ch];
    reach ink = cd.groups[part].empty() ? reach{} : part_reach[ch][part];
    if (cd.rests[part] >= 0) {
      const float y = find_rest_y(cd.rests[part], part_stave(part), cd.rest_shift[part]);
      ink.add(y - find_rest_extent(cd.rests[part], false), y + find_rest_extent(cd.rests[part], true));
    }
    return ink;
  };
  const auto meets_other_voice = [&](float x, float y) {
    for (int ch = mark.first; ch <= mark.last; ++ch) {
      const bool beside = std::abs(chord_x[ch] + head_width_exact / 2 - x) < (head_width_exact + text_w) / 2;
      for (int part = 0; beside && part < part_count; ++part) {
        const reach ink = find_voice_reach(ch, part);
        if (part != mark.part && ink.top < y + half && ink.bottom > y - half) {
          return true;
        }
      }
    }
    return false;
  };

  if (mark.beam >= 0) {
    const beam_group& beam = dm.beams[mark.beam];
    const beam_line& line = beam_lines[mark.beam];
    const float x = (find_stem_x(stem_anchor(dm, beam, mark.first), beam.dir) +
                     find_stem_x(stem_anchor(dm, beam, mark.last), beam.dir)) /
                    2;
    const float out = tuplet_pad + half + std::abs(line.slope) * text_w / 2;
    const float beam_y = line.y0 + line.slope * (x - line.x0);
    const float y = std::clamp(mark.up ? beam_y - out : beam_y + out, edge_top, edge_bottom);
    if (!meets_other_voice(x, y)) {
      draw_number(x, y);
      claim(y - half, y + half);
      return;
    }
  }

  // the bracket follows its outer notes, moved out until it clears those between
  const float x0 = chord_x[mark.first] - 1;
  const float x1 = std::max<float>(chord_x[mark.last] + head_width_exact + 1, x0 + text_w + 4 * tuplet_gap);
  const auto find_edge = [&](int ch, bool up) {
    // rests and stave lines are cleared as well
    float edge = up ? findStaveY(stave == STAVE_TREBLE ? 10 : -2, stave)
                    : findStaveY(stave == STAVE_TREBLE ? 2 : -10, stave);
    const reach& ink = part_reach[ch][mark.part];
    if (!dm.s_chordData[ch].groups[mark.part].empty()) {
      edge = up ? std::min(edge, ink.top) : std::max(edge, ink.bottom);
    }
    const int rest = dm.s_chordData[ch].rests[mark.part];
    if (rest >= 0) {
      const float y = find_rest_y(rest, stave, dm.s_chordData[ch].rest_shift[mark.part]);
      edge = up ? std::min(edge, y - find_rest_extent(rest, false))
                : std::max(edge, y + find_rest_extent(rest, true));
    }
    return edge;
  };
  struct bracket {
    float y0;
    float slope;
    float outermost;
  };
  const auto place = [&](bool up) {
    const float first = find_edge(mark.first, up);
    const float last = find_edge(mark.last, up);
    float slope = std::clamp((last - first) / (x1 - x0), -tuplet_max_slope, tuplet_max_slope);
    if (std::abs(slope) * (x1 - x0) < 2) {
      slope = 0;
    }
    float y0 = up ? std::numeric_limits<float>::max() : std::numeric_limits<float>::lowest();
    for (int ch = mark.first; ch <= mark.last; ++ch) {
      const float x = chord_x[ch] + head_width_exact / 2;
      const float edge = find_edge(ch, up) - slope * (x - x0);
      y0 = up ? std::min(y0, edge) : std::max(y0, edge);
    }
    y0 += (up ? -1 : 1) * (tuplet_pad + half);
    const float y1 = y0 + slope * (x1 - x0);
    return bracket{y0, slope, up ? std::min(y0, y1) - half : std::max(y0, y1) + half};
  };

  // whether a rolled chord under the mark runs through the gap between the staves
  const auto rolls_across = [&] {
    for (int ch = mark.first + 1; ch <= mark.last; ++ch) {
      bool rolled[2] = {false, false};
      for (const sheetNote* n : dm.chords[ch].second) {
        rolled[n->stave] = rolled[n->stave] || (n->arpeggio >= 0 && !n->out_of_bounds);
      }
      if (rolled[STAVE_TREBLE] && rolled[STAVE_BASS]) {
        return true;
      }
    }
    return false;
  };

  bool up = mark.beam >= 0 ? !mark.up : mark.up;
  bracket line = place(up);
  // a mark that leaves the sheet or meets the other stave goes to the other side when there is room
  const auto fits = [&](const bracket& b, bool above) {
    float limit = above ? find_sheet_top() : find_sheet_bottom();
    if (above != (stave == STAVE_TREBLE)) {
      limit = above ? findStaveY(2, STAVE_TREBLE) : findStaveY(-2, STAVE_BASS);
      for (int ch = mark.first; ch <= mark.last; ++ch) {
        for (int voice = 0; voice < 2; ++voice) {
          const reach ink = find_voice_reach(ch, find_part(find_other_stave(stave), voice));
          limit = above ? std::max(limit, ink.bottom) : std::min(limit, ink.top);
        }
      }
      if (rolls_across()) {
        return false;
      }
    }
    return above ? b.outermost >= limit : b.outermost <= limit;
  };
  if (!fits(line, up) && !dm.two_voice[stave]) {
    const bracket other = place(!up);
    if (fits(other, !up)) {
      line = other;
      up = !up;
    }
  }
  line.y0 = std::round(std::clamp(line.y0, edge_top, edge_bottom)) + (line.slope == 0 ? 0.5f : 0.0f);
  const float y1 = std::clamp(line.y0 + line.slope * (x1 - x0), edge_top, edge_bottom);

  const float mid = (x0 + x1) / 2;
  const auto line_y = [&](float x) { return line.y0 + (y1 - line.y0) * (x - x0) / (x1 - x0); };
  const float text_x0 = mid - text_w / 2 - tuplet_gap;
  const float text_x1 = mid + text_w / 2 + tuplet_gap;
  const float hook = up ? tuplet_hook : -tuplet_hook;
  draw_line_smooth(x0, line.y0, text_x0, line_y(text_x0), 1, ctr.bgSheetNote);
  draw_line_smooth(text_x1, line_y(text_x1), x1, y1, 1, ctr.bgSheetNote);
  draw_line_smooth(x0, line.y0, x0, line.y0 + hook, 1, ctr.bgSheetNote);
  draw_line_smooth(x1, y1, x1, y1 + hook, 1, ctr.bgSheetNote);
  draw_number(mid, line_y(mid));
  if (stave == STAVE_TREBLE) {
    add_obstacle(x0, x1, std::min(line.y0, y1), std::max(line.y0, y1) + std::max(hook, 0.0f));
  }
  claim(std::min(line.y0, y1) - half, std::max(line.y0, y1) + half);
}
