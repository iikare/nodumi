#include <algorithm>
#include <array>
#include <limits>

#include "define.h"
#include "enum.h"
#include "sheetctr.h"
#include "wrap.h"

int sheetController::find_natural_y(int key) {
  constexpr int steps[TONIC_COUNT] = {0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6};
  return (key / TONIC_COUNT - 5) * 7 + steps[key % TONIC_COUNT];
}

int sheetController::find_clef_shift(int stave, int clef) {
  if (stave == STAVE_TREBLE) {
    return clef == CLEF_TREBLE ? 0 : 12;
  }
  return clef == CLEF_BASS ? 0 : -12;
}

bool sheetController::is_usual_clef(int stave, int clef) { return find_clef_shift(stave, clef) == 0; }

int sheetController::find_line(const measureController& measure, const sheetNote* n, int stave) const {
  const bool turned = n->displayBegin >= measure.clef_turns[stave];
  return ctr.getStream().notes[n->oriNote].sheetY +
         find_clef_shift(stave, turned ? measure.last_clefs[stave] : measure.clefs[stave]);
}

int sheetController::find_ledger_count(int sheet_y, int stave) const {
  const int top = stave == STAVE_TREBLE ? 10 : -2;
  const int bottom = stave == STAVE_TREBLE ? 2 : -10;
  if (sheet_y > getStaveRenderLimit().first || sheet_y < getStaveRenderLimit().second) {
    return octave_oob_cost;
  }
  return std::max(0, (sheet_y - top) / 2) + std::max(0, (bottom - sheet_y) / 2);
}

int sheetController::find_ledger_cost(int sheet_y, int stave) const {
  // the first few ledger lines are free, and each one far off counts twice
  const int count = find_ledger_count(sheet_y, stave);
  return std::max(0, count - octave_free_ledgers) + std::max(0, count - octave_easy_ledgers);
}

void sheetController::find_clefs(midi& stream) {
  // each stave takes the clefs that leave its hand the fewest ledger lines, where a change costs some and a
  // note held well past it rules one out
  constexpr float change_cost = 10;
  constexpr float turn_cost = 14;  // for a change inside a measure
  constexpr float off_beat_cost = 3;
  constexpr float first_cost = 6;
  constexpr float tie_cost = 40;
  constexpr float stray_cost = 1;         // a note that would go to the other stave
  constexpr float octave_cost = 1.5f;     // or under an octave line
  constexpr float hidden_cost = 16;       // too far off to draw, even under one
  constexpr float unusual_scale = 1.5f;   // what a clef is not meant for
  constexpr float bias = 0.5f;            // towards the usual clef
  constexpr float full_count = 12;        // notes past which a measure weighs no more
  constexpr double least_kept = 2.0 / 3;  // of the length of a note cut short by a change

  auto& measures = stream.measureMap;
  const int measure_count = measures.size();
  for (auto& m : measures) {
    m.clefs = {CLEF_TREBLE, CLEF_BASS};
    m.last_clefs = m.clefs;
    m.clef_turns = {};
  }
  if (!is_by_hand()) {
    return;
  }

  using clef_costs = std::array<float, 2>;
  struct clef_note {
    int begin;
    double held;  // first place a change can cut it short
    clef_costs cost;
  };
  // how a measure ending in some clef is best reached
  struct clef_step {
    int before = CLEF_TREBLE;
    int first = CLEF_TREBLE;
    int turn = 0;
  };
  const auto is_hidden = [](int y, int stave) {
    const auto [top, bottom] = getStaveRenderLimit();
    const int lift = 7 * (stave == STAVE_TREBLE ? octave_most : 1) - octave_line_reach;
    return stave == STAVE_TREBLE ? y > top + lift || y < bottom : y > top || y < bottom - lift;
  };
  vector<clef_note> notes;
  for (int stave = STAVE_TREBLE; stave <= STAVE_BASS; ++stave) {
    vector<std::array<clef_step, 2>> steps(measure_count);
    clef_costs best = {0, 0};
    for (int m = 0; m < measure_count; ++m) {
      const measureController& measure = measures[m];
      const int measure_begin = count_64ths(stream, measure.getTick());
      const int beat = sheetMeasure::find_beat(measure.currentTime);
      const double overhang = find_overhang(stream, measure);
      const auto find_held = [&](int idx, int begin) {
        if (std::ranges::find(measure.tie_out_notes, idx) != measure.tie_out_notes.end()) {
          return std::numeric_limits<double>::max();
        }
        const double len = find_note_end(stream, stream.notes[idx]) - measure_begin - begin;
        return begin + std::min(len - overhang, len * least_kept);
      };

      clef_costs cost = {0, 0};
      notes.clear();
      for (int idx : measure.notes) {
        const note& n = stream.notes[idx];
        if (find_hand(n) != stave) {
          continue;
        }
        const int begin = find_note_begin(stream, measure, n);
        clef_note c = {begin, find_held(idx, begin), {}};
        for (int clef = CLEF_TREBLE; clef <= CLEF_BASS; ++clef) {
          const int y = find_natural_y(n.y) + find_clef_shift(stave, clef);
          const int over = find_ledger_count(y, stave);
          const bool inward = stave == STAVE_TREBLE ? y < 2 : y > -2;
          c.cost[clef] = inward                       ? over + (over < stray_ledgers ? 0 : stray_cost)
                         : is_usual_clef(stave, clef) ? std::min<float>(over, octave_cost)
                                                      : over * unusual_scale;
          c.cost[clef] += is_hidden(y, stave) ? hidden_cost : 0;
          cost[clef] += c.cost[clef];
        }
        notes.push_back(c);
      }
      const float weight = std::min(1.0f, full_count / std::max<int>(1, notes.size()));
      double held = 0;
      bool tied = false;
      for (int idx : measure.tie_in_notes) {
        if (find_hand(stream.notes[idx]) == stave) {
          tied = true;
          held = std::max(held, find_held(idx, 0));
        }
      }

      clef_costs start = best;
      std::array<int, 2> before = {CLEF_TREBLE, CLEF_BASS};
      for (int clef = CLEF_TREBLE; clef <= CLEF_BASS; ++clef) {
        const int other = clef == CLEF_TREBLE ? CLEF_BASS : CLEF_TREBLE;
        const float change = best[other] + change_cost + (tied ? tie_cost : 0);
        if (m == 0) {
          start[clef] = is_usual_clef(stave, clef) ? 0 : first_cost;
        }
        else if (change < best[clef]) {
          start[clef] = change;
          before[clef] = other;
        }
      }
      for (int clef = CLEF_TREBLE; clef <= CLEF_BASS; ++clef) {
        best[clef] = start[clef] + cost[clef] * weight + (is_usual_clef(stave, clef) ? 0 : bias);
        steps[m][clef] = {before[clef], clef, 0};
      }

      // a change inside the measure goes right before a note
      if (std::max(cost[CLEF_TREBLE], cost[CLEF_BASS]) * weight <= turn_cost) {
        continue;
      }
      std::ranges::sort(notes, {}, &clef_note::begin);
      clef_costs passed = {0, 0};
      for (unsigned int i = 0; i < notes.size(); ++i) {
        const int turn = notes[i].begin;
        if (i > 0 && turn > notes[i - 1].begin && held <= turn) {
          const float turn_total = turn_cost + bias + (turn * unit_64th % beat == 0 ? 0 : off_beat_cost);
          for (int clef = CLEF_TREBLE; clef <= CLEF_BASS; ++clef) {
            const int first = clef == CLEF_TREBLE ? CLEF_BASS : CLEF_TREBLE;
            const float total =
                start[first] + turn_total + (passed[first] + cost[clef] - passed[clef]) * weight;
            if (total < best[clef]) {
              best[clef] = total;
              steps[m][clef] = {before[first], first, (notes[i - 1].begin + turn) * unit_64th / 2};
            }
          }
        }
        held = std::max(held, notes[i].held);
        passed[CLEF_TREBLE] += notes[i].cost[CLEF_TREBLE];
        passed[CLEF_BASS] += notes[i].cost[CLEF_BASS];
      }
    }
    int clef =
        best[CLEF_BASS] < best[CLEF_TREBLE] || (best[CLEF_BASS] == best[CLEF_TREBLE] && stave == STAVE_BASS)
            ? CLEF_BASS
            : CLEF_TREBLE;
    for (int m = measure_count - 1; m >= 0; --m) {
      const clef_step& step = steps[m][clef];
      measures[m].last_clefs[stave] = clef;
      measures[m].clefs[stave] = step.first;
      measures[m].clef_turns[stave] = step.turn;
      clef = step.before;
    }
  }
}

const measureController* sheetController::find_clef_change(int measure) const {
  const auto& measures = ctr.getStream().measureMap;
  if (measure + 1 >= static_cast<int>(measures.size()) ||
      find_end_clefs(displayMeasure[measure]) == measures[measure + 1].clefs) {
    return nullptr;
  }
  return &measures[measure + 1];
}

std::array<int, 2> sheetController::find_end_clefs(const sheetMeasure& dm) const {
  // a stave with no notes after its clef changes takes the new one at the barline
  std::array<int, 2> clefs = dm.measure->clefs;
  for (unsigned int ch = 0; ch < dm.chords.size(); ++ch) {
    for (int stave = STAVE_TREBLE; stave <= STAVE_BASS; ++stave) {
      if (starts_clef(dm, stave, ch)) {
        clefs[stave] = dm.measure->last_clefs[stave];
      }
    }
  }
  return clefs;
}

bool sheetController::starts_clef(const sheetMeasure& dm, int stave, int ch) const {
  // the first notes of the stave after its clef changes
  const measureController& measure = *dm.measure;
  const int turn = measure.clef_turns[stave];
  const auto is_after = [&](int c) {
    return dm.chords[c].first >= turn &&
           std::ranges::find(dm.chords[c].second, stave, &sheetNote::stave) != dm.chords[c].second.end();
  };
  if (measure.clefs[stave] == measure.last_clefs[stave] || !is_after(ch)) {
    return false;
  }
  for (int c = ch - 1; c >= 0 && dm.chords[c].first >= turn; --c) {
    if (is_after(c)) {
      return false;
    }
  }
  return true;
}

void sheetController::draw_clefs(const std::array<int, 2>& clefs) {
  const float top = ctr.menuHeight + ctr.barMargin;
  for (int stave = STAVE_TREBLE; stave <= STAVE_BASS; ++stave) {
    const bool treble = clefs[stave] == CLEF_TREBLE;
    const float y = top + (stave == STAVE_TREBLE ? 0 : ctr.barSpacing) - (treble ? 47 : 67);
    drawSymbol(treble ? SYM_CLEF_TREBLE : SYM_CLEF_BASS, 155, clef_x, y, ctr.bgSheetNote);
  }
  if (clefs[STAVE_TREBLE] == CLEF_TREBLE) {
    add_obstacle(clef_x, clef_x + clef_width, findStaveY(4, STAVE_TREBLE) - clef_height,
                 findStaveY(10, STAVE_TREBLE));
  }
}

void sheetController::draw_small_clef(int clef, int stave, int x) {
  // drawn from the line it names, a g or an f
  const int line = clef == CLEF_TREBLE ? 4 : 8;
  const int y = findStaveY(line - (stave == STAVE_TREBLE ? 0 : 12), stave);
  drawSymbol(clef == CLEF_TREBLE ? SYM_CLEF_TREBLE_S : SYM_CLEF_BASS_S, fSize, x, y - glyph_baseline,
             ctr.bgSheetNote);
}
