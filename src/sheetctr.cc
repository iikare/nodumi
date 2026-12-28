#include "sheetctr.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>

#include "define.h"
#include "enum.h"
#include "wrap.h"

int sheetController::findStaveY(int sheetY, int stave) const {
  if (stave == STAVE_TREBLE) {
    return ctr.barMargin + ctr.barWidth * 7 - ctr.barWidth / 2 * sheetY;
  }
  else {
    return ctr.barMargin + ctr.barSpacing + ctr.barWidth - ctr.barWidth / 2 * sheetY;
  }
}

bool sheetController::is_laid_out(const midi& stream) const {
  return displayMeasure.size() >= stream.measureMap.size();
}

void sheetController::lay_out_some(midi& stream, double max_s) {
  const auto start = std::chrono::steady_clock::now();
  while (!is_laid_out(stream)) {
    disectMeasure(stream.measureMap[displayMeasure.size()]);
    if (std::chrono::steady_clock::now() - start >= std::chrono::duration<double>(max_s)) {
      break;
    }
  }
  extend_pages();
}

void sheetController::lay_out_page(midi& stream, int measure) {
  while (!is_laid_out(stream) && sheetPageSeparator.back() < measure) {
    disectMeasure(stream.measureMap[displayMeasure.size()]);
    extend_pages();
  }
}

float sheetController::find_sheet_top() const { return ctr.menuHeight + sheet_margin; }

float sheetController::find_sheet_bottom() const {
  // the sheet's height is fixed even while it is hidden, so layout does not depend on it being shown
  return ctr.menuHeight + ctr.menuHeight + ctr.sheetHeight - sheet_margin;
}

float sheetController::find_content_width(const sheetMeasure& dm, float scale) {
  // a measure holding only tied notes is not empty
  if (dm.chords.empty()) {
    return lead_pad +
           std::max(dm.rest_ideal * scale, static_cast<float>(getSymbolWidth(SYM_REST_WHOLE)) + lead_pad);
  }

  float width = lead_pad + dm.s_chordData.front().leftWidth;
  for (const auto& cd : dm.s_chordData) {
    width += std::max(cd.ideal * scale, static_cast<float>(cd.min_space));
  }
  return width;
}

float sheetController::findMeasureWidth(int measureNum, bool includeSig, float scale) {
  return find_measure_fixed(measureNum, includeSig) + find_content_width(displayMeasure[measureNum], scale);
}

void sheetController::drawSheet() {
  const int measure = std::max(1, ctr.getCurrentMeasure());
  if (!ctr.getLiveState()) {
    lay_out_page(ctr.getStream(), measure);
  }
  const page_view view = {findSheetPageLimit(measure), ctr.getWidth(), ctr.bgSheet, ctr.bgSheetNote};
  if (view != drawn_page) {
    ctr.pushTextureMode("FB_SHEET", &ctr.sheet_layer);
    draw_layer();
    ctr.popTextureMode();
    drawn_page = view;
  }

  ctr.gfx.begin_replace_blend();
  ctr.gfx.begin_scissor(0, ctr.menuHeight, ctr.getWidth(), ctr.barHeight);
  draw_target(ctr.sheet_layer, {0, 0});
  ctr.gfx.end_scissor();
  ctr.gfx.end_blend();
  draw_playhead();
}

bool sheetController::is_on_ink(const point& at) const {
  const auto find_distance = [](const rgba& pixel, const colorRGB& col) {
    return std::hypot(pixel.r - col.r, pixel.g - col.g, pixel.b - col.b);
  };
  const vector<rgba> pixels = ctr.gfx.read_pixels(ctr.sheet_layer, {at.x - 1, at.y - 1, 3, 3});
  return std::ranges::any_of(pixels, [&](const rgba& pixel) {
    return find_distance(pixel, ctr.bgSheetNote) < find_distance(pixel, ctr.bgSheet);
  });
}

void sheetController::draw_layer() {
  const midi& stream = ctr.getStream();
  playhead_stops.clear();

  // bg
  drawRectangle(0, ctr.menuHeight, ctr.getWidth(), ctr.barHeight, ctr.bgSheet);

  const bool has_page = !displayMeasure.empty() && findSheetPageLimit(ctr.getCurrentMeasure()).first > 0 &&
                        (!ctr.getLiveState() || stream.measureMap.size() == getDisplayMeasureCount());
  // the brace glyph is a quarter as tall as its font size
  const int staves_height = ctr.barSpacing + 4 * ctr.barWidth;
  drawSymbol(SYM_STAFF_BRACE, 4 * staves_height, 17.0f,
             static_cast<float>(ctr.menuHeight + ctr.barMargin - staves_height), ctr.bgSheetNote);

  if (!has_page) {
    draw_clefs({CLEF_TREBLE, CLEF_BASS});
  }

  // the page decides where the staves end, so they are drawn after it
  const float full_end = ctr.getWidth() - ctr.sheetSideMargin;
  staff_end = full_end;
  open_end = false;
  if (has_page) {
    drawSheetPage();
  }

  // stave lines
  for (int i = 0; i < 2; i++) {
    for (int j = 0; j < 5; j++) {
      drawLineEx(ctr.sheetSideMargin, ctr.menuHeight + ctr.barMargin + i * ctr.barSpacing + j * ctr.barWidth,
                 staff_end, ctr.menuHeight + ctr.barMargin + i * ctr.barSpacing + j * ctr.barWidth, 1,
                 ctr.bgSheetNote);
    }
  }

  //// end lines
  drawLineEx(ctr.sheetSideMargin, ctr.menuHeight + ctr.barMargin, ctr.sheetSideMargin,
             ctr.menuHeight + ctr.barMargin + 4 * ctr.barWidth + ctr.barSpacing, 2, ctr.bgSheetNote);
  if (staff_end == full_end && !open_end) {
    drawLineEx(full_end, ctr.menuHeight + ctr.barMargin, full_end,
               ctr.menuHeight + ctr.barMargin + 4 * ctr.barWidth + ctr.barSpacing, 2, ctr.bgSheetNote);
  }
}

void sheetController::findSheetPages() {
  sheetPageSeparator.clear();
  sheetPageSeparator.push_back(0);

  paged_measures = 0;
  last_page_width = 0;
  drop_page();

  if (ctr.getLiveState()) {
    find_live_pages();
  }
  else {
    extend_pages();
  }
}

void sheetController::find_live_pages() {
  // live pages fill front to back and stay put once full, so only the page being played can change
  const int count = ctr.getMeasureCount();
  while (!live_pages.empty() && live_pages.back().first >= count) {
    live_pages.pop_back();
  }
  if (live_pages.empty()) {
    live_pages.push_back({0, 0});
  }

  const float max_width = ctr.getWidth() - ctr.sheetSideMargin - ctr.sheetSymbolWidth;
  float width = 0;
  for (int m = live_pages.back().shown; m < count; ++m) {
    float measure_width = findMeasureWidth(m, m == live_pages.back().shown);
    if (m > live_pages.back().first) {
      // the measure being played starts on a new page unless there is room for one like those before it
      const float expected = m + 1 == count ? find_live_width(m) : 0;
      if (width + std::max(measure_width, expected) > max_width) {
        // the measure before it stays in view when it leaves enough room
        const float last_width = findMeasureWidth(m - 1, true);
        const bool keeps = last_width + 2 * std::max(measure_width, expected) < max_width;
        live_pages.push_back({m, keeps ? m - 1 : m});
        width = keeps ? last_width : 0;
        measure_width = findMeasureWidth(m, !keeps);
      }
    }
    width += measure_width;
  }

  for (const live_page& page : live_pages) {
    if (page.first > 0) {
      sheetPageSeparator.push_back(page.first);
    }
  }
}

float sheetController::find_live_width(int measure) {
  constexpr int samples = 4;
  float width = 0;
  int count = 0;
  for (int m = measure - 1; m >= 0 && count < samples; --m) {
    if (!displayMeasure[m].chords.empty()) {
      width += findMeasureWidth(m);
      ++count;
    }
  }
  return count > 0 ? width / count : 0;
}

void sheetController::extend_pages() {
  // pages break on natural widths, then stretch to fill when drawn
  const int max_width = ctr.getWidth() - ctr.sheetSideMargin - ctr.sheetSymbolWidth;
  for (; paged_measures < static_cast<int>(displayMeasure.size()); ++paged_measures) {
    float width = findMeasureWidth(paged_measures);
    if (last_page_width + width > max_width) {
      sheetPageSeparator.push_back(paged_measures);
      last_page_width = 0;
      width = findMeasureWidth(paged_measures, true);  // include current keysig
    }
    last_page_width += width;
  }
}

pair<int, int> sheetController::findSheetPageLimit(int measureNum) const {
  // return value is inclusive in interval [min, max]
  pair<int, int> result = {0, 0};

  // treat measure 0 as measure 1
  if (measureNum == 0) {
    measureNum = 1;
  }

  if (sheetPageSeparator.empty()) {
    return result;
  }

  if (measureNum > sheetPageSeparator[sheetPageSeparator.size() - 1]) {
    result.first = sheetPageSeparator[sheetPageSeparator.size() - 1] + 1;  // is 0-indexed
    result.second = ctr.getMeasureCount();                                 // is 1-indexed
  }
  else {
    for (unsigned int i = 0; i < sheetPageSeparator.size() - 1; ++i) {
      if (measureNum > sheetPageSeparator[i]) {
        result.first = sheetPageSeparator[i] + 1;
        result.second = sheetPageSeparator[i + 1];
      }
    }
  }

  // a live page can start with the last measure of the one before
  if (ctr.getLiveState()) {
    for (const live_page& page : live_pages) {
      if (page.first + 1 == result.first) {
        result.first = page.shown + 1;
        break;
      }
    }
  }

  return result;
}

void sheetController::drawSheetPage() {
  int offset = ctr.sheetSymbolWidth;
  const midi& stream = ctr.getStream();

  pair<int, int> measureRange = findSheetPageLimit(ctr.getCurrentMeasure());
  if (measureRange.first < 1) {
    return;
  }

  // find the one stretch factor that fills the page, capped so short pages stay ragged
  const float available = ctr.getWidth() - ctr.sheetSideMargin - ctr.sheetSymbolWidth;
  float fixed_width = 0;
  for (int m = measureRange.first; m <= measureRange.second; ++m) {
    fixed_width += find_measure_fixed(m - 1, m == measureRange.first);
  }
  // a page ends with the signatures of the next one when they change there
  const measureController* next_page = !ctr.getLiveState() && measureRange.second < ctr.getMeasureCount()
                                           ? &stream.measureMap[measureRange.second]
                                           : nullptr;
  const int next_width = next_page != nullptr ? draw_signatures(*next_page, 0, false, false) : 0;
  if (next_width > 0) {
    fixed_width += next_width + sigSpacing * 2;
  }
  auto page_width = [&](float scale) {
    float width = fixed_width;
    for (int m = measureRange.first; m <= measureRange.second; ++m) {
      width += find_content_width(displayMeasure[m - 1], scale);
    }
    return width;
  };

  // only the last page of a file and live pages stay ragged, the rest are justified edge to edge,
  // and live pages never stretch so nothing moves as notes arrive
  const bool ragged = ctr.getLiveState() || measureRange.second >= ctr.getMeasureCount();
  float scale_limit = ctr.getLiveState() ? natural_scale : max_scale;
  while (!ragged && page_width(scale_limit) < available && scale_limit < natural_scale * 64) {
    scale_limit *= 2;
  }

  float scale = scale_limit;
  if (page_width(scale_limit) > available) {
    float lo = 0;
    float hi = scale_limit;
    for (int i = 0; i < 24; ++i) {
      const float mid = (lo + hi) / 2;
      if (page_width(mid) > available) {
        hi = mid;
      }
      else {
        lo = mid;
      }
    }
    scale = lo;
  }

  // a measure too long for the page is pressed together
  float squeeze = 1;
  const float over = page_width(0) - available;
  if (over > 0) {
    float least = 0;
    for (int m = measureRange.first; m <= measureRange.second; ++m) {
      for (const auto& cd : displayMeasure[m - 1].s_chordData) {
        least += cd.min_space;
      }
    }
    squeeze = least > 0 ? std::max(0.0f, 1 - over / least) : 1;
    scale = 0;
  }

  open_ties.clear();
  drawn_ties.clear();
  head_boxes.clear();
  label_obstacles.clear();
  measure_labels.clear();
  octave_spans.clear();
  page_marks.clear();
  barlines.clear();
  const bool has_dynamics = !dynamics.empty() && ctr.option.get(OPTION::SHOW_DYNAMICS);
  draw_clefs(displayMeasure[measureRange.first - 1].measure->clefs);

  int barline_x = offset;
  int music_end = ctr.getWidth() - ctr.sheetSideMargin;
  int open_octave[2] = {-1, -1};
  for (int m = measureRange.first; m <= measureRange.second; ++m) {
    const sheetMeasure& dm = displayMeasure[m - 1];

    // beginning of measure spacing (not first measure)
    if (m != measureRange.first) {
      offset += sigSpacing;
    }

    offset += draw_signatures(*dm.measure, offset, m == measureRange.first, true);

    const int measure_x = offset;
    measure_labels.push_back(
        {m, measure_x + sigSpacing / 20.0f, static_cast<float>(barline_x), m == measureRange.first});

    // lay out chord positions first, beams need every stem position up front
    float cursor = offset + lead_pad;
    if (dm.chords.empty()) {
      const float rest_w = getSymbolWidth(SYM_REST_WHOLE);
      const float space = std::max(dm.rest_ideal * scale, rest_w + lead_pad);
      draw_rest(NOTE_WHOLE, STAVE_TREBLE, cursor + (space - head_width_exact) / 2);
      draw_rest(NOTE_WHOLE, STAVE_BASS, cursor + (space - head_width_exact) / 2);
      cursor += space;
      add_playhead_stop(dm.measure->getLocation(), offset + lead_pad + head_width_exact / 2);
    }
    else {
      cursor += dm.s_chordData.front().leftWidth;
    }

    chord_x.resize(dm.chords.size());
    for (unsigned int ch = 0; ch < dm.chords.size(); ++ch) {
      chord_x[ch] = std::lround(cursor);
      bool has_begin = false;
      double begin = dm.measure->getLocation();
      for (const sheetNote* n : dm.chords[ch].second) {
        if (!n->tie_in) {
          const double note_begin = stream.notes[n->oriNote].x;
          begin = has_begin ? std::min(begin, note_begin) : note_begin;
          has_begin = true;
        }
      }
      // a measure can start with only tied notes
      if (has_begin || ch == 0) {
        add_playhead_stop(begin, chord_x[ch] + head_width_exact / 2);
      }
      cursor += std::max(dm.s_chordData[ch].ideal * scale, dm.s_chordData[ch].min_space * squeeze);
    }
    offset = std::lround(cursor);

    draw_measure(dm, measure_x, offset);
    if (has_dynamics) {
      add_page_marks(dm);
    }
    for (unsigned int ch = 0; ch < dm.chords.size(); ++ch) {
      for (int stave = STAVE_TREBLE; stave <= STAVE_BASS; ++stave) {
        if (dm.s_chordData[ch].clef_x > 0 && starts_clef(dm, stave, ch)) {
          draw_small_clef(dm.measure->last_clefs[stave], stave, chord_x[ch] - dm.s_chordData[ch].clef_x);
        }
      }
    }
    for (int stave = STAVE_TREBLE; stave <= STAVE_BASS; ++stave) {
      add_octave_span(dm, stave, open_octave[stave], offset);
    }

    // a new clef goes before the barline
    if (const measureController* next_measure = find_clef_change(m - 1); next_measure != nullptr) {
      const std::array<int, 2> clefs = find_end_clefs(dm);
      for (int stave = STAVE_TREBLE; stave <= STAVE_BASS; ++stave) {
        if (next_measure->clefs[stave] != clefs[stave]) {
          draw_small_clef(next_measure->clefs[stave], stave, offset);
        }
      }
      offset += small_clef_width + sigSpacing;
    }

    // end of measure spacing
    offset += sigSpacing;

    // end of measure bars (except the end)
    if (m != measureRange.second || next_width > 0) {
      drawLineEx(offset, ctr.menuHeight + ctr.barMargin, offset,
                 ctr.menuHeight + ctr.barMargin + 4 * ctr.barWidth + ctr.barSpacing, 2, ctr.bgSheetNote);
      barline_x = offset;
      barlines.push_back(offset);
      // double bar line on time/key changes
      const measureController& next_measure = stream.measureMap[m];
      if (!next_measure.keySignatures.empty() || !next_measure.timeSignatures.empty()) {
        offset += sigSpacing;
        drawLineEx(offset, ctr.menuHeight + ctr.barMargin, offset,
                   ctr.menuHeight + ctr.barMargin + 4 * ctr.barWidth + ctr.barSpacing, 2, ctr.bgSheetNote);
        barline_x = offset;
        barlines.push_back(offset);
      }
    }

    if (m == measureRange.second && next_width > 0) {
      music_end = barline_x;
      offset += sigSpacing + draw_signatures(*next_page, offset + sigSpacing, false, true);
      open_end = true;
    }

    // thicker double bar on final measure
    if (m == ctr.getMeasureCount()) {
      if (!ctr.getLiveState()) {
        offset += endSpacing + sigSpacing + 1;
        drawLineEx(offset, ctr.menuHeight + ctr.barMargin, offset,
                   ctr.menuHeight + ctr.barMargin + 4 * ctr.barWidth + ctr.barSpacing, 2, ctr.bgSheetNote);
        offset += sigSpacing + 2;
        drawLineEx(offset, ctr.menuHeight + ctr.barMargin, offset,
                   ctr.menuHeight + ctr.barMargin + 4 * ctr.barWidth + ctr.barSpacing + 1, endSpacing,
                   ctr.bgSheetNote);
        // a short final page ends its staves at the closing barline
        staff_end = std::min<float>(staff_end, offset);
      }
    }
  }

  // ties continuing onto the next page run to the end of the system
  const float system_end = std::min(offset, music_end) - 2;
  for (const auto& t : open_ties) {
    const float x1 = std::max(t.x + tie_min_len, system_end);
    draw_tie(t.x, x1, t.y, t.up, t.flip_y, t.head_note, t.note, t.top, t.bottom);
  }

  // so do octave lines, which then have no hook
  const int next = measureRange.second;
  for (int stave = STAVE_TREBLE; stave <= STAVE_BASS; ++stave) {
    if (open_octave[stave] >= 0 && next < ctr.getMeasureCount() &&
        find_first_octaves(displayMeasure[next], stave) == octave_spans[open_octave[stave]].octaves) {
      octave_spans[open_octave[stave]].x1 = std::max(octave_spans[open_octave[stave]].x1, system_end);
      octave_spans[open_octave[stave]].open_end = true;
    }
  }
  if (ctr.getLiveState()) {
    // nor do those that can still go on
    for (int open : open_octave) {
      if (open >= 0) {
        octave_spans[open].open_end = true;
      }
    }
  }
  for (const auto& span : octave_spans) {
    draw_octave_line(span);
  }

  place_measure_labels();
  if (has_dynamics) {
    draw_dynamics(measureRange.first - 1, measureRange.second - 1, measure_labels.front().x, system_end);
  }

  const bool last_page = next >= ctr.getMeasureCount();
  add_playhead_stop(last_page ? ctr.getLastTime() : displayMeasure[next].measure->getLocation(), system_end);
}

void sheetController::draw_playhead() {
  if (playhead_stops.empty()) {
    return;
  }
  constexpr float stem_width = 2;
  constexpr float stem_height = 5;
  constexpr float head_height = 6;
  constexpr float head_side = 4.5f;
  const float x = find_playhead_x();
  const float head = ctr.menuHeight + stem_height;
  const vec2 left[2] = {{x - head_side, head}, {x, head + head_height}};
  const vec2 right[2] = {{x + head_side, head}, {x, head + head_height}};
  draw_line_smooth(x, ctr.menuHeight, x, head, stem_width, ctr.bgNow);
  draw_aa_strip(left, right, 2, ctr.bgNow);
}

void sheetController::add_playhead_stop(double time, float x) {
  if (playhead_stops.empty() || (time > playhead_stops.back().time && x > playhead_stops.back().x)) {
    playhead_stops.push_back({time, x});
  }
}

float sheetController::find_playhead_x() {
  const auto after =
      std::upper_bound(playhead_stops.begin(), playhead_stops.end(), ctr.timeOffset,
                       [](double time, const playhead_stop& stop) { return time < stop.time; });
  if (after == playhead_stops.begin()) {
    return after->x;
  }
  const playhead_stop& last = *(after - 1);

  if (ctr.getLiveState()) {
    // the next stop isn't known in live play
    constexpr double ease_s = 0.06;
    if (live_playhead < 0 || last.x < live_playhead) {
      live_playhead = last.x;
    }
    live_playhead += (last.x - live_playhead) * (1 - std::exp(-ctr.window.get_frame_time() / ease_s));
    return live_playhead;
  }

  if (after == playhead_stops.end()) {
    return last.x;
  }
  return last.x + (after->x - last.x) * (ctr.timeOffset - last.time) / (after->time - last.time);
}
