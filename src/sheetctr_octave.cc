#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#include "define.h"
#include "enum.h"
#include "sheetctr.h"
#include "wrap.h"

int sheetController::find_octave_y(int sheet_y, int stave, int octave) const {
  // notes under an 8va or 15ma line sit lower than they sound, under an 8vb line higher
  return sheet_y + (stave == STAVE_TREBLE ? -7 : 7) * octave;
}

void sheetController::find_octaves(sheetMeasure& dm, int stave, int prev, vector<int>& state) const {
  // each chord goes under an 8va, 15ma, or 8vb line or none, whichever needs fewest ledger lines over the
  // measure, where starting or stopping a line and moving each note cost a little, so lines cover passages
  // far off the stave, notes pushed far past the other side cost a lot, and a line hardly ever starts or
  // stops while a tied note sounds
  const midi& stream = ctr.getStream();
  const int count = dm.chords.size();
  using octave_costs = std::array<float, octave_most + 1>;
  const int most = stave == STAVE_TREBLE ? octave_most : 1;
  vector<octave_costs> cost(count, octave_costs{});
  vector<bool> locked(count, false);  // no change before this chord, which for the first is at the barline
  vector<bool> tied(count, false);    // a tied note sounds there
  constexpr int idle_ledgers = 1;     // most ledger lines in a measure with no use for a line
  bool idle = true;

  // a stave gathering more parts than two hands, as in an orchestral file, only gets busier with lines coming
  // and going
  vector<int> tracks;
  for (const auto& c : dm.chords) {
    for (const sheetNote* n : c.second) {
      const int track = stream.notes[n->oriNote].track;
      if (n->stave == stave && std::ranges::find(tracks, track) == tracks.end()) {
        tracks.push_back(track);
      }
    }
  }
  // neither does one in the other stave's clef
  const float crowded = tracks.size() > 2 || !is_usual_clef(stave, dm.measure->clefs[stave]) ||
                                !is_usual_clef(stave, dm.measure->last_clefs[stave])
                            ? octave_far_cost
                            : 0.0f;
  for (int ch = 0; ch < count; ++ch) {
    const auto& c = dm.chords[ch].second;
    for (unsigned int i = 0; i < c.size(); ++i) {
      const sheetNote* n = c[i];
      if (n->stave != stave) {
        continue;
      }
      tied[ch] = tied[ch] || n->tie_in;
      if (n->tie_out) {
        // up to the next piece of the note, or the end of the measure
        for (int k = ch + 1; k < count; ++k) {
          tied[k] = true;
          if (std::ranges::find(dm.chords[k].second, n->oriNote, &sheetNote::oriNote) !=
              dm.chords[k].second.end()) {
            break;
          }
        }
      }

      const int sheet_y = find_line(*dm.measure, n, stave);
      if (i > 0 && c[i - 1]->stave == stave && find_line(*dm.measure, c[i - 1], stave) == sheet_y) {
        continue;
      }
      const bool line_side = stave == STAVE_TREBLE ? sheet_y > 0 : sheet_y < 0;
      idle = idle && !(line_side && find_ledger_count(sheet_y, stave) > idle_ledgers);
      const auto find_cost = [&](int y) {
        const bool hidden = y > getStaveRenderLimit().first || y < getStaveRenderLimit().second;
        return find_ledger_cost(y, stave) + (hidden && crowded == 0 ? octave_hidden_cost : 0);
      };
      cost[ch][0] += find_cost(sheet_y);
      for (int octaves = 1; octaves <= most; ++octaves) {
        const int moved = find_octave_y(sheet_y, stave, octaves);
        const float after = find_cost(moved);
        const bool other_side = stave == STAVE_TREBLE ? moved < 2 : moved > -2;
        const bool at_edge = moved > getStaveRenderLimit().first - octave_line_reach ||
                             moved < getStaveRenderLimit().second + octave_line_reach;
        cost[ch][octaves] +=
            after + octave_note_cost[octaves] + crowded + (at_edge ? octave_edge_cost : 0) +
            (other_side && find_ledger_count(moved, stave) > octave_far_side ? octave_far_cost : 0);
      }
    }
  }

  // a line never starts or stops inside what will be one beam either, short notes running on within a beat
  const int beat = sheetMeasure::find_beat(dm.measure->currentTime);
  int prev_ch = -1;
  for (int ch = 0; ch < count; ++ch) {
    int shortest = std::numeric_limits<int>::max();
    for (const sheetNote* n : dm.chords[ch].second) {
      shortest = n->stave == stave ? std::min(shortest, note_len(n)) : shortest;
    }
    if (shortest == std::numeric_limits<int>::max()) {
      continue;
    }
    const int pos = dm.chords[ch].first;
    const bool beamed = shortest < note_units[NOTE_QUARTER];
    if (beamed && prev_ch >= 0 && dm.chords[prev_ch].first / beat == pos / beat) {
      for (int k = prev_ch + 1; k <= ch; ++k) {
        locked[k] = true;
      }
    }
    prev_ch = beamed ? ch : -1;
  }

  // the cheapest state for each chord given the state before it, keeping the state when a change saves
  // nothing
  constexpr float never = 1e9f;
  vector<octave_costs> best(count);
  vector<std::array<int, octave_most + 1>> came(count);
  for (int ch = 0; ch < count; ++ch) {
    for (int s = 0; s <= most; ++s) {
      best[ch][s] = never;
      came[ch][s] = s;
      for (int p = 0; p <= most; ++p) {
        const float before = ch == 0 ? (p == prev ? 0.0f : never) : best[ch - 1][p];
        const float held = tied[ch] ? octave_held_cost : 0;
        const float change = p == s       ? 0.0f
                             : locked[ch] ? never
                             : s > 0      ? octave_start_cost[stave] + held
                                          : (idle ? 0.0f : octave_stop_cost) + held;
        const float total = before + change + cost[ch][s];
        if (total < best[ch][s] - 0.001f || (p == s && total < best[ch][s] + 0.001f)) {
          best[ch][s] = total;
          came[ch][s] = p;
        }
      }
    }
  }

  state.assign(count, prev);
  int s = count > 0 ? 0 : prev;
  for (int octaves = 1; count > 0 && octaves <= most; ++octaves) {
    s = best[count - 1][octaves] < best[count - 1][s] - 0.001f ? octaves : s;
  }
  // a line ends before a measure of rest
  const bool rests = std::ranges::none_of(dm.chords, [&](const auto& c) {
    return std::ranges::any_of(c.second, [&](const sheetNote* n) { return n->stave == stave; });
  });
  dm.octave_out[stave] = rests ? 0 : s;
  for (int ch = count - 1; ch >= 0; --ch) {
    state[ch] = s;
    s = came[ch][s];
  }
}

bool sheetController::is_under_line(const sheetMeasure& dm, int first, int last, int part) const {
  for (int ch = first; ch <= last; ++ch) {
    for (const sheetNote* n : dm.chords[ch].second) {
      if (in_part(n, part) && n->octaves > 0) {
        return true;
      }
    }
  }
  return false;
}

int sheetController::find_first_octaves(const sheetMeasure& dm, int stave) const {
  // how far a line moves the first notes of the stave
  for (const auto& c : dm.chords) {
    const sheetNote* first = nullptr;
    for (const sheetNote* n : c.second) {
      if (n->stave == stave && (!first || !n->tie_in)) {
        first = n;
      }
    }
    if (first) {
      return first->octaves;
    }
  }
  return 0;
}

void sheetController::add_octave_span(const sheetMeasure& dm, int stave, int& open, int measure_end) {
  // a line runs over the chords whose notes on the stave are moved, until those notes stop sounding, and
  // carries on the line of the measure before when there is one
  const bool treble = stave == STAVE_TREBLE;
  const int count = dm.chords.size();
  for (int ch = 0; ch < count; ++ch) {
    // a tied note can stay out of the line
    const auto& c = dm.chords[ch].second;
    const bool struck =
        std::ranges::any_of(c, [&](const sheetNote* n) { return n->stave == stave && !n->tie_in; });
    bool held = false;
    int octaves = 0;
    int until = dm.chords[ch].first;
    for (const sheetNote* n : c) {
      if (n->stave == stave && (!n->tie_in || !struck)) {
        held = true;
        octaves = n->octaves;
        until = std::max(until, dm.chords[ch].first + note_len(n));
      }
    }
    if (!held || (!struck && octaves == 0 && dm.octave_out[stave] > 0)) {
      continue;
    }
    if (octaves == 0) {
      open = -1;
      continue;
    }
    if (open >= 0 && octave_spans[open].octaves != octaves) {
      open = -1;
    }

    const bool playing = ctr.getLiveState() && dm.measure == &ctr.getStream().measureMap.back();
    float x1 = playing ? 0 : measure_end;
    for (int e = ch + 1; e < count; ++e) {
      auto back_in = [&](const sheetNote* n) {
        return n->stave == stave && !n->tie_in && n->octaves != octaves;
      };
      const bool back = std::ranges::any_of(dm.chords[e].second, back_in);
      if (dm.chords[e].first >= until || back) {
        x1 = chord_x[e] - dm.s_chordData[e].leftWidth - octave_pad;
        break;
      }
    }
    x1 = std::max<float>(x1, chord_x[ch] + dm.s_chordData[ch].rightWidth);
    const float edge = treble ? chord_top[ch] : chord_bottom[ch];
    float reach = treble ? std::numeric_limits<float>::max() : std::numeric_limits<float>::lowest();
    for (int k = 0; k < count; ++k) {
      if (std::abs(chord_x[k] + head_width_exact / 2 - x1) < octave_hook_window) {
        reach = treble ? std::min(reach, chord_top[k]) : std::max(reach, chord_bottom[k]);
      }
    }
    if (open >= 0) {
      octave_span& span = octave_spans[open];
      span.x1 = x1;
      span.edge = treble ? std::min(span.edge, edge) : std::max(span.edge, edge);
      span.reach = reach;
      continue;
    }
    const float x0 = chord_x[ch] - dm.s_chordData[ch].leftWidth;
    octave_spans.push_back({stave, octaves, x0, x1, edge, reach, false});
    open = octave_spans.size() - 1;
  }
  if (!dm.octave_out[stave]) {
    open = -1;
  }
}

void sheetController::draw_octave_line(const octave_span& span) {
  // the text starts the line at the first note, and a dashed line runs on to a hook over the last
  const bool treble = span.stave == STAVE_TREBLE;
  const int sym = !treble ? SYM_OTTAVA_BASSA : span.octaves > 1 ? SYM_QUINDICESIMA_ALTA : SYM_OTTAVA_ALTA;
  const float text_w = getGlyphWidth(sym, octave_size);
  const float half = octave_text_height / 2;

  // the line keeps its usual height unless the notes under it reach further, but stays on the sheet
  float y = 0;
  if (treble) {
    y = std::min<float>(findStaveY(octave_line_y, STAVE_TREBLE), span.edge - octave_pad - half);
    y = std::max(y, find_sheet_top() + half);
  }
  else {
    y = std::max<float>(findStaveY(-octave_line_y, STAVE_BASS), span.edge + octave_pad + half);
    y = std::min(y, find_sheet_bottom() - half);
  }

  const float baseline = glyph_baseline * static_cast<float>(octave_size) / fSize;
  drawSymbol(sym, octave_size, span.x0, y + half - baseline, ctr.bgSheetNote);

  const float x1 = std::max(span.x1, span.x0 + text_w + octave_dash);
  for (float x = span.x0 + text_w + octave_dash_gap; x < x1; x += octave_dash + octave_dash_gap) {
    drawLineEx(x, y, std::min(x + octave_dash, x1), y, 1, ctr.bgSheetNote);
  }
  // the hook stops short of whatever stands under the end of the line, and is left out when nothing fits
  const float hook = std::min(octave_hook, (treble ? span.reach - y : y - span.reach) - 2);
  const bool hooked = !span.open_end && hook >= 2;
  if (hooked) {
    drawLineEx(x1, y, x1, y + (treble ? hook : -hook), 1, ctr.bgSheetNote);
  }

  if (treble) {
    add_obstacle(span.x0, span.x0 + text_w, y - half, y + half, true);
    add_obstacle(span.x0 + text_w, x1, y, y + 1, true);
    if (hooked) {
      add_obstacle(x1, x1 + 1, y, y + hook, true);
    }
  }
}
