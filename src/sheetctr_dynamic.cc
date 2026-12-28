#include <algorithm>
#include <cmath>
#include <limits>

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
  if (!stream.has_few_parts()) {
    return;
  }
  vector<loud_note> strikes;
  for (const note& n : stream.notes) {
    strikes.push_back({n.tick, n.velocity});
  }
  std::ranges::stable_sort(strikes, {}, &loud_note::tick);
  vector<int> bars;
  for (const measureController& measure : stream.measureMap) {
    bars.push_back(measure.getTick());
  }
  dynamics = find_dynamics(strikes, bars, stream.getTPQ(), is_played());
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
      page_marks.back().level = mark.level;
      continue;
    }
    page_marks.push_back({x, mark.level});
  }
}

void sheetController::draw_dynamics() {
  if (page_marks.empty()) {
    return;
  }

  const int top = findStaveY(2, STAVE_TREBLE);
  const rect area = {0, top, ctr.getWidth(), static_cast<int>(find_sheet_bottom()) - top};
  const vector<rgba> pixels = ctr.gfx.read_pixels(ctr.sheet_layer, area);
  if (pixels.size() != static_cast<size_t>(area.width) * area.height) {
    return;
  }
  const ink_map ink(pixels, area, ctr.bgSheet, ctr.bgSheetNote);

  float taken = 0;
  for (const page_mark& mark : page_marks) {
    taken = draw_dynamic(ink, mark, taken);
  }
}

float sheetController::draw_dynamic(const ink_map& ink, const page_mark& mark, float taken) {
  const glyph& g = ctr.getFont(GLYPH_FONT, dynamic_size).get_glyph(level_symbols[mark.level]);
  const float ascent = glyph_baseline * static_cast<float>(dynamic_size) / fSize;
  const float middle = std::round(mark.x - g.width / 2.0f);
  // marks close together can push one further than it would slide
  const int nearest = std::max(-dynamic_slide, static_cast<int>(std::ceil(taken + dynamic_pad) - middle));

  // between the staves, or else under both
  float left = 0;
  float baseline = 0;
  float best_cost = std::numeric_limits<float>::max();
  const auto try_heights = [&](float top, float bottom, float ideal, float extra) {
    const float highest = std::ceil(top + dynamic_pad + ascent - g.offset_y);
    for (float y = highest; y <= bottom - (g.offset_y + g.height - ascent); ++y) {
      const float glyph_top = y - ascent + g.offset_y;
      for (int slide = nearest; slide <= std::max(nearest, dynamic_slide); ++slide) {
        const float x = middle + slide;
        const float cost =
            std::abs(slide) * dynamic_slide_cost + std::abs(y - ideal) * dynamic_drop_cost + extra +
            dynamic_ink_cost * ink.count(x - dynamic_pad, glyph_top - dynamic_pad, x + g.width + dynamic_pad,
                                         glyph_top + g.height + dynamic_pad);
        if (cost < best_cost) {
          best_cost = cost;
          left = x;
          baseline = y;
        }
      }
    }
  };
  const float gap_top = findStaveY(2, STAVE_TREBLE);
  const float gap_bottom = findStaveY(-2, STAVE_BASS);
  const float under = findStaveY(-10, STAVE_BASS);
  try_heights(gap_top, gap_bottom - dynamic_pad, (gap_top + gap_bottom) / 2 + dynamic_rise, 0);
  try_heights(under, find_sheet_bottom(), under + dynamic_pad + ascent - g.offset_y, dynamic_under_cost);

  drawSymbol(level_symbols[mark.level], dynamic_size, left - g.offset_x, std::lround(baseline - ascent),
             ctr.bgSheetNote);
  return left + g.width;
}
