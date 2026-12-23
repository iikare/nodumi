#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#include "define.h"
#include "enum.h"
#include "sheetctr.h"
#include "wrap.h"

float sheetController::find_other_voice_bound(const sheetMeasure& dm, int first, int last, int part,
                                              int dir) {
  // the nearest edge of the other voice's notes and rests in these chords, which a stem pointing at it stops
  // short of
  const int stave = part_stave(part);
  const bool down = dir == FLAG_DOWN;
  float bound = down ? std::numeric_limits<float>::max() : std::numeric_limits<float>::lowest();
  for (int ch = first; ch <= last; ++ch) {
    const sheetChordData& cd = dm.s_chordData[ch];
    const stem_group& other = cd.groups[part ^ 1];
    const int rest = cd.rests[part ^ 1];
    const int rest_shift = cd.rest_shift[part ^ 1];
    if (!other.empty()) {
      bound = down ? std::min<float>(bound, findStaveY(other.hi, stave) - head_half)
                   : std::max<float>(bound, findStaveY(other.lo, stave) + head_half);
    }
    if (rest >= 0) {
      const float y = find_rest_y(rest, stave, rest_shift);
      bound = down ? std::min(bound, y - find_rest_extent(rest, false))
                   : std::max(bound, y + find_rest_extent(rest, true));
    }
  }
  return bound;
}

bool sheetController::clears_other_voice(const sheetMeasure& dm, int first, int last, int part, int dir,
                                         int lo, int hi, float len) {
  // a stem or beam turned towards the other voice of its stave must stop short of that voice's notes and
  // rests in every chord it reaches over, its own and those between
  const int stave = part_stave(part);
  const float bound = find_other_voice_bound(dm, first, last, part, dir);
  if (dir == FLAG_DOWN) {
    return findStaveY(lo, stave) + len + stave_clearance <= bound;
  }
  return findStaveY(hi, stave) - len - stave_clearance >= bound;
}

float sheetController::find_stem_edge(const sheetMeasure& dm, int first, int last, int part, bool top) const {
  // stems and beams reach the edge of the sheet, or stop short of it to leave room for an octave line and
  // tuplet numbers
  const bool line = (part_stave(part) == STAVE_TREBLE) == top && is_under_line(dm, first, last, part);
  const bool number = dm.s_chordData[first].groups[part].tuplet >= 0;
  const float room = (line ? octave_room : 0) + (number ? tuplet_text_height + tuplet_pad : 0);
  return top ? find_sheet_top() + room : find_sheet_bottom() - room;
}

void sheetController::keep_in_sheet(sheetMeasure& dm) {
  // stems and beams never leave the sheet, so one that would turns around when the other way fits
  auto turn = [&](int dir, int lo, int hi, int first, int last, int part, float len) {
    const int stave = part_stave(part);
    const float up_tip = findStaveY(hi, stave) - len;
    const float down_tip = findStaveY(lo, stave) + len;
    const float top = find_stem_edge(dm, first, last, part, true);
    const float bottom = find_stem_edge(dm, first, last, part, false);
    if (dir == FLAG_UP && up_tip < top && down_tip <= bottom) {
      return static_cast<int>(FLAG_DOWN);
    }
    if (dir == FLAG_DOWN && down_tip > bottom && up_tip >= top) {
      return static_cast<int>(FLAG_UP);
    }
    return dir;
  };

  // a voice turns around only when its stems, shortened as far as they may go, then stop short of the other
  // voice, and otherwise drawing shortens them against the edge of the sheet
  auto stops_short = [&](int first, int last, int part, int dir, int lo, int hi, float len, float give,
                         float& limit) {
    const int stave = part_stave(part);
    limit =
        find_other_voice_bound(dm, first, last, part, dir) + (dir == FLAG_DOWN ? -1 : 1) * stave_clearance;
    return dir == FLAG_DOWN ? findStaveY(lo, stave) + len - give <= limit
                            : findStaveY(hi, stave) - len + give >= limit;
  };

  for (auto& b : dm.beams) {
    int lo = std::numeric_limits<int>::max();
    int hi = std::numeric_limits<int>::min();
    int levels = 0;
    for (int ch : b.chords) {
      const stem_group& g = dm.s_chordData[ch].groups[b.part()];
      lo = std::min(lo, g.stem_lo);
      hi = std::max(hi, g.stem_hi);
      levels = std::max(levels, g.flag_type - FLAGTYPE_8);
    }
    const float len = beam_stem_len + levels * beam_step + beam_thickness;
    const int dir = turn(b.dir, lo, hi, b.chords.front(), b.chords.back(), b.part(), len);
    float limit = 0;
    if (dir == b.dir || (b.fixed && !stops_short(b.chords.front(), b.chords.back(), b.part(), dir, lo, hi,
                                                 len, beam_stem_len - beam_min_len, limit))) {
      continue;
    }
    b.dir = dir;
    b.limited = b.fixed;
    b.limit = limit;
    for (int ch : b.chords) {
      dm.s_chordData[ch].groups[b.part()].dir = b.dir;
    }
  }

  for (unsigned int ch = 0; ch < dm.chords.size(); ++ch) {
    for (int part = 0; part < part_count; ++part) {
      stem_group& g = dm.s_chordData[ch].groups[part];
      if (g.empty() || !g.has_stem() || g.beam >= 0) {
        continue;
      }
      const float len = stem_len + (g.has_flag() ? flag_extra[g.flag_type - FLAGTYPE_8] : 0);
      const int dir = turn(g.dir, g.stem_lo, g.stem_hi, ch, ch, part, len);
      float limit = 0;
      if (dir == g.dir) {
        continue;
      }
      if (!g.fixed) {
        g.dir = dir;
      }
      else if (stops_short(ch, ch, part, dir, g.stem_lo, g.stem_hi, len, stem_len - stem_min_len, limit)) {
        g.dir = dir;
        g.limited = true;
        g.limit = limit;
      }
    }
  }
}

void sheetController::separate_staves(sheetMeasure& dm, int (&crowded)[2]) {
  // a beam or lone stem pointing into the gap between the staves
  struct stem_unit {
    int first;
    int last;
    float tip;          // outer end as it points now
    float flipped_tip;  // outer end if it turned around
    float give;         // how far a beam can pull back towards its notes
    int strength;       // how strongly the notes prefer this direction
    int beam;
    int ch;
    int part;
    bool fixed;  // a voice's direction, which pulls back and only turns when that clears its other voice
    bool flag;   // a lone stem's flag, which reaches past the stem
    int lo;
    int hi;
    float len;
    bool done;
  };

  vector<stem_unit> units[2];
  auto sheet_top = [&](const stem_unit& u) { return find_stem_edge(dm, u.first, u.last, u.part, true); };
  auto sheet_bottom = [&](const stem_unit& u) { return find_stem_edge(dm, u.first, u.last, u.part, false); };

  auto add_unit = [&](int part, int first, int last, int beam, int ch, bool fixed, const auto& groups) {
    const int stave = part_stave(part);
    const bool treble = stave == STAVE_TREBLE;
    const int mid = treble ? 6 : -6;
    int lo = std::numeric_limits<int>::max();
    int hi = std::numeric_limits<int>::min();
    int levels = 0;
    for (const stem_group* g : groups) {
      lo = std::min(lo, g->stem_lo);
      hi = std::max(hi, g->stem_hi);
      levels = std::max(levels, g->flag_type - FLAGTYPE_8);
    }
    const float len = beam_stem_len + levels * beam_step + beam_thickness;
    const float up_tip = findStaveY(hi, stave) - len;
    const float down_tip = findStaveY(lo, stave) + len;
    // a voice's lone stem cannot turn around, so it may shorten instead
    const float give = beam >= 0 ? beam_stem_len - beam_min_len : (fixed ? stem_len - stem_min_len : 0);
    const bool flag = beam < 0 && groups.size() == 1 && groups[0]->has_flag();
    units[stave].push_back({first, last, treble ? down_tip : up_tip, treble ? up_tip : down_tip, give,
                            std::abs((hi - mid) - (mid - lo)), beam, ch, part, fixed, flag, lo, hi, len,
                            false});
  };

  // treble stems pointing down sit left of their notes and bass stems pointing up right of them,
  // so within one chord they only meet through a treble flag
  auto meets = [](const stem_unit& t, const stem_unit& b) {
    const int t0 = 2 * t.first;
    const int t1 = 2 * t.last + (t.flag ? 1 : 0);
    const int b0 = 2 * b.first + 1;
    const int b1 = 2 * b.last + 1;
    return t0 <= b1 && b0 <= t1;
  };

  for (unsigned int b = 0; b < dm.beams.size(); ++b) {
    const beam_group& beam = dm.beams[b];
    if (beam.dir != (beam.stave == STAVE_TREBLE ? FLAG_DOWN : FLAG_UP)) {
      continue;
    }
    vector<const stem_group*> groups;
    for (int ch : beam.chords) {
      groups.push_back(&dm.s_chordData[ch].groups[beam.part()]);
    }
    add_unit(beam.part(), beam.chords.front(), beam.chords.back(), b, -1, beam.fixed, groups);
  }

  for (unsigned int ch = 0; ch < dm.chords.size(); ++ch) {
    for (int part = 0; part < part_count; ++part) {
      const stem_group& g = dm.s_chordData[ch].groups[part];
      const int toward_gap = part_stave(part) == STAVE_TREBLE ? FLAG_DOWN : FLAG_UP;
      if (!g.empty() && g.has_stem() && g.beam < 0 && g.dir == toward_gap) {
        add_unit(part, ch, ch, -1, ch, g.fixed, std::array<const stem_group*, 1>{&g});
      }
    }
  }

  // turning around is only an option when the stems still fit on the sheet
  auto fits_flipped = [&](const stem_unit& u, int stave) {
    return !u.fixed &&
           (stave == STAVE_TREBLE ? u.flipped_tip >= sheet_top(u) : u.flipped_tip <= sheet_bottom(u));
  };
  // or, for a beam in the way of another, when its shortened stems do
  auto fits_short = [&](const stem_unit& u, int stave) {
    return !u.fixed && (stave == STAVE_TREBLE ? u.flipped_tip + u.give >= sheet_top(u)
                                              : u.flipped_tip - u.give <= sheet_bottom(u));
  };
  // a voice may still turn away from the gap when that keeps it clear of the other voice on its own stave
  auto turns_aside = [&](const stem_unit& u, int stave) {
    const bool fits =
        stave == STAVE_TREBLE ? u.flipped_tip >= sheet_top(u) : u.flipped_tip <= sheet_bottom(u);
    if (!u.fixed || !fits) {
      return false;
    }
    const int dir = stave == STAVE_TREBLE ? FLAG_UP : FLAG_DOWN;
    return clears_other_voice(dm, u.first, u.last, u.part, dir, u.lo, u.hi, u.len);
  };
  auto flip = [&](stem_unit& u, int stave) {
    const int dir = stave == STAVE_TREBLE ? FLAG_UP : FLAG_DOWN;
    if (u.beam >= 0) {
      dm.beams[u.beam].dir = dir;
      dm.beams[u.beam].limited = false;
      for (int ch : dm.beams[u.beam].chords) {
        dm.s_chordData[ch].groups[u.part].dir = dir;
      }
    }
    else {
      dm.s_chordData[u.ch].groups[u.part].dir = dir;
    }
    u.done = true;
  };
  auto pull_back = [&](const stem_unit& u, float limit) {
    if (u.beam >= 0) {
      dm.beams[u.beam].limited = true;
      dm.beams[u.beam].limit = limit;
    }
    else if (u.fixed) {
      dm.s_chordData[u.ch].groups[u.part].limited = true;
      dm.s_chordData[u.ch].groups[u.part].limit = limit;
    }
  };

  // when both staves reach into the gap at the same time, the weaker preference gives way
  const float gap_mid = (findStaveY(2, STAVE_TREBLE) + findStaveY(-2, STAVE_BASS)) / 2.0f;
  for (auto& t : units[STAVE_TREBLE]) {
    for (auto& b : units[STAVE_BASS]) {
      if (t.done || b.done || t.first > b.last || b.first > t.last || b.tip - t.tip >= stave_clearance) {
        continue;
      }
      const bool can_flip_t = fits_flipped(t, STAVE_TREBLE);
      const bool can_flip_b = fits_flipped(b, STAVE_BASS);
      if (can_flip_b && (!can_flip_t || t.strength > b.strength)) {
        flip(b, STAVE_BASS);
      }
      else if (can_flip_t) {
        flip(t, STAVE_TREBLE);
      }
      else if (fits_short(b, STAVE_BASS) && (!fits_short(t, STAVE_TREBLE) || t.strength > b.strength)) {
        flip(b, STAVE_BASS);
      }
      else if (fits_short(t, STAVE_TREBLE)) {
        flip(t, STAVE_TREBLE);
      }
      else if (turns_aside(b, STAVE_BASS)) {
        flip(b, STAVE_BASS);
      }
      else if (turns_aside(t, STAVE_TREBLE)) {
        flip(t, STAVE_TREBLE);
      }
      else {
        // neither can turn without leaving the sheet, so both pull back from the middle of the gap
        pull_back(t, gap_mid - stave_clearance / 2);
        pull_back(b, gap_mid + stave_clearance / 2);
        // voices that still meet after shortening as far as they can count against their staves
        const float t_tip = std::max(t.tip - t.give, gap_mid - stave_clearance / 2);
        const float b_tip = std::min(b.tip + b.give, gap_mid + stave_clearance / 2);
        if (meets(t, b) && b_tip - t_tip < stave_clearance - 0.5f) {
          crowded[STAVE_TREBLE] += t.fixed;
          crowded[STAVE_BASS] += b.fixed;
        }
      }
    }
  }

  // noteheads, rests and stave lines cannot move, so a stem reaching them pulls back or turns around,
  // and a voice still reaching the other stave's notes, rests or ties counts against its stave
  auto resolve = [&](stem_unit& u, int stave, float bound, float content) {
    const bool treble = stave == STAVE_TREBLE;
    const float overlap = treble ? u.tip + stave_clearance - bound : bound - (u.tip - stave_clearance);
    if (overlap <= 0) {
      return;
    }
    const float limit = treble ? bound - stave_clearance : bound + stave_clearance;
    if (overlap > u.give && turns_aside(u, stave)) {
      flip(u, stave);
    }
    else if (overlap <= u.give || !fits_short(u, stave)) {
      pull_back(u, limit);
      const float reach = treble ? u.tip + stave_clearance - content : content - (u.tip - stave_clearance);
      crowded[stave] += u.fixed && reach > u.give;
    }
    else {
      flip(u, stave);
    }
  };

  // an outer tie bends away from its chord, so it can reach into the gap as well
  auto find_tie_reach = [&](int stave, int first, int last, float bound) {
    const bool treble = stave == STAVE_TREBLE;
    for (int c = 0; c <= last && c < static_cast<int>(dm.chords.size()); ++c) {
      for (int voice = 0; voice < 2; ++voice) {
        const int part = find_part(stave, voice);
        const stem_group& g = dm.s_chordData[c].groups[part];
        if (g.empty()) {
          continue;
        }
        const auto& notes = dm.chords[c].second;
        const sheetNote* n = notes[treble ? g.first : g.last];
        if (!n->tie_in && !n->tie_out) {
          continue;
        }

        // in two voices only the voice nearer the gap ties into it
        if (dm.two_voice[stave] && voice == (treble ? 0 : 1)) {
          continue;
        }
        // a lone note ties away from its stem, the outer notes of a chord away from the chord
        int count = 0;
        for (int i = g.first; i <= g.last; ++i) {
          count += in_part(notes[i], part);
        }
        if (!dm.two_voice[stave] && count == 1 && g.dir != (treble ? FLAG_UP : FLAG_DOWN)) {
          continue;
        }

        // the tie spans from the measure start or this chord to the next piece of the note
        int start = n->tie_in ? 0 : c;
        int end = c;
        if (n->tie_out) {
          end = dm.chords.size();
          for (int e = c + 1; e < static_cast<int>(dm.chords.size()); ++e) {
            if (std::ranges::find(dm.chords[e].second, n->oriNote, &sheetNote::oriNote) !=
                dm.chords[e].second.end()) {
              end = e;
              break;
            }
          }
        }
        if (end < first || start > last) {
          continue;
        }

        const float y = findStaveY(n->sheet_y, stave);
        bound = treble ? std::max(bound, y + tie_outside_offset + tie_max_height)
                       : std::min(bound, y - tie_outside_offset - tie_max_height);
      }
    }
    return bound;
  };

  for (auto& b : units[STAVE_BASS]) {
    if (b.done) {
      continue;
    }
    float floor = find_tie_reach(STAVE_TREBLE, b.first, b.last, std::numeric_limits<float>::lowest());
    for (int ch = b.first; ch <= b.last; ++ch) {
      const sheetChordData& cd = dm.s_chordData[ch];
      for (int voice = 0; voice < 2; ++voice) {
        const int part = find_part(STAVE_TREBLE, voice);
        if (!cd.groups[part].empty()) {
          floor = std::max(floor, findStaveY(cd.groups[part].lo, STAVE_TREBLE) + head_half);
        }
        if (cd.rests[part] >= 0) {
          floor = std::max(floor, find_rest_y(cd.rests[part], STAVE_TREBLE, cd.rest_shift[part]) +
                                      find_rest_extent(cd.rests[part], true));
        }
      }
    }
    resolve(b, STAVE_BASS, std::max<float>(floor, findStaveY(2, STAVE_TREBLE)), floor);
  }
  for (auto& t : units[STAVE_TREBLE]) {
    if (t.done) {
      continue;
    }
    float ceiling = find_tie_reach(STAVE_BASS, t.first, t.last, std::numeric_limits<float>::max());
    for (int ch = t.first; ch <= t.last; ++ch) {
      const sheetChordData& cd = dm.s_chordData[ch];
      for (int voice = 0; voice < 2; ++voice) {
        const int part = find_part(STAVE_BASS, voice);
        if (!cd.groups[part].empty()) {
          ceiling = std::min(ceiling, findStaveY(cd.groups[part].hi, STAVE_BASS) - head_half);
        }
        if (cd.rests[part] >= 0) {
          ceiling = std::min(ceiling, find_rest_y(cd.rests[part], STAVE_BASS, cd.rest_shift[part]) -
                                          find_rest_extent(cd.rests[part], false));
        }
      }
    }
    resolve(t, STAVE_TREBLE, std::min<float>(ceiling, findStaveY(-2, STAVE_BASS)), ceiling);
  }
}

int sheetController::stem_anchor(const sheetMeasure& dm, const beam_group& beam, int ch) const {
  return chord_x[ch] + dm.s_chordData[ch].groups[beam.part()].shift;
}

float sheetController::find_stem_x(int anchor, int dir) const {
  // stems sit on the right edge of the notehead going up, the left edge going down, on whole pixels to stay
  // crisp
  return std::round(dir == FLAG_DOWN ? anchor + stemWidth / 2.0f
                                     : anchor + head_width_exact - stemWidth / 2.0f);
}

sheetController::beam_line sheetController::find_beam_line(const sheetMeasure& dm, const beam_group& beam) {
  const bool up = beam.dir == FLAG_UP;

  // the notehead closest to the beam
  auto near_y = [&](int ch) {
    const stem_group& g = dm.s_chordData[ch].groups[beam.part()];
    return findStaveY(up ? g.stem_hi : g.stem_lo, beam.stave);
  };

  const int first = beam.chords.front();
  const int last = beam.chords.back();
  const float x0 = find_stem_x(stem_anchor(dm, beam, first), beam.dir);
  const float dx = find_stem_x(stem_anchor(dm, beam, last), beam.dir) - x0;

  float slope = 0;
  if (dx > 0) {
    const int y_first = near_y(first);
    const int y_last = near_y(last);
    const float max_rise = std::min(beam_max_rise, dx * beam_max_slope);
    slope = std::clamp(static_cast<float>(y_last - y_first), -max_rise, max_rise) / dx;

    // stay flat when an inner note reaches past both ends
    for (unsigned int i = 1; i + 1 < beam.chords.size(); ++i) {
      const int y = near_y(beam.chords[i]);
      if (up ? y < std::min(y_first, y_last) : y > std::max(y_first, y_last)) {
        slope = 0;
        break;
      }
    }
  }

  int levels = 1;
  for (int ch : beam.chords) {
    levels = std::max(levels, dm.s_chordData[ch].groups[beam.part()].flag_type - FLAGTYPE_8 + 1);
  }
  const float len = beam_stem_len + (levels - 1) * beam_step;

  // shift the beam until every stem is long enough
  float y0 = up ? std::numeric_limits<float>::max() : std::numeric_limits<float>::lowest();
  for (int ch : beam.chords) {
    const float x = find_stem_x(stem_anchor(dm, beam, ch), beam.dir) - x0;
    float tip = up ? near_y(ch) - len : near_y(ch) + len;

    // the beam also clears a stemless note sitting on its side of the chord
    const stem_group& g = dm.s_chordData[ch].groups[beam.part()];
    const float clear = head_half + 2 + (levels - 1) * beam_step + beam_thickness;
    tip = up ? std::min(tip, findStaveY(g.hi, beam.stave) - clear)
             : std::max(tip, findStaveY(g.lo, beam.stave) + clear);

    y0 = up ? std::min(y0, tip - slope * x) : std::max(y0, tip - slope * x);
  }

  // pull back towards the notes to clear the other stave, but never past the shortest allowed stem
  if (beam.limited) {
    const float min_len = len - (beam_stem_len - beam_min_len);
    float shift = 0;
    float room = std::numeric_limits<float>::max();
    for (int ch : beam.chords) {
      const float line_y = y0 + slope * (find_stem_x(stem_anchor(dm, beam, ch), beam.dir) - x0);
      shift = std::max(shift, up ? beam.limit - line_y : line_y - beam.limit);
      room = std::min(room, up ? near_y(ch) - min_len - line_y : line_y - near_y(ch) - min_len);

      // nor past a stemless note on the beam's side, which matters more than a little room from the other
      // stave
      const stem_group& g = dm.s_chordData[ch].groups[beam.part()];
      const float clear = head_half + 2 + (levels - 1) * beam_step + beam_thickness;
      room = std::min(room, up ? findStaveY(g.hi, beam.stave) - clear - line_y
                               : line_y - findStaveY(g.lo, beam.stave) - clear);
    }
    y0 += (up ? 1.0f : -1.0f) * std::clamp(shift, 0.0f, std::max(room, 0.0f));
  }

  // even when nothing else works, a beam stays inside the sheet (its other levels stack towards the notes),
  // and short of an octave line there as long as its stems keep their shortest length
  const float min_len = len - (beam_stem_len - beam_min_len);
  float top = find_stem_edge(dm, first, last, beam.part(), true);
  float bottom = find_stem_edge(dm, first, last, beam.part(), false);
  for (int ch : beam.chords) {
    top = up ? std::min(top, near_y(ch) - min_len) : top;
    bottom = up ? bottom : std::max(bottom, near_y(ch) + min_len);
  }
  top = std::max(top, find_sheet_top());
  bottom = std::min(bottom, find_sheet_bottom());
  for (int ch : beam.chords) {
    const float line_y = y0 + slope * (find_stem_x(stem_anchor(dm, beam, ch), beam.dir) - x0);
    if (up && line_y < top) {
      y0 += top - line_y;
    }
    else if (!up && line_y > bottom) {
      y0 -= line_y - bottom;
    }
  }

  return {x0, y0, slope};
}

void sheetController::draw_beam(const sheetMeasure& dm, int b) {
  const beam_group& beam = dm.beams[b];
  const beam_line& line = beam_lines[b];
  const bool up = beam.dir == FLAG_UP;
  const int count = beam.chords.size();
  const float half = stemWidth / 2.0f;

  auto stem_x = [&](int i) { return find_stem_x(stem_anchor(dm, beam, beam.chords[i]), beam.dir); };
  auto levels = [&](int i) {
    return dm.s_chordData[beam.chords[i]].groups[beam.part()].flag_type - FLAGTYPE_8 + 1;
  };

  // secondary beams stack from the outer edge towards the noteheads
  auto segment = [&](float xa, float xb, int level) {
    const float shift = (up ? 1.0f : -1.0f) * level * beam_step;
    const float ya = line.y0 + line.slope * (xa - line.x0) + shift;
    const float yb = line.y0 + line.slope * (xb - line.x0) + shift;
    const float top = up ? 0 : -beam_thickness;
    const float bottom = up ? beam_thickness : 0;
    const vec2 upper[2] = {{xa, ya + top}, {xb, yb + top}};
    const vec2 lower[2] = {{xa, ya + bottom}, {xb, yb + bottom}};
    draw_aa_strip(upper, lower, 2, ctr.bgSheetNote);
  };

  segment(stem_x(0) - half, stem_x(count - 1) + half, 0);

  int max_level = 0;
  for (int i = 0; i < count; ++i) {
    max_level = std::max(max_level, levels(i));
  }

  if (beam.stave == STAVE_TREBLE) {
    const float xa = stem_x(0) - half;
    const float xb = stem_x(count - 1) + half;
    const float ya = line.y0 + line.slope * (xa - line.x0);
    const float yb = line.y0 + line.slope * (xb - line.x0);
    const float depth = (max_level - 1) * beam_step + beam_thickness;
    add_obstacle(xa, xb, std::min(ya, yb) - (up ? 0 : depth), std::max(ya, yb) + (up ? depth : 0));
  }

  // 32nds are joined by one beam from an eighth to the next, except within a tuplet
  auto is_split = [&](int i) {
    if (i < 2 || i + 1 >= count || std::max(levels(i - 1), levels(i)) < 3 ||
        dm.chords[beam.chords[i]].first % note_units[NOTE_8] != 0) {
      return false;
    }
    const int before = dm.s_chordData[beam.chords[i - 1]].groups[beam.part()].tuplet;
    const int after = dm.s_chordData[beam.chords[i]].groups[beam.part()].tuplet;
    return (before < 0 || before != after) &&
           std::min({levels(i - 2), levels(i - 1), levels(i), levels(i + 1)}) > 1;
  };

  for (int level = 1; level < max_level; ++level) {
    for (int i = 0; i < count;) {
      if (levels(i) <= level) {
        ++i;
        continue;
      }
      int j = i;
      while (j + 1 < count && levels(j + 1) > level && !is_split(j + 1)) {
        ++j;
      }

      if (j > i) {
        segment(stem_x(i) - half, stem_x(j) + half, level);
      }
      else if (i == 0 || is_split(i)) {
        // a lone shorter note gets a partial beam pointing into the group
        segment(stem_x(i) - half, stem_x(i) + std::min(beamlet_width, (stem_x(i + 1) - stem_x(i)) / 2),
                level);
      }
      else {
        segment(stem_x(i) - std::min(beamlet_width, (stem_x(i) - stem_x(i - 1)) / 2), stem_x(i) + half,
                level);
      }
      i = j + 1;
    }
  }
}
