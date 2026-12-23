#include <algorithm>
#include <cmath>
#include <limits>

#include "define.h"
#include "enum.h"
#include "sheetctr.h"
#include "spelling.h"
#include "wrap.h"

bool sheetController::is_grace_length(int idx) const {
  const midi& stream = ctr.getStream();
  const note& n = stream.notes[idx];
  if (is_played()) {
    return is_grace_time(n, n.duration);
  }
  return to_64ths(stream, n.tickDuration) <= grace_max_units && n.duration <= grace_max_time;
}

bool sheetController::is_grace_time(const note& n, double time) const {
  // from a played note on, where the beat may bend too much to count in ticks
  const midi& stream = ctr.getStream();
  const double most = grace_max_played * find_64th_time(stream, stream.measureMap[n.measure]);
  return time <= std::min(grace_max_time, most);
}

bool sheetController::is_grace_step(int idx, int next) const {
  // short notes that are played further apart are written out
  const midi& stream = ctr.getStream();
  const note& n = stream.notes[idx];
  return !is_played() || is_grace_time(n, stream.notes[next].x - n.x);
}

int sheetController::find_next_struck(int idx) const {
  // the next note of the same track within an octave, when it follows straight on
  const midi& stream = ctr.getStream();
  const note& n = stream.notes[idx];
  int next = -1;
  for (int j = idx + 1; j < static_cast<int>(stream.notes.size()); ++j) {
    const note& o = stream.notes[j];
    if (o.x < n.x || o.x > n.x + grace_max_lead) {
      break;
    }
    if (o.track == n.track && o.x > n.x + grace_min_lead && std::abs(o.y - n.y) <= 12) {
      next = j;
      break;
    }
  }
  if (next < 0) {
    return -1;
  }
  const note& o = stream.notes[next];
  return o.x - (n.x + n.duration) <= grace_join ? next : -1;
}

int sheetController::find_prev_struck(int idx) const {
  // the note this one follows straight on from, the reverse of find_next_struck
  const midi& stream = ctr.getStream();
  const note& n = stream.notes[idx];
  int prev = -1;
  for (int j = idx - 1; j >= 0; --j) {
    const note& o = stream.notes[j];
    if (o.x > n.x || (prev >= 0 ? o.x < stream.notes[prev].x : o.x < n.x - grace_max_lead)) {
      break;
    }
    if (o.track == n.track && o.x < n.x - grace_min_lead && std::abs(o.y - n.y) <= 12) {
      prev = j;
    }
  }
  return prev >= 0 && find_next_struck(prev) == idx ? prev : -1;
}

int sheetController::count_quick_before(int idx) const {
  // how many steps of a played run lead to a note
  constexpr double uneven = 1.5;
  constexpr double chord_step_min = 0.02 * UNIT_TPS;
  const auto& notes = ctr.getStream().notes;
  int count = 0;
  double later = notes[idx].x;
  for (int i = idx - 1; i >= 0 && count <= grace_max_count; --i) {
    const note& n = notes[i];
    const double step = later - n.x;
    if (!is_grace_time(notes[idx], step / uneven)) {
      break;
    }
    if (n.track == notes[idx].track && step > chord_step_min) {
      ++count;
      later = n.x;
    }
  }
  return count;
}

int sheetController::find_grace_main(int idx) const {
  // a very short note running straight into a clearly longer one nearby is a grace note, and so are up to two
  // more before it, but a longer run of short notes is written out, so the first of them must not follow
  // another
  if (!is_grace_length(idx)) {
    return -1;
  }
  int count = 1 + (is_played() ? count_quick_before(idx) : 0);
  for (int prev = is_played() ? -1 : find_prev_struck(idx); prev >= 0 && is_grace_length(prev);
       prev = find_prev_struck(prev)) {
    ++count;
  }
  if (count > grace_max_count) {
    return -1;
  }
  int main = find_next_struck(idx);
  for (int last = idx; main >= 0; last = main, main = find_next_struck(main)) {
    if (!is_grace_step(last, main)) {
      return -1;
    }
    if (!is_grace_length(main)) {
      break;
    }
    if (++count > grace_max_count) {
      return -1;
    }
  }
  if (main < 0) {
    return -1;
  }

  const midi& stream = ctr.getStream();
  const int sixteenth = stream.getTPQ() / 4;
  const int shortest = std::max(sixteenth, grace_main_ratio * stream.notes[idx].tickDuration);
  return stream.notes[main].tickDuration >= shortest ? main : -1;
}

void sheetController::find_rolls(vector<note_onset>& onsets) const {
  // notes struck in quick succession and left ringing together are one chord, rolled when it rises steadily
  // and spreads far enough to be heard that way, and otherwise only played loosely, which is looked for
  // across all tracks first, as a roll can pass from one hand to the other, and then in each track, as both
  // hands can roll at once
  const midi& stream = ctr.getStream();
  const double step = is_played() ? played_roll_step : roll_step;
  int rolls = 0;
  vector<int> order;

  // notes that rise together, whether marked as rolled or not
  struct climb {
    vector<int> members;
    double first;
    double last;
    double end;  // of the first to stop
    int bottom;
    int top;
    int strikes;
  };
  vector<climb> climbs;
  auto scan = [&](bool by_track) {
    order.clear();
    for (unsigned int k = 0; k < onsets.size(); ++k) {
      if (onsets[k].lead < 0) {
        order.push_back(k);
      }
    }
    std::ranges::sort(order, [&](int a, int b) {
      const note& na = stream.notes[onsets[a].note];
      const note& nb = stream.notes[onsets[b].note];
      if (by_track && na.track != nb.track) {
        return na.track < nb.track;
      }
      return na.x != nb.x ? na.x < nb.x : na.y < nb.y;
    });
    auto at = [&](unsigned int k) -> const note& { return stream.notes[onsets[order[k]].note]; };

    for (unsigned int i = 0, j = 0; i < order.size();) {
      j = std::max(j, i + 1);
      while (j < order.size() && (!by_track || at(j).track == at(i).track) && at(j).x - at(j - 1).x <= step &&
             at(j).x - at(i).x <= roll_span) {
        ++j;
      }

      // notes struck almost together are one strike, and a roll climbs through at least three
      const double spread = at(j - 1).x - at(i).x;
      bool rings = j - i >= 2;
      for (unsigned int k = i; k < j && rings; ++k) {
        rings = at(k).x + at(k).duration >= at(j - 1).x + std::max(roll_hold, spread);
      }
      if (!rings) {
        // a shorter run from a later note may still be one
        ++i;
        continue;
      }
      bool rising = true;
      bool apart = false;
      int strikes = 1;
      int strike_lo = at(i).y;
      int prev_hi = std::numeric_limits<int>::min();
      int strike_hi = at(i).y;
      for (unsigned int k = i; k < j; ++k) {
        apart = apart || onsets[order[k]].begin != onsets[order[i]].begin;
        if (k > i && at(k).x - at(k - 1).x >= roll_min_step) {
          rising = rising && strike_lo > prev_hi;
          prev_hi = strike_hi;
          strike_lo = at(k).y;
          strike_hi = at(k).y;
          ++strikes;
        }
        strike_lo = std::min(strike_lo, at(k).y);
        strike_hi = std::max(strike_hi, at(k).y);
      }
      rising = rising && strike_lo > prev_hi;
      const bool rolled = rising && strikes >= 3 && spread >= roll_min_spread;
      // a chord played loosely is close in time, or a little further when that is still within a 32nd
      constexpr int thirty_second = 2 * unit_64th;
      int first_begin = onsets[order[i]].begin;
      int last_begin = first_begin;
      for (unsigned int k = i; k < j; ++k) {
        first_begin = std::min(first_begin, onsets[order[k]].begin);
        last_begin = std::max(last_begin, onsets[order[k]].begin);
      }
      const double most_played = j - i >= 4 ? played_spread_wide : roll_min_spread;
      const bool near = spread <= (is_played() ? most_played : chord_spread);
      const bool nearly = spread <= chord_spread_far && last_begin - first_begin <= thirty_second;
      // placed together for now, played notes can still come apart in a tuplet
      const bool loose = apart ? near || nearly : near && is_played();
      if (rising && strikes >= 2 && (by_track || rolled || loose)) {
        climb& c = climbs.emplace_back(vector<int>(), at(i).x, at(j - 1).x,
                                       std::numeric_limits<double>::max(), at(i).y, strike_hi, strikes);
        for (unsigned int k = i; k < j; ++k) {
          c.members.push_back(order[k]);
          c.bottom = std::min(c.bottom, at(k).y);
          c.end = std::min(c.end, at(k).x + at(k).duration);
        }
      }
      if (!rolled && !loose) {
        i = j;
        continue;
      }

      // every note starts with the first and lasts as if struck with it
      for (unsigned int k = i; k < j; ++k) {
        note_onset& o = onsets[order[k]];
        o.lead = onsets[order[i]].note;
        o.arpeggio = rolled ? rolls : -1;
      }
      rolls += rolled;
      i = j;
    }
  };
  scan(false);
  scan(true);

  // a roll takes in what leads up to it or goes on after it, even when a hand also plays something else
  const auto joins = [&](const climb& c, const note& n) {
    const double first = std::min(c.first, n.x);
    const double last = std::max(c.last, n.x);
    const bool after = n.x >= c.last && n.x - c.last <= step && n.y > c.top;
    const bool before = n.x <= c.first && c.first - n.x <= step && n.y < c.bottom;
    return (after || before) && c.strikes >= 2 && last - first >= roll_min_spread &&
           last - first <= roll_span &&
           std::min(c.end, n.x + n.duration) >= last + std::max(roll_hold, last - first);
  };
  std::ranges::sort(order, {}, [&](int k) { return stream.notes[onsets[k].note].x; });
  const auto find_first = [&](double x) {
    return std::ranges::lower_bound(order, x, {}, [&](int k) { return stream.notes[onsets[k].note].x; });
  };
  for (climb& c : climbs) {
    for (auto it = find_first(c.first - step); it != order.end();) {
      const int k = *it;
      const note& n = stream.notes[onsets[k].note];
      if (n.x > c.last + step) {
        break;
      }
      if (onsets[k].lead >= 0 || !joins(c, n)) {
        ++it;
        continue;
      }
      const int before = onsets[c.members.front()].arpeggio;
      const int arpeggio = before >= 0 ? before : rolls++;
      c.members.insert(n.x < c.first ? c.members.begin() : c.members.end(), k);
      for (int member : c.members) {
        onsets[member].lead = onsets[c.members.front()].note;
        onsets[member].arpeggio = arpeggio;
      }
      c.first = std::min(c.first, n.x);
      c.last = std::max(c.last, n.x);
      c.end = std::min(c.end, n.x + n.duration);
      c.top = std::max(c.top, n.y);
      c.bottom = std::min(c.bottom, n.y);
      ++c.strikes;
      it = find_first(c.first - step);
    }
  }
}

vector<int> sheetController::follow_trill(const vector<int>& order, int first, int second,
                                          double longest) const {
  // the notes that go on changing between the keys of two of a hand
  const auto& notes = ctr.getStream().notes;
  vector<int> run = {order[first], order[second]};
  for (int i = second + 1; i < static_cast<int>(order.size()); ++i) {
    const note& n = notes[order[i]];
    if (n.x - notes[run.back()].x > longest) {
      break;
    }
    if (n.y == notes[run[run.size() - 2]].y) {
      run.push_back(order[i]);
    }
  }
  return run;
}

vector<sheetController::trill> sheetController::find_trills(const measureController& measure) const {
  constexpr int widest = 2;  // semitones
  constexpr double uneven = 1.5;
  constexpr double held_ratio = 2.5;  // over the usual time between notes, for the one a trill ends on
  vector<trill> trills;
  if (!is_played()) {
    return trills;
  }
  const midi& stream = ctr.getStream();
  const auto& notes = stream.notes;
  const double usual = std::min(trill_max_time, trill_max_units * find_64th_time(stream, measure));
  vector<int> order;
  for (int hand = STAVE_TREBLE; hand <= STAVE_BASS; ++hand) {
    order.clear();
    std::ranges::copy_if(measure.notes, std::back_inserter(order),
                         [&](int idx) { return find_hand(notes[idx]) == hand; });
    std::ranges::stable_sort(order, {}, [&](int idx) { return notes[idx].x; });
    const int count = order.size();
    for (int first = 0; first + trill_min_count <= count; ++first) {
      const note& from = notes[order[first]];
      vector<int> run;
      for (int k = first + 1; k < count && notes[order[k]].x - from.x <= uneven * usual; ++k) {
        const int step = std::abs(notes[order[k]].y - from.y);
        if (step == 0 || step > widest || notes[order[k]].x - from.x <= grace_min_lead) {
          continue;
        }
        vector<int> found = follow_trill(order, first, k, uneven * usual);
        if (found.size() > run.size()) {
          run = std::move(found);
        }
      }
      if (run.size() < trill_min_count) {
        continue;
      }
      const double pace = (notes[run.back()].x - from.x) / (run.size() - 1);
      const auto held = std::ranges::find_if(run, [&](int idx) {
        return notes[idx].duration > held_ratio * pace ||
               std::ranges::find(measure.tie_out_notes, idx) != measure.tie_out_notes.end();
      });
      const int next = held == run.end() ? -1 : *held;
      run.erase(held, run.end());
      if (pace < trill_min_time || pace > usual || run.size() + (next >= 0) < trill_min_count) {
        continue;
      }
      const note& last = notes[run.back()];
      const int end = next >= 0 ? notes[next].tick : last.tick + last.written_ticks;
      const bool starts_low = from.y < notes[run[1]].y;
      const int last_place = std::ranges::find(order, run.back()) - order.begin();
      trills.push_back({run, run[starts_low ? 0 : 1], run[starts_low ? 1 : 0], end, next});
      first = last_place;
    }
  }
  return trills;
}

void sheetController::draw_arpeggios(const sheetMeasure& dm, int ch) {
  // each rolled chord gets one wavy line from its lowest note to its highest, across both staves when it
  // spans them
  const sheetChordData& cd = dm.s_chordData[ch];
  if (cd.arpeggio_x == 0) {
    return;
  }
  const auto& c = dm.chords[ch].second;
  const float x = chord_x[ch] - cd.arpeggio_x;
  for (const sheetNote* first : c) {
    if (first->arpeggio < 0 || first->out_of_bounds ||
        std::ranges::find(c, first->arpeggio, &sheetNote::arpeggio) != std::ranges::find(c, first)) {
      continue;
    }
    float top = std::numeric_limits<float>::max();
    float bottom = std::numeric_limits<float>::lowest();
    for (const sheetNote* n : c) {
      if (n->arpeggio == first->arpeggio && !n->out_of_bounds) {
        const float y = findStaveY(n->sheet_y, n->stave);
        top = std::min(top, y - arpeggio_ext);
        bottom = std::max(bottom, y + arpeggio_ext);
      }
    }

    // whole segments of leland's wiggle turned upright, centred on the notes, each glyph's baseline running
    // up its right edge once turned
    const int count = std::max(1, static_cast<int>(std::lround((bottom - top) / arpeggio_segment)));
    const float start = std::round((top + bottom + count * arpeggio_segment) / 2);
    const float right = std::round(x + arpeggio_width / 2);
    for (int i = 0; i < count; ++i) {
      const float y = std::round(start - i * arpeggio_segment);
      drawSymbolRotated(SYM_ARPEGGIO, fSize, right - glyph_baseline, y, -90.0f, ctr.bgSheetNote);
    }
    add_obstacle(x - arpeggio_width / 2, x + arpeggio_width / 2, start - count * arpeggio_segment, start);
  }
}

int sheetController::find_grace_width(const sheetNote* g) {
  const int acc = g->has_acc() ? getGlyphWidth(getAccType(g->displayAcc), grace_size) + grace_acc_gap : 0;
  return acc + getGlyphWidth(SYM_HEAD_STD, grace_size) + grace_gap;
}

void sheetController::draw_graces(const sheetMeasure& dm, int ch, bool glyphs) {
  const sheetChordData& cd = dm.s_chordData[ch];
  if (cd.grace_x == 0) {
    return;
  }
  const float scale = static_cast<float>(grace_size) / fSize;
  const float baseline = glyph_baseline * scale;
  const int head_w = getGlyphWidth(SYM_HEAD_STD, grace_size);
  const float stroke = stemWidth * scale + 0.4f;

  for (int stave = STAVE_TREBLE; stave <= STAVE_BASS; ++stave) {
    // each stave's grace notes in a row ending before the chord, with stems up unless they belong to a lower
    // voice and the upper one plays
    const int pos = dm.chords[ch].first;
    const bool both = std::ranges::any_of(dm.chords, [&](const auto& c) {
      return std::ranges::any_of(c.second, [&](const sheetNote* n) {
        return n->stave == stave && n->voice == 0 && n->displayBegin <= pos &&
               n->displayBegin + note_len(n) > pos;
      });
    });
    struct grace_head {
      const sheetNote* n;
      float x;
      float y;
    };
    grace_head row[2 * grace_max_count];
    int count = 0;
    bool down = false;
    float x = chord_x[ch] - cd.grace_x;
    for (const sheetNote* g : dm.graces) {
      if (g->displayBegin != dm.chords[ch].first || g->out_of_bounds || g->stave != stave ||
          count == 2 * grace_max_count) {
        continue;
      }
      const float acc =
          g->has_acc() ? getGlyphWidth(getAccType(g->displayAcc), grace_size) + grace_acc_gap : 0;
      row[count++] = {g, x + acc, static_cast<float>(findStaveY(g->sheet_y, stave))};
      down = down || (dm.two_voice[stave] && both && g->voice == 1);
      x += find_grace_width(g);
    }
    if (count == 0) {
      continue;
    }

    if (glyphs) {
      for (int i = 0; i < count; ++i) {
        const sheetNote* g = row[i].n;
        drawSymbol(SYM_HEAD_STD, grace_size, row[i].x, row[i].y - baseline, ctr.bgSheetNote);
        if (g->has_acc()) {
          const int acc = getAccType(g->displayAcc);
          drawSymbol(acc, grace_size, row[i].x - grace_acc_gap - getGlyphWidth(acc, grace_size),
                     row[i].y - baseline, ctr.bgSheetNote);
        }
      }
      continue;
    }

    // short ledger lines for heads off the stave
    const int top_line = stave == STAVE_TREBLE ? 10 : -2;
    const int bottom_line = stave == STAVE_TREBLE ? 2 : -10;
    for (int i = 0; i < count; ++i) {
      const int sheet_y = row[i].n->sheet_y;
      for (int line = top_line + 2; line <= sheet_y; line += 2) {
        drawLineEx(row[i].x - 2, findStaveY(line, stave), row[i].x + head_w + 2, findStaveY(line, stave), 1,
                   ctr.bgSheetNote);
      }
      for (int line = bottom_line - 2; line >= sheet_y; line -= 2) {
        drawLineEx(row[i].x - 2, findStaveY(line, stave), row[i].x + head_w + 2, findStaveY(line, stave), 1,
                   ctr.bgSheetNote);
      }
    }

    // stems reach a line through the first and last tips, moved out until every stem is long enough
    const float sign = down ? 1.0f : -1.0f;
    auto stem_x = [&](int i) { return down ? row[i].x + stroke / 2 : row[i].x + head_w - stroke / 2; };
    const float x0 = stem_x(0);
    const float dx = stem_x(count - 1) - x0;
    const float slope =
        dx > 0 ? std::clamp((row[count - 1].y - row[0].y) / dx, -grace_beam_slope, grace_beam_slope) : 0;
    float y0 = row[0].y + sign * grace_stem_len;
    for (int i = 0; i < count; ++i) {
      const float tip = row[i].y + sign * grace_stem_len - slope * (stem_x(i) - x0);
      y0 = down ? std::max(y0, tip) : std::min(y0, tip);
    }
    auto tip_y = [&](int i) { return y0 + slope * (stem_x(i) - x0); };

    float top = std::numeric_limits<float>::max();
    float bottom = std::numeric_limits<float>::lowest();
    for (int i = 0; i < count; ++i) {
      drawLineEx(stem_x(i), row[i].y + sign, stem_x(i), tip_y(i), stroke, ctr.bgSheetNote);
      top = std::min({top, row[i].y - head_half, tip_y(i)});
      bottom = std::max({bottom, row[i].y + head_half, tip_y(i)});
    }

    if (count == 1) {
      // a lone grace note is flagged and struck through
      const float tip = tip_y(0);
      draw_flags(stem_x(0) - stroke / 2, tip, 1, down, scale);
      const vec2 a[2] = {{stem_x(0) - 4.0f, tip - sign * 9.0f}, {stem_x(0) + 6.0f, tip - sign * 2.0f}};
      const vec2 b[2] = {{stem_x(0) - 4.0f, tip - sign * 9.0f + 1.1f},
                         {stem_x(0) + 6.0f, tip - sign * 2.0f + 1.1f}};
      draw_aa_strip(a, b, 2, ctr.bgSheetNote);
    }
    else {
      // a group shares beams, one per level its values call for
      const int levels = row[0].n->display_type == NOTE_16 ? 2 : 1;
      for (int level = 0; level < levels; ++level) {
        const float shift = -sign * level * grace_beam_step;
        const float xa = stem_x(0) - stroke / 2;
        const float xb = stem_x(count - 1) + stroke / 2;
        const float ya = y0 + slope * (xa - x0) + shift;
        const float yb = y0 + slope * (xb - x0) + shift;
        const vec2 a[2] = {{xa, ya}, {xb, yb}};
        const vec2 b[2] = {{xa, ya - sign * grace_beam_thickness}, {xb, yb - sign * grace_beam_thickness}};
        draw_aa_strip(a, b, 2, ctr.bgSheetNote);
      }
    }

    const float left = row[0].x - (row[0].n->has_acc() ? grace_acc_gap + 8 : 0);
    if (stave == STAVE_TREBLE) {
      chord_top[ch] = std::min(chord_top[ch], top);
      add_obstacle(left, x, top, bottom);
    }
    else {
      chord_bottom[ch] = std::max(chord_bottom[ch], bottom);
    }
  }
}

void sheetController::draw_trills(const sheetMeasure& dm, int ch) {
  const midi& stream = ctr.getStream();
  for (const sheetNote* n : dm.chords[ch].second) {
    if (n->trill < 0 || !n->visible || n->out_of_bounds) {
      continue;
    }
    // over the stave, or under it for a lower voice
    const glyph& sign = ctr.getFont("LELAND", fSize).get_glyph(SYM_TRILL);
    const bool up = n->voice == 0;
    const int top_line = n->stave == STAVE_TREBLE ? 10 : -2;
    const int bottom_line = n->stave == STAVE_TREBLE ? 2 : -10;
    float edge = findStaveY(up ? top_line : bottom_line, n->stave);
    for (int voice = 0; voice < 2; ++voice) {
      const int part = find_part(n->stave, voice);
      if (!dm.s_chordData[ch].groups[part].empty()) {
        const reach& ink = part_reach[ch][part];
        edge = up ? std::min(edge, ink.top) : std::max(edge, ink.bottom);
      }
    }
    if (n->stave == STAVE_TREBLE && up) {
      edge = std::min(edge, chord_top[ch]);
    }
    else if (n->stave == STAVE_BASS && !up) {
      edge = std::max(edge, chord_bottom[ch]);
    }
    const float highest = find_sheet_top();
    const float lowest = find_sheet_bottom() - sign.height;
    const float top = std::clamp(up ? edge - trill_pad - sign.height : edge + trill_pad, highest, lowest);
    const float bottom = top + sign.height;
    const float x = std::round(chord_x[ch] + (head_width_exact - sign.width) / 2);
    drawSymbol(SYM_TRILL, fSize, x - sign.offset_x, std::round(top) - sign.offset_y, ctr.bgSheetNote);

    // the upper note shows an accidental that isn't in the key
    float right = x + sign.width;
    const note& upper = stream.notes[n->trill];
    if (find_key_accidental(dm.measure->currentKey, upper.sheetY) != upper.accType) {
      const int acc = getAccType(upper.accType == ACC_NONE ? ACC_NATURAL : upper.accType);
      const glyph& mark = ctr.getFont("LELAND", grace_size).get_glyph(acc);
      drawSymbol(acc, grace_size, right + trill_acc_gap - mark.offset_x,
                 std::round(top + (sign.height - mark.height) / 2.0f) - mark.offset_y, ctr.bgSheetNote);
      right += trill_acc_gap + mark.width;
    }
    if (n->stave == STAVE_TREBLE) {
      chord_top[ch] = std::min(chord_top[ch], top);
      add_obstacle(x, right, top, bottom);
    }
    else {
      chord_bottom[ch] = std::max(chord_bottom[ch], bottom);
    }
  }
}
