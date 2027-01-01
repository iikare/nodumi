#include <algorithm>
#include <cmath>
#include <limits>

#include "define.h"
#include "enum.h"
#include "sheetctr.h"
#include "wrap.h"

namespace {

// leland's eighth flag (stem up) traced from the font, in px from the stem tip, tail widened to about 1.7px
constexpr int flag_trace_len = 11;
constexpr float flag_outer[flag_trace_len][2] = {
    {1.0f, -0.3f},  {1.4f, 1.4f},   {2.4f, 3.8f},   {3.6f, 6.0f},   {5.8f, 9.2f},  {8.2f, 12.4f},
    {10.2f, 15.5f}, {11.3f, 19.5f}, {11.1f, 24.0f}, {10.2f, 28.0f}, {8.9f, 31.4f},
};
constexpr float flag_inner[flag_trace_len][2] = {
    {0.0f, 8.9f},  {0.3f, 9.3f},  {2.0f, 9.8f},  {4.0f, 11.0f}, {5.9f, 13.0f}, {7.9f, 16.3f},
    {8.9f, 18.6f}, {9.3f, 21.3f}, {9.1f, 24.6f}, {8.4f, 28.0f}, {7.6f, 30.8f},
};

}  // namespace

void sheetController::draw_measure(const sheetMeasure& dm, int measure_x, int measure_end) {
  beam_lines.resize(dm.beams.size());
  for (unsigned int b = 0; b < dm.beams.size(); ++b) {
    beam_lines[b] = find_beam_line(dm, dm.beams[b]);
  }

  // how far each chord reaches above and below the staves, so markers can stack past it
  chord_top.assign(dm.chords.size(), findStaveY(10, STAVE_TREBLE));
  chord_bottom.assign(dm.chords.size(), findStaveY(-10, STAVE_BASS));
  part_reach.assign(dm.chords.size(), {});
  accent_boxes.clear();

  for (unsigned int ch = 0; ch < dm.chords.size(); ++ch) {
    if constexpr (debug_layout) {
      drawLineEx(chord_x[ch], ctr.menuHeight + ctr.barMargin, chord_x[ch],
                 ctr.menuHeight + ctr.barMargin + 4 * ctr.barWidth + ctr.barSpacing, 1, ctr.bgNow);
    }
    for (int part = 0; part < part_count; ++part) {
      draw_group_shapes(dm, ch, part, measure_x);
    }
    draw_graces(dm, ch, false);
    draw_oob_markers(dm, ch);
    draw_accents(dm, ch);
  }
  for (unsigned int b = 0; b < dm.beams.size(); ++b) {
    draw_beam(dm, b);
  }
  for (const tuplet_mark& mark : dm.tuplet_marks) {
    draw_tuplet_mark(dm, mark);
  }
  for (unsigned int ch = 0; ch < dm.chords.size(); ++ch) {
    draw_trills(dm, ch);
  }

  const int head = getSymbolWidth(SYM_HEAD_STD);
  for (unsigned int ch = 0; ch < dm.chords.size(); ++ch) {
    for (int part = 0; part < part_count; ++part) {
      const int rest = dm.s_chordData[ch].rests[part];
      if (rest >= 0) {
        const int stave = part_stave(part);
        const int shift = dm.s_chordData[ch].rest_shift[part];
        const int rest_w = getSymbolWidth(get_rest_symbol(rest));
        const float rest_x = chord_x[ch] + (head - rest_w) / 2;
        draw_rest(rest, stave, rest_x, shift);
        // an upper voice's rest can reach above the stave
        const float y = find_rest_y(rest, stave, shift);
        if (stave == STAVE_TREBLE) {
          add_obstacle(rest_x, rest_x + rest_w, y - find_rest_extent(rest, false),
                       y + find_rest_extent(rest, true));
          chord_top[ch] = std::min(chord_top[ch], y - find_rest_extent(rest, false));
        }
        else {
          chord_bottom[ch] = std::max(chord_bottom[ch], y + find_rest_extent(rest, true));
        }
      }
      draw_group_glyphs(dm, ch, part);
    }
    draw_graces(dm, ch, true);
    draw_arpeggios(dm, ch);
  }

  // a stave silent for the whole measure gets one centered rest, shorter than a whole one in a short upbeat
  if (!dm.chords.empty()) {
    const int beats = static_cast<int>(dm.measure->beats.size()) - 1;
    const bool is_upbeat = beats > 0 && beats < dm.measure->currentTime.getTop();
    const int rest = is_upbeat && beats <= 2 ? (beats == 1 ? NOTE_QUARTER : NOTE_HALF) : NOTE_WHOLE;
    for (int stave = STAVE_TREBLE; stave <= STAVE_BASS; ++stave) {
      if (dm.bar_rest[stave]) {
        draw_rest(rest, stave, (measure_x + measure_end - head_width_exact) / 2);
      }
    }
  }
}

int sheetController::find_rest_y(int type, int stave, int shift) {
  // whole rests hang from the second line, the rest sit on the middle line
  const int line = type == NOTE_WHOLE ? (stave == STAVE_TREBLE ? 8 : -4) : (stave == STAVE_TREBLE ? 6 : -6);
  return findStaveY(line + shift, stave) + (type == NOTE_WHOLE ? 1 : 0);
}

float sheetController::find_rest_extent(int type, bool below) {
  // how far each rest glyph reaches from where it is placed, measured from leland
  switch (type) {
    case NOTE_WHOLE:
      return below ? 6 : 0;
    case NOTE_HALF:
      return below ? 1 : 6;
    case NOTE_QUARTER_DOT:
    case NOTE_QUARTER:
      return below ? 13 : 16;
    case NOTE_8:
      return below ? 10 : 8;
    case NOTE_16:
      return below ? 20 : 8;
    case NOTE_32:
      return below ? 20 : 18;
    default:
      return below ? 30 : 18;
  }
}

void sheetController::draw_rest(int type, int stave, float x, int shift) {
  const int y = find_rest_y(type, stave, shift);
  const int sym = get_rest_symbol(type);
  drawSymbol(sym, fSize, x, y - glyph_baseline, ctr.bgSheetNote);

  if (is_dotted_type(type)) {
    drawSymbol(SYM_DOT, fSize, x + getSymbolWidth(sym) + dotSpacing, y - ctr.barWidth / 2 - glyph_baseline,
               ctr.bgSheetNote);
  }
}

void sheetController::draw_oob_markers(const sheetMeasure& dm, int ch) {
  const sheetChordData& cd = dm.s_chordData[ch];
  const float x = chord_x[ch] + head_width_exact / 2;
  const float half = marker_width / 2;

  // pinned to the top and bottom edges of the sheet, out of the way of the notes
  if (cd.oob_high) {
    const float tip = ctr.menuHeight + marker_gap;
    const vec2 left[2] = {{x - half, tip + marker_height}, {x, tip}};
    const vec2 right[2] = {{x + half, tip + marker_height}, {x, tip}};
    draw_aa_strip(left, right, 2, ctr.bgSheetNote);
    add_obstacle(x - half, x + half, tip, tip + marker_height);
  }
  if (cd.oob_low) {
    const float tip = ctr.menuHeight + ctr.barHeight - marker_gap;
    const vec2 left[2] = {{x - half, tip - marker_height}, {x, tip}};
    const vec2 right[2] = {{x + half, tip - marker_height}, {x, tip}};
    draw_aa_strip(left, right, 2, ctr.bgSheetNote);
  }
}

int sheetController::find_head_x(const stem_group& g, const sheetNote* n, int anchor) {
  // a flipped notehead sits on the far side of the stem
  if (g.dir == FLAG_DOWN && n->left) {
    return anchor - getSymbolWidth(SYM_HEAD_STD);
  }
  if (g.dir != FLAG_DOWN && !n->left) {
    return anchor + getSymbolWidth(SYM_HEAD_STD);
  }
  return anchor;
}

int sheetController::find_dot_x(const sheetMeasure& dm, int ch, int part, const sheetNote* n) {
  // a dot follows whatever is on its own row, so it only moves past a flipped notehead or a lower voice right
  // beside it
  const auto& c = dm.chords[ch].second;
  const stem_group& g = dm.s_chordData[ch].groups[part];
  const int row = find_dot_row(dm, part, n->sheet_y);

  auto near_row = [&](const sheetNote* m) { return std::abs(m->sheet_y - row) <= 1; };

  int right = g.head_width;
  if (g.flipped && g.dir != FLAG_DOWN) {
    for (int i = g.first; i <= g.last; ++i) {
      if (in_part(c[i], part) && !c[i]->left && near_row(c[i])) {
        right = getSymbolWidth(SYM_HEAD_STD) + g.head_width;
      }
    }
  }
  if (part_voice(part) == 0) {
    const stem_group& lower = dm.s_chordData[ch].groups[part + 1];
    for (int i = lower.first; lower.shift > g.shift && i <= lower.last; ++i) {
      if (in_part(c[i], part + 1) && near_row(c[i])) {
        right = std::max(right, lower.shift - g.shift + lower.head_width);
      }
    }
  }
  return right + dotSpacing;
}

int sheetController::find_dots_width(int dots) {
  return dots * getSymbolWidth(SYM_DOT) + std::max(0, dots - 1) * dot_gap;
}

int sheetController::find_dot_row(const sheetMeasure& dm, int part, int sheet_y) const {
  // dots on a line move into the space above, or below for a lower voice
  if (sheet_y % 2 != 0) {
    return sheet_y;
  }
  return dm.two_voice[part_stave(part)] && part_voice(part) == 1 ? sheet_y - 1 : sheet_y + 1;
}

int sheetController::find_flag_y(const stem_group& g, int stave, float top, float bottom) {
  // stems stay close to their notes, longer only when extra flags need the room
  const int len = stem_len + (g.has_flag() ? flag_extra[g.flag_type - FLAGTYPE_8] : 0);
  const int shortest = len - (stem_len - stem_min_len);
  const int shortest_edge = len - (stem_len - stem_edge_len);
  const int lo_y = findStaveY(g.stem_lo, stave);
  const int hi_y = findStaveY(g.stem_hi, stave);

  if (g.dir == FLAG_DOWN) {
    int tip = lo_y + len;
    // pulled back to clear the other stave, but never past the shortest allowed stem
    if (g.limited) {
      tip = std::max<int>(std::min<float>(tip, g.limit), lo_y + shortest);
    }
    // even when nothing else works, a stem stops at the edge of the sheet, and short of an octave line there
    // as long as it keeps its shortest length
    const float edge = std::max<float>(bottom, lo_y + shortest_edge);
    return std::min<int>(tip, std::min(edge, find_sheet_bottom()));
  }
  int tip = hi_y - len;
  if (g.limited) {
    tip = std::min<int>(std::max<float>(tip, g.limit), hi_y - shortest);
  }
  const float edge = std::min<float>(top, hi_y - shortest_edge);
  return std::max<int>(tip, std::max(edge, find_sheet_top()));
}

void sheetController::draw_group_shapes(const sheetMeasure& dm, int ch, int part, int measure_x) {
  const stem_group& g = dm.s_chordData[ch].groups[part];
  if (g.empty()) {
    return;
  }

  const auto& c = dm.chords[ch].second;
  const int stave = part_stave(part);
  const int anchor = chord_x[ch] + g.shift;
  const bool down = g.dir == FLAG_DOWN;

  float top = findStaveY(g.hi, stave) - head_half;
  float bottom = findStaveY(g.lo, stave) + head_half;
  reach& ink = part_reach[ch][part];
  ink.add(top, bottom);

  draw_ledger_lines(dm, ch, part, anchor);

  for (int i = g.first; i <= g.last; ++i) {
    const sheetNote* n = c[i];
    if (!in_part(n, part)) {
      continue;
    }

    const int y = findStaveY(n->sheet_y, stave);
    const int head_x = find_head_x(g, n, anchor);
    const int head_sym = getSymbolType(n->display_type);
    head_boxes.push_back({static_cast<float>(head_x), static_cast<float>(head_x + getSymbolWidth(head_sym)),
                          y - head_half, y + head_half, n->oriNote});
    if (stave == STAVE_TREBLE) {
      add_obstacle(head_x, head_x + getSymbolWidth(head_sym), y - head_half, y + head_half);
    }

    if (n->has_acc()) {
      const int acc_sym = getAccType(n->displayAcc);
      const float acc_top = y - find_acc_height(acc_sym);
      const float acc_bottom = y + find_acc_depth(acc_sym);
      top = std::min(top, acc_top);
      bottom = std::max(bottom, acc_bottom);
      ink.add(acc_top, acc_bottom);
      if (stave == STAVE_TREBLE) {
        const int acc_w = getSymbolWidth(acc_sym);
        const float acc_x = anchor - g.acc_x - n->acc_x - acc_w;
        add_obstacle(acc_x, acc_x + acc_w, acc_top, acc_bottom);
      }
    }
    if (!n->tie_in && !n->tie_out) {
      continue;
    }

    const int head_w = getSymbolWidth(head_sym);
    const int tie_off = n->tie_outside ? tie_outside_offset : tie_offset;
    const float tie_y = y + (n->tie_up ? -tie_off : tie_off);
    const float flip_y = y + (n->tie_up ? tie_off : -tie_off);
    top = std::min(top, tie_y - tie_max_height);
    bottom = std::max(bottom, tie_y + tie_max_height);

    // ties around the heads run from centre to centre, ties between them from edge to edge, never from the
    // dots
    auto find_tie_end = [&](bool outside) { return outside ? head_x + head_w * 0.5f : head_x - 2.0f; };

    if (n->tie_in) {
      auto it = std::ranges::find(open_ties, n->oriNote, &open_tie::note);
      if (it != open_ties.end()) {
        const float tie_end = find_tie_end(it->outside);
        draw_tie(it->x, tie_end, it->y, it->up, it->flip_y, it->head_note, n->oriNote, it->top, it->bottom);
        open_ties.erase(it);
      }
      else {
        // the tie started on an earlier page, so it picks up from the start of the measure
        const float tie_end = find_tie_end(n->tie_outside);
        const float tie_x = std::min<float>(measure_x + 2, tie_end - tie_min_len);
        draw_tie(tie_x, tie_end, tie_y, n->tie_up, flip_y, n->oriNote, n->oriNote, find_tie_edge(n, true),
                 find_tie_edge(n, false));
      }
    }
    if (n->tie_out) {
      const float tie_x = n->tie_outside ? head_x + head_w * 0.5f : head_x + head_w + 2.0f;
      open_ties.push_back({n->oriNote, tie_x, tie_y, n->tie_up, n->tie_outside, flip_y, n->oriNote,
                           find_tie_edge(n, true), find_tie_edge(n, false)});
    }
  }

  // a duplicate hidden behind a note at the same position still carries its tie, so it lands on that note
  for (const sheetNote* hidden : c) {
    if (hidden->visible || hidden->out_of_bounds || hidden->stave != stave ||
        hidden->voice != part_voice(part) || !(hidden->tie_in || hidden->tie_out)) {
      continue;
    }
    const int sheet_y = hidden->sheet_y;
    auto twin = std::ranges::find_if(
        c, [&](const sheetNote* n) { return in_part(n, part) && n->sheet_y == sheet_y; });
    if (twin == c.end()) {
      continue;
    }

    const int head_x = find_head_x(g, *twin, anchor);
    const int head_w = getSymbolWidth(getSymbolType((*twin)->display_type));
    if (hidden->tie_in) {
      auto it = std::ranges::find(open_ties, hidden->oriNote, &open_tie::note);
      if (it != open_ties.end()) {
        draw_tie(it->x, it->outside ? head_x + head_w * 0.5f : head_x - 2.0f, it->y, it->up, it->flip_y,
                 it->head_note, (*twin)->oriNote, it->top, it->bottom);
        open_ties.erase(it);
      }
    }
    if (hidden->tie_out) {
      const int y = findStaveY(sheet_y, stave);
      const int tie_off = (*twin)->tie_outside ? tie_outside_offset : tie_offset;
      const float tie_y = y + ((*twin)->tie_up ? -tie_off : tie_off);
      const float flip_y = y + ((*twin)->tie_up ? tie_off : -tie_off);
      const float tie_x = (*twin)->tie_outside ? head_x + head_w * 0.5f : head_x + head_w + 2.0f;
      open_ties.push_back({hidden->oriNote, tie_x, tie_y, (*twin)->tie_up, (*twin)->tie_outside, flip_y,
                           (*twin)->oriNote, find_tie_edge(*twin, true), find_tie_edge(*twin, false)});
    }
  }

  if (g.has_stem()) {
    const float stem_x = find_stem_x(anchor, g.dir);
    const float base =
        down ? findStaveY(g.stem_hi, stave) + stem_attach : findStaveY(g.stem_lo, stave) - stem_attach;

    float tip = 0;
    if (g.beam >= 0) {
      const beam_line& line = beam_lines[g.beam];
      tip = line.y0 + line.slope * (stem_x - line.x0);
    }
    else {
      tip = find_flag_y(g, stave, find_stem_edge(dm, ch, ch, part, true),
                        find_stem_edge(dm, ch, ch, part, false));
    }

    drawLineEx(stem_x, base, stem_x, tip, stemWidth, ctr.bgSheetNote);
    if (g.has_flag()) {
      draw_flags(stem_x - stemWidth / 2.0f, tip, g.flag_type - FLAGTYPE_8 + 1, down);
    }
    top = std::min(top, tip);
    bottom = std::max(bottom, tip);
    ink.add(tip, tip);

    if (stave == STAVE_TREBLE) {
      const float flag_w = g.has_flag() ? getSymbolWidth(g.flag_type, g.dir) : 0;
      add_obstacle(stem_x - stemWidth / 2.0f, stem_x + stemWidth / 2.0f + flag_w, std::min(base, tip),
                   std::max(base, tip));
    }
  }

  if (stave == STAVE_TREBLE) {
    chord_top[ch] = std::min(chord_top[ch], top);
  }
  else {
    chord_bottom[ch] = std::max(chord_bottom[ch], bottom);
  }
}

void sheetController::draw_group_glyphs(const sheetMeasure& dm, int ch, int part) {
  const stem_group& g = dm.s_chordData[ch].groups[part];
  if (g.empty()) {
    return;
  }

  const colorRGB& col = ctr.bgSheetNote;
  const auto& c = dm.chords[ch].second;
  const int stave = part_stave(part);
  const int anchor = chord_x[ch] + g.shift;

  for (int i = g.first; i <= g.last; ++i) {
    const sheetNote* n = c[i];
    if (!in_part(n, part)) {
      continue;
    }

    const int y = findStaveY(n->sheet_y, stave);
    drawSymbol(getSymbolType(n->display_type), fSize, find_head_x(g, n, anchor), y - glyph_baseline, col);

    if (n->has_acc()) {
      const int acc_sym = getAccType(n->displayAcc);
      const int acc_x = anchor - g.acc_x - n->acc_x - getSymbolWidth(acc_sym);
      drawSymbol(acc_sym, fSize, acc_x, y - glyph_baseline, col);
    }

    const int dot_y = y - (find_dot_row(dm, part, n->sheet_y) - n->sheet_y) * ctr.barWidth / 2;
    for (int k = 0; k < n->dots; ++k) {
      const int dot_x = anchor + find_dot_x(dm, ch, part, n) + k * (getSymbolWidth(SYM_DOT) + dot_gap);
      drawSymbol(SYM_DOT, fSize, dot_x, dot_y - glyph_baseline, col);
    }
  }
  draw_staccato(dm, ch, part);
}

sheetController::reach sheetController::find_reach(const sheetMeasure& dm, int ch, int part) {
  const sheetChordData& cd = dm.s_chordData[ch];
  reach ink = cd.groups[part].empty() ? reach{} : part_reach[ch][part];
  if (cd.rests[part] >= 0) {
    const float y = find_rest_y(cd.rests[part], part_stave(part), cd.rest_shift[part]);
    ink.add(y - find_rest_extent(cd.rests[part], false), y + find_rest_extent(cd.rests[part], true));
  }
  return ink;
}

std::optional<float> sheetController::find_staccato_y(const sheetMeasure& dm, int ch, int part) {
  // on the side of the noteheads, in the middle of a space, unless notes of another part are there
  const stem_group& g = dm.s_chordData[ch].groups[part];
  if (!g.staccato || !g.has_stem()) {
    return std::nullopt;
  }
  const int stave = part_stave(part);
  const bool above = g.dir == FLAG_DOWN;
  const int sheet_y = above ? g.hi : g.lo;
  const int steps = sheet_y % 2 == 0 && find_ledger_count(sheet_y, stave) == 0 ? 3 : 2;
  const float y = findStaveY(above ? sheet_y + steps : sheet_y - steps, stave);
  const float size = getSymbolWidth(SYM_DOT);
  const float line = is_under_line(dm, ch, ch, part) ? octave_room : 0;
  const float top = find_sheet_top() + (stave == STAVE_TREBLE ? line : 0);
  const float bottom = find_sheet_bottom() - (stave == STAVE_BASS ? line : 0);
  if (y - size < top || y + size > bottom) {
    return std::nullopt;
  }
  for (const sheetNote* n : dm.chords[ch].second) {
    if (n->visible && !n->out_of_bounds && std::abs(findStaveY(n->sheet_y, n->stave) - y) < ctr.barWidth) {
      return std::nullopt;
    }
  }
  return y;
}

void sheetController::draw_staccato(const sheetMeasure& dm, int ch, int part) {
  const std::optional<float> place = find_staccato_y(dm, ch, part);
  if (!place) {
    return;
  }
  const float y = *place;
  const stem_group& g = dm.s_chordData[ch].groups[part];
  const int stave = part_stave(part);
  const float size = getSymbolWidth(SYM_DOT);
  const float x = chord_x[ch] + g.shift + (g.head_width - size) / 2;
  drawSymbol(SYM_DOT, fSize, x, y - glyph_baseline, ctr.bgSheetNote);
  add_obstacle(x, x + size, y - size / 2, y + size / 2);
  if (stave == STAVE_TREBLE) {
    chord_top[ch] = std::min(chord_top[ch], y - size / 2);
  }
  else {
    chord_bottom[ch] = std::max(chord_bottom[ch], y + size / 2);
  }
}

void sheetController::draw_accents(const sheetMeasure& dm, int ch) {
  if (!ctr.option.get(OPTION::SHOW_DYNAMICS)) {
    return;
  }
  const glyph& sign = ctr.getFont("LELAND", fSize).get_glyph(SYM_ACCENT);
  const sheetChordData& cd = dm.s_chordData[ch];
  const auto& c = dm.chords[ch].second;

  for (int part = 0; part < part_count; ++part) {
    const stem_group& g = cd.groups[part];
    if (g.empty() || !g.accent) {
      continue;
    }
    const int stave = part_stave(part);
    const bool treble = stave == STAVE_TREBLE;
    const float x = std::round(chord_x[ch] + g.shift + (g.head_width - sign.width) / 2.0f);

    const auto find_top = [&](bool up) {
      // past whatever belongs to the chord on that side
      const int outer = up ? g.hi : g.lo;
      const float sign_y = up ? -1 : 1;
      float edge = findStaveY(outer, stave) + sign_y * head_half;
      const auto pass = [&](float y) { edge = up ? std::min(edge, y) : std::max(edge, y); };
      if (g.has_stem() && up == (g.dir != FLAG_DOWN)) {
        pass(up ? part_reach[ch][part].top : part_reach[ch][part].bottom);
      }
      else if (const std::optional<float> dot = find_staccato_y(dm, ch, part)) {
        pass(*dot + sign_y * getSymbolWidth(SYM_DOT) / 2);
      }
      for (const sheetNote* n : c) {
        if (in_part(n, part) && n->sheet_y == outer && (n->tie_in || n->tie_out) && n->tie_outside &&
            n->tie_up == up) {
          pass(findStaveY(outer, stave) + sign_y * (tie_outside_offset + accent_tie_room));
        }
      }

      // in the middle of a space when the whole stave is further out
      const float top_line = findStaveY(treble ? 10 : -2, stave);
      const float bottom_line = findStaveY(treble ? 2 : -10, stave);
      const float near = up ? bottom_line : top_line;
      if (up ? edge > near : edge < near) {
        const float closest = edge + sign_y * (accent_pad + sign.height / 2.0f);
        const float spaces = std::ceil(sign_y * (closest - near) / ctr.barWidth - 0.5f) + 0.5f;
        return std::round(near + sign_y * spaces * ctr.barWidth - sign.height / 2.0f);
      }

      // or else past the stave
      pass(up ? top_line : bottom_line);
      return std::round(up ? edge - accent_pad - sign.height : edge + accent_pad);
    };
    const auto fits = [&](float top) {
      const float bottom = top + sign.height;
      const float line = is_under_line(dm, ch, ch, part) ? octave_room : 0;
      const float marker = marker_gap + marker_height;
      const float highest = treble ? find_sheet_top() + std::max(line, cd.oob_high ? marker : 0)
                                   : findStaveY(2, STAVE_TREBLE) + accent_pad;
      const float lowest = treble ? findStaveY(-2, STAVE_BASS) - accent_pad
                                  : find_sheet_bottom() - std::max(line, cd.oob_low ? marker : 0);
      if (top < highest || bottom > lowest) {
        return false;
      }
      for (int other = 0; other < part_count; ++other) {
        const reach ink = find_reach(dm, ch, other);
        if (other != part && ink.top < bottom + accent_pad && ink.bottom > top - accent_pad) {
          return false;
        }
      }
      return true;
    };

    // on the side of the noteheads, or of the stem with two voices
    const bool voiced = dm.two_voice[stave];
    bool up = voiced ? part_voice(part) == 0 : g.dir == FLAG_DOWN;
    float top = find_top(up);
    if (!fits(top)) {
      up = !up;
      top = find_top(up);
      if (voiced || !fits(top)) {
        continue;
      }
    }

    const float bottom = top + sign.height;
    drawSymbol(SYM_ACCENT, fSize, x - sign.offset_x, top - sign.offset_y, ctr.bgSheetNote);
    const sheetNote* outer = c[up ? g.last : g.first];
    const head_box box = {x, x + sign.width, top, bottom, outer->oriNote};
    accent_boxes.push_back(box);
    head_boxes.push_back(box);
    part_reach[ch][part].add(top, bottom);
    if (treble) {
      chord_top[ch] = std::min(chord_top[ch], top);
      add_obstacle(x, x + sign.width, top, bottom);
    }
    else {
      chord_bottom[ch] = std::max(chord_bottom[ch], bottom);
    }
  }
}

void sheetController::draw_flags(float x, float tip, int count, bool down, float scale) {
  // the font's flags have hairline tails that break up at this size, so a thickened trace is drawn instead
  const float scale_y = (count == 1 ? flag_scale_single : flag_scale_stacked) * scale;
  const float dir = down ? -1.0f : 1.0f;

  for (int k = 0; k < count; ++k) {
    const float y0 = tip + dir * k * flag_step * scale;
    vec2 outer[flag_trace_len];
    vec2 inner[flag_trace_len];
    for (int i = 0; i < flag_trace_len; ++i) {
      outer[i] = {x + flag_outer[i][0] * scale, y0 + dir * flag_outer[i][1] * scale_y};
      inner[i] = {x + flag_inner[i][0] * scale, y0 + dir * flag_inner[i][1] * scale_y};
    }
    draw_aa_strip(outer, inner, flag_trace_len, ctr.bgSheetNote);
  }
}

void sheetController::draw_ledger_lines(const sheetMeasure& dm, int ch, int part, int anchor) {
  const auto& c = dm.chords[ch].second;
  const stem_group& g = dm.s_chordData[ch].groups[part];
  const int stave = part_stave(part);
  const int top_line = stave == STAVE_TREBLE ? 10 : -2;
  const int bottom_line = stave == STAVE_TREBLE ? 2 : -10;

  // each ledger line only reaches across the noteheads at or beyond it
  auto draw_ledger = [&](int line, bool above) {
    float x0 = std::numeric_limits<float>::max();
    float x1 = std::numeric_limits<float>::lowest();
    for (int i = g.first; i <= g.last; ++i) {
      const sheetNote* n = c[i];
      if (!in_part(n, part)) {
        continue;
      }
      const int sheet_y = n->sheet_y;
      if (above ? sheet_y < line : sheet_y > line) {
        continue;
      }
      const int head_x = find_head_x(g, n, anchor);
      x0 = std::min<float>(x0, head_x - ledger_ext);
      x1 = std::max<float>(x1, head_x + getSymbolWidth(getSymbolType(n->display_type)) + ledger_ext);
    }
    if (x0 >= x1) {
      return;
    }
    const int y = findStaveY(line, stave);
    drawLineEx(x0, y, x1, y, 1, ctr.bgSheetNote);
    if (above && stave == STAVE_TREBLE) {
      add_obstacle(x0, x1, y - 1, y + 1);
    }
  };

  for (int line = top_line + 2; line <= g.hi; line += 2) {
    draw_ledger(line, true);
  }
  for (int line = bottom_line - 2; line >= g.lo; line -= 2) {
    draw_ledger(line, false);
  }
}
