#include <algorithm>
#include <cmath>
#include <limits>

#include "define.h"
#include "enum.h"
#include "sheetctr.h"
#include "wrap.h"

void sheetController::avoid_ties(sheetMeasure& dm) {
  // a tie from an earlier chord runs under or over later ones, so stems crossing it turn away instead
  const int chord_count = dm.chords.size();

  struct tie_span {
    int start;
    int end;
    float y;  // the tied note, the tie bends away from it
  };

  for (int stave = STAVE_TREBLE; stave <= STAVE_BASS; ++stave) {
    // voices keep their directions
    if (dm.two_voice[stave]) {
      continue;
    }
    const int part = find_part(stave, 0);

    // only turning away from the gap between the staves, so the staves stay apart
    const bool treble = stave == STAVE_TREBLE;
    const int toward_gap = treble ? FLAG_DOWN : FLAG_UP;

    // outer ties on the gap side, which is where a stem pointing into the gap would cross them
    vector<tie_span> spans;
    for (int c = 0; c < chord_count; ++c) {
      const stem_group& g = dm.s_chordData[c].groups[part];
      if (g.empty()) {
        continue;
      }
      const auto& notes = dm.chords[c].second;
      const sheetNote* n = notes[treble ? g.first : g.last];
      if (!n->tie_out) {
        continue;
      }
      int count = 0;
      for (int i = g.first; i <= g.last; ++i) {
        count += in_part(notes[i], part);
      }
      if (count == 1 && g.dir == toward_gap) {
        continue;
      }
      int end = chord_count;
      for (int e = c + 1; e < chord_count; ++e) {
        if (std::ranges::find(dm.chords[e].second, n->oriNote, &sheetNote::oriNote) !=
            dm.chords[e].second.end()) {
          end = e;
          break;
        }
      }
      spans.push_back({c, end, static_cast<float>(findStaveY(n->sheet_y, stave))});
    }
    if (spans.empty()) {
      continue;
    }

    // a chord the tie passes under (or over) crosses it when its stemmed notes sit on the tied note's side
    auto crosses = [&](int ch) {
      const stem_group& g = dm.s_chordData[ch].groups[part];
      const float near = findStaveY(treble ? g.stem_lo : g.stem_hi, stave);
      for (const auto& span : spans) {
        if (span.start < ch && ch < span.end && (treble ? near <= span.y : near >= span.y)) {
          return true;
        }
      }
      return false;
    };
    // a beam may overshoot by as much as its stems can shorten, since it is pulled back inside the sheet when
    // drawn
    auto fits_away = [&](int first, int last, int lo, int hi, float len, float give) {
      return treble ? findStaveY(hi, stave) - len + give >= find_stem_edge(dm, first, last, part, true)
                    : findStaveY(lo, stave) + len - give <= find_stem_edge(dm, first, last, part, false);
    };
    const int away = treble ? FLAG_UP : FLAG_DOWN;

    for (auto& b : dm.beams) {
      if (b.stave != stave || b.dir != toward_gap) {
        continue;
      }
      int lo = std::numeric_limits<int>::max();
      int hi = std::numeric_limits<int>::min();
      int levels = 0;
      for (int ch : b.chords) {
        const stem_group& g = dm.s_chordData[ch].groups[part];
        lo = std::min(lo, g.stem_lo);
        hi = std::max(hi, g.stem_hi);
        levels = std::max(levels, g.flag_type - FLAGTYPE_8);
      }
      if (std::ranges::any_of(b.chords, crosses) &&
          fits_away(b.chords.front(), b.chords.back(), lo, hi,
                    beam_stem_len + levels * beam_step + beam_thickness, beam_stem_len - beam_min_len)) {
        b.dir = away;
        b.limited = false;
        for (int ch : b.chords) {
          dm.s_chordData[ch].groups[part].dir = away;
        }
      }
    }

    for (int ch = 0; ch < chord_count; ++ch) {
      stem_group& g = dm.s_chordData[ch].groups[part];
      if (g.empty() || !g.has_stem() || g.beam >= 0 || g.dir != toward_gap) {
        continue;
      }
      const int extra = g.has_flag() ? flag_extra[g.flag_type - FLAGTYPE_8] : 0;
      if (crosses(ch) && fits_away(ch, ch, g.stem_lo, g.stem_hi, stem_len + extra, 0)) {
        g.dir = away;
      }
    }
  }
}

float sheetController::find_tie_arc(float t, float shoulder) const {
  // flat at the ends' height, rising with shoulders that grow on longer ties
  return 1.0f - std::pow(std::abs(2.0f * t - 1.0f), shoulder);
}

std::array<float, 2> sheetController::find_line_shifts(float top, float bottom) const {
  // moves that clear a stave line on either side, the shorter one first
  for (int stave = STAVE_TREBLE; stave <= STAVE_BASS; ++stave) {
    for (int line = 2; line <= 10; line += 2) {
      const float y = findStaveY(stave == STAVE_TREBLE ? line : -line, stave);
      const float up = y - tie_line_clearance - bottom;
      const float down = y + 1 + tie_line_clearance - top;
      if (up < 0 && down > 0) {
        return -up < down ? std::array{up, down} : std::array{down, up};
      }
    }
  }
  return {0, 0};
}

bool sheetController::tie_hits_heads(float x0, float x1, float y, bool up, float height, float shoulder,
                                     float thickness, int start_note, int end_note) const {
  const float len = x1 - x0;
  const float sign = up ? -1.0f : 1.0f;
  for (const auto& head : head_boxes) {
    if (head.note == start_note || head.note == end_note || head.x1 <= x0 || head.x0 >= x1) {
      continue;
    }
    // the lens over the head's width, sampled at its edges and where it comes closest to the middle
    const float t0 = std::clamp((head.x0 - x0) / len, 0.0f, 1.0f);
    const float t1 = std::clamp((head.x1 - x0) / len, 0.0f, 1.0f);
    float reach_lo = std::numeric_limits<float>::max();
    float reach_hi = std::numeric_limits<float>::lowest();
    for (const float t : {t0, std::clamp(0.5f, t0, t1), t1}) {
      const float arc = find_tie_arc(t, shoulder);
      const float outer = y + sign * (height * arc + tie_end_width / 2);
      const float inner = y + sign * ((height - thickness) * arc - tie_end_width / 2);
      reach_lo = std::min({reach_lo, outer, inner});
      reach_hi = std::max({reach_hi, outer, inner});
    }
    if (reach_hi > head.y0 - tie_head_clearance && reach_lo < head.y1 + tie_head_clearance) {
      return true;
    }
  }
  return false;
}

float sheetController::find_tie_edge(const sheetNote* n, bool top) const {
  // ties stay on the sheet, and keep clear of an octave line at its edge
  const bool room = n->octaves > 0 && (n->stave == STAVE_TREBLE) == top;
  if (top) {
    return find_sheet_top() + (room ? octave_tie_room : 1);
  }
  return find_sheet_bottom() - (room ? octave_tie_room : 1);
}

void sheetController::draw_tie(float x0, float x1, float y, bool up, float flip_y, int start_note,
                               int end_note, float top, float bottom) {
  if (x1 - x0 < tie_min_len) {
    const float mid = (x0 + x1) / 2;
    x0 = mid - tie_min_len / 2;
    x1 = mid + tie_min_len / 2;
  }

  // doubled notes tied to doubled notes would stack identical ties, so only the first is drawn
  for (const auto& t : drawn_ties) {
    if (t.up == up && std::abs(t.y - y) < 3 && std::abs(t.x1 - x1) < 3 &&
        std::abs(t.x0 - x0) < tie_merge_gap) {
      return;
    }
  }
  drawn_ties.push_back({x0, x1, y, up});

  constexpr int segments = 16;
  const float len = x1 - x0;

  // longer ties rise higher but more slowly, and grow shoulders so the middle runs flatter
  const float height = std::clamp(std::sqrt(len) * 1.1f, tie_min_height, tie_max_height);
  const float shoulder = std::clamp(2.0f + len / 120.0f, 2.0f, 3.5f);
  const float thickness = std::clamp(1.1f + len * 0.002f, 1.1f, 1.5f);

  // a tie may cross stems but tries not to cross noteheads, first by reshaping and then by changing sides
  struct candidate {
    float y;
    bool up;
    float height;
  };
  // a flat tie slips between close noteheads, and when nothing fits the usual shape is kept rather than a
  // deep arc
  const float flatter = std::max(tie_min_height, height * 0.5f);
  const candidate candidates[] = {
      {y, up, height},       {y, up, flatter},       {y, up, tie_min_height},       {y, up, height * 1.6f},
      {flip_y, !up, height}, {flip_y, !up, flatter}, {flip_y, !up, tie_min_height},
  };
  // the first that misses noteheads and stays clear of an octave line, else the first missing noteheads
  auto clear_of_heads = [&](const candidate& c) {
    return !tie_hits_heads(x0, x1, c.y, c.up, c.height, shoulder, std::min(thickness, c.height * 0.7f),
                           start_note, end_note);
  };
  auto clear_of_edge = [&](const candidate& c) {
    return c.up ? c.y - c.height - tie_end_width >= top : c.y + c.height + tie_end_width <= bottom;
  };
  auto clear_of_both = [&](const candidate& c) { return clear_of_heads(c) && clear_of_edge(c); };
  auto it = std::ranges::find_if(candidates, clear_of_both);
  if (it == std::end(candidates)) {
    it = std::ranges::find_if(candidates, clear_of_heads);
  }
  candidate chosen = it == std::end(candidates) ? candidates[0] : *it;
  const float sign = chosen.up ? -1.0f : 1.0f;

  // the flat middle of a tie keeps off the stave lines
  const float outer_y = chosen.y + sign * chosen.height;
  const float inner_y = outer_y - sign * std::min(thickness, chosen.height * 0.7f);
  for (const float shift : find_line_shifts(std::min(outer_y, inner_y), std::max(outer_y, inner_y))) {
    const candidate moved = {chosen.y, chosen.up, chosen.height + sign * shift};
    if (shift != 0 && moved.height >= tie_min_height &&
        moved.height <= std::max(tie_max_height, chosen.height) &&
        std::abs(shift) <= chosen.height * tie_line_give && clear_of_both(moved)) {
      chosen = moved;
      break;
    }
  }

  const float lens = std::min(thickness, chosen.height * 0.7f);
  add_obstacle(x0, x1, chosen.up ? chosen.y - chosen.height - 1 : chosen.y,
               chosen.up ? chosen.y : chosen.y + chosen.height + 1);

  // a lens between two arcs, thick in the middle and thin at the ends
  vec2 outer[segments + 1];
  vec2 inner[segments + 1];
  for (int i = 0; i <= segments; ++i) {
    const float t = static_cast<float>(i) / segments;
    const float arc = find_tie_arc(t, shoulder);
    const float x = x0 + len * t;
    outer[i] = {x, chosen.y + sign * (chosen.height * arc + tie_end_width / 2)};
    inner[i] = {x, chosen.y + sign * ((chosen.height - lens) * arc - tie_end_width / 2)};
  }
  draw_aa_strip(outer, inner, segments + 1, ctr.bgSheetNote);
}
