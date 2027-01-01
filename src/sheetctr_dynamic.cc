#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

#include "accents.h"
#include "define.h"
#include "enum.h"
#include "ink.h"
#include "sheetctr.h"
#include "wrap.h"

namespace {

constexpr int level_symbols[] = {SYM_DYN_PPP, SYM_DYN_PP, SYM_DYN_P,  SYM_DYN_MP,
                                 SYM_DYN_MF,  SYM_DYN_F,  SYM_DYN_FF, SYM_DYN_FFF};

}  // namespace

void sheetController::read_dynamics(const midi& stream) {
  dynamics.clear();
  accented.clear();
  if (!stream.has_few_parts() || stream.measureMap.empty()) {
    return;
  }
  vector<int> order(stream.notes.size());
  std::iota(order.begin(), order.end(), 0);
  std::ranges::stable_sort(order, {}, [&](int idx) { return stream.notes[idx].tick; });
  vector<int> velocities;
  for (const note& n : stream.notes) {
    velocities.push_back(n.velocity);
  }
  vector<int> bars;
  for (const measureController& measure : stream.measureMap) {
    bars.push_back(measure.getTick());
  }
  const auto find_marks = [&] {
    vector<loud_note> strikes;
    for (int idx : order) {
      strikes.push_back({stream.notes[idx].tick, velocities[idx]});
    }
    return find_dynamics(strikes, bars, stream.getTPQ(), is_played());
  };
  dynamics = find_marks();
  if (read_accents(stream, order, velocities)) {
    dynamics = find_marks();
  }
}

bool sheetController::read_accents(const midi& stream, const vector<int>& order, vector<int>& velocities) {
  accented.assign(stream.notes.size(), false);
  vector<struck_chord> chords[2];     // of each hand
  vector<pair<int, int>> members[2];  // notes, and the chord of each
  const note* first[2] = {nullptr, nullptr};
  for (int idx : order) {
    const note& n = stream.notes[idx];
    const int hand = find_hand(n);
    const note* start = first[hand];
    const bool together = start != nullptr && (is_played() ? n.x - start->x <= chord_spread
                                                           : to_64ths(stream, n.tick - start->tick) < 1);
    if (!together) {
      const measureController& measure = stream.measureMap[n.measure];
      const int begin = find_note_begin(stream, measure, n);
      const int beat = std::max(1, sheetMeasure::find_beat(measure.currentTime) / unit_64th);
      chords[hand].push_back({n.tick, 0, begin == 0 ? 2 : begin % beat == 0 ? 1 : 0});
      first[hand] = &n;
    }
    struck_chord& chord = chords[hand].back();
    chord.velocity = std::max(chord.velocity, n.velocity);
    members[hand].push_back({idx, chords[hand].size() - 1});
  }

  bool has_accents = false;
  for (int hand = 0; hand < 2; ++hand) {
    const vector<chord_accent> accents =
        find_accents(chords[hand], chords[1 - hand], dynamics, stream.getTPQ(), is_played());
    for (const auto& [idx, chord] : members[hand]) {
      const chord_accent& accent = accents[chord];
      if (accent.softest > 0 && velocities[idx] >= accent.softest) {
        accented[idx] = true;
        velocities[idx] = accent.level;
        has_accents = true;
      }
    }
  }
  return has_accents;
}

void sheetController::place_dynamics(sheetMeasure& dm) const {
  // each mark goes under the first chord struck once it starts
  const midi& stream = ctr.getStream();
  if (!displayMeasure.empty()) {
    const sheetMeasure& last = displayMeasure.back();
    dm.first_mark = last.first_mark + last.mark_chords.size();
  }
  size_t next = dm.first_mark;
  for (unsigned int ch = 0; ch < dm.chords.size(); ++ch) {
    for (const sheetNote* n : dm.chords[ch].second) {
      while (!n->tie_in && next < dynamics.size() && dynamics[next].tick <= stream.notes[n->oriNote].tick) {
        dm.mark_chords.push_back(ch);
        ++next;
      }
    }
  }
}

void sheetController::add_page_marks(const sheetMeasure& dm) {
  for (unsigned int i = 0; i < dm.mark_chords.size(); ++i) {
    const dynamic_mark& mark = dynamics[dm.first_mark + i];
    const float x = chord_x[dm.mark_chords[i]] + head_width_exact / 2;
    if (!page_marks.empty() && page_marks.back().x == x) {
      page_mark& same = page_marks.back();
      same.level = mark.level != no_level ? mark.level : same.level;
      same.slope = mark.slope;
      continue;
    }
    page_marks.push_back({x, mark.level, mark.slope});
  }
}

void sheetController::draw_dynamics(int first_measure, int last_measure, float begin, float end) {
  const auto starts_with_mark = [&](const sheetMeasure& dm) {
    return !dm.mark_chords.empty() && dm.mark_chords.front() == 0;
  };
  const sheetMeasure& first = displayMeasure[first_measure];
  if (first.first_mark > 0 && !starts_with_mark(first)) {
    const int slope = dynamics[first.first_mark - 1].slope;
    if (slope != 0) {
      page_marks.insert(page_marks.begin(), {begin, no_level, slope, true});
    }
  }
  if (page_marks.empty()) {
    return;
  }
  const bool ends_on_page = last_measure + 1 < static_cast<int>(displayMeasure.size()) &&
                            starts_with_mark(displayMeasure[last_measure + 1]);

  const int top = findStaveY(2, STAVE_TREBLE);
  const rect area = {0, top, ctr.getWidth(), static_cast<int>(find_sheet_bottom()) - top};
  const vector<rgba> pixels = ctr.gfx.read_pixels(ctr.sheet_layer, area);
  if (pixels.size() != static_cast<size_t>(area.width) * area.height) {
    return;
  }
  const ink_map ink(pixels, area, ctr.bgSheet, ctr.bgSheetNote);

  // marks joined by hairpins share a line
  float taken = begin;
  for (size_t from = 0, to = 0; from < page_marks.size(); from = to + 1) {
    to = from;
    while (page_marks[to].slope != 0 && to + 1 < page_marks.size()) {
      ++to;
    }
    taken = draw_dynamic_line(ink, from, to, taken, end, ends_on_page);
  }
}

float sheetController::draw_dynamic_line(const ink_map& ink, int from, int to, float taken, float end,
                                         bool ends_on_page) {
  font_face& font = ctr.getFont(GLYPH_FONT, dynamic_size);
  const float ascent = glyph_baseline * static_cast<float>(dynamic_size) / fSize;
  const auto find_glyph = [&](const page_mark& mark) -> const glyph& {
    return font.get_glyph(level_symbols[mark.level]);
  };

  // a hairpin runs between the letters at its ends
  const auto find_hairpin = [&](const vector<float>& lefts, int i) {
    const auto find_end = [&](int at, bool right) {
      const page_mark& mark = page_marks[at];
      if (mark.level == no_level) {
        return mark.x;
      }
      const float left = lefts[at - from];
      return right ? left + find_glyph(mark).width + hairpin_gap : left - hairpin_gap;
    };
    return std::array{find_end(i, true), i < to ? find_end(i + 1, false) : end};
  };

  // finds the letters of a line at a height, and how far that is from ideal
  const auto place = [&](float baseline, vector<float>& lefts) {
    float cost = 0;
    float last = taken;
    lefts.clear();
    for (int i = from; i <= to; ++i) {
      const page_mark& mark = page_marks[i];
      if (mark.level == no_level) {
        lefts.push_back(mark.x);
        continue;
      }
      const glyph& g = find_glyph(mark);
      const float top = baseline - ascent + g.offset_y;
      const float middle = std::round(mark.x - g.width / 2.0f);
      const float least = std::ceil(last + dynamic_pad);
      // marks close together can push one further than it would slide
      const int nearest = std::max(-dynamic_slide, static_cast<int>(least - middle));
      float best = 0;
      float best_cost = std::numeric_limits<float>::max();
      for (int slide = nearest; slide <= std::max(nearest, dynamic_slide); ++slide) {
        const float left = middle + slide;
        const float slide_cost =
            std::abs(slide) * dynamic_slide_cost +
            dynamic_ink_cost * ink.count(left - dynamic_pad, top - dynamic_pad, left + g.width + dynamic_pad,
                                         top + g.height + dynamic_pad);
        if (slide_cost < best_cost) {
          best = left;
          best_cost = slide_cost;
        }
      }
      cost += best_cost;
      lefts.push_back(best);
      last = best + g.width;
    }
    for (int i = from; i <= to; ++i) {
      if (page_marks[i].slope == 0) {
        continue;
      }
      const auto [x0, x1] = find_hairpin(lefts, i);
      const float top = baseline - hairpin_rise - hairpin_half - 1;
      const float bottom = baseline - hairpin_rise + hairpin_half + 1;
      int count = ink.count(x0, top, x1, bottom);
      for (const float barline : barlines) {
        if (barline > x0 && barline < x1) {
          count -= ink.count(barline - 2, top, barline + 2, bottom);
        }
      }
      cost += hairpin_ink_cost * count;
    }
    return cost;
  };

  float above = hairpin_rise + hairpin_half;
  float below = 0;
  for (int i = from; i <= to; ++i) {
    if (page_marks[i].level != no_level) {
      const glyph& g = find_glyph(page_marks[i]);
      above = std::max(above, ascent - g.offset_y);
      below = std::max(below, g.offset_y + g.height - ascent);
    }
  }

  // between the staves, or else under both
  float baseline = 0;
  float best_cost = std::numeric_limits<float>::max();
  vector<float> lefts;
  vector<float> trial;
  const auto try_heights = [&](float top, float bottom, float ideal, float extra) {
    for (float y = std::ceil(top + dynamic_pad + above); y <= bottom - below; ++y) {
      const float cost = place(y, trial) + std::abs(y - ideal) * dynamic_drop_cost + extra;
      if (cost < best_cost) {
        best_cost = cost;
        baseline = y;
        lefts.swap(trial);
      }
    }
  };
  const float gap_top = findStaveY(2, STAVE_TREBLE);
  const float gap_bottom = findStaveY(-2, STAVE_BASS);
  const float under = findStaveY(-10, STAVE_BASS);
  try_heights(gap_top, gap_bottom - dynamic_pad, (gap_top + gap_bottom) / 2 + hairpin_rise, 0);
  try_heights(under, find_sheet_bottom(), under + dynamic_pad + above, dynamic_under_cost);

  for (int i = from; i <= to; ++i) {
    const page_mark& mark = page_marks[i];
    if (mark.level != no_level) {
      const glyph& g = find_glyph(mark);
      drawSymbol(level_symbols[mark.level], dynamic_size, lefts[i - from] - g.offset_x,
                 std::lround(baseline - ascent), ctr.bgSheetNote);
      taken = lefts[i - from] + g.width;
    }
    if (mark.slope == 0) {
      continue;
    }
    const auto [x0, x1] = find_hairpin(lefts, i);
    if (x1 - x0 < hairpin_min_len) {
      continue;
    }
    const float y = baseline - hairpin_rise;
    const bool is_cut = mark.slope > 0 ? mark.is_continued : i == to && !ends_on_page;
    const float narrow = is_cut ? hairpin_half * hairpin_cut : 0;
    const float open0 = mark.slope > 0 ? narrow : hairpin_half;
    const float open1 = mark.slope > 0 ? hairpin_half : narrow;
    draw_line_smooth(x0, y - open0, x1, y - open1, 1, ctr.bgSheetNote);
    draw_line_smooth(x0, y + open0, x1, y + open1, 1, ctr.bgSheetNote);
    taken = x1;
  }
  return taken;
}
