#include "sheetctr.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <limits>
#include <numeric>

#include "define.h"
#include "enum.h"
#include "hands.h"
#include "spelling.h"
#include "wrap.h"

int sheetController::getGlyphWidth(int codepoint, int size) {
  return ctr.getFont("LELAND", size).get_glyph(codepoint).width;
}

void sheetController::drawTimeSignature(const timeSig& time, int x) {
  // y-coordinate is constant in respect to sheet controller parameters, not a
  // user-callable parameter
  const int y = ctr.barMargin + ctr.barWidth * 2;
  const colorRGB col = ctr.bgSheetNote;

  // for centering
  if constexpr (debug_layout) {
    drawRing({static_cast<float>(x), static_cast<float>(y)}, 0, 2, {255, 0, 0});
  }

  x = x + getTimeWidth(timeSig(time.getTop(), time.getBottom(), 0)) / 2;

  // the given x-coordinate is the spatial center of the time signature
  // the given y-coordinate is the top line of the upper staff

  const auto draw_number = [&](int number, int y_offset) {
    const string digits = std::to_string(number);
    const auto find_symbol = [](char digit) { return SYM_TIME_0 + digit - '0'; };
    const bool narrow = digits.size() > 1 && digits[0] == '1';
    int width = digits.size() > 1 ? 0 : 1;
    for (char digit : digits) {
      width += getGlyphWidth(find_symbol(digit));
    }
    int left = x - (width - (narrow ? time_one_pad : 0)) / 2;
    for (unsigned int i = 0; i < digits.size(); ++i) {
      drawSymbol(find_symbol(digits[i]), fSize, left, y + y_offset, col);
      left += getGlyphWidth(find_symbol(digits[i])) - (i == 0 && narrow ? time_one_pad : 0);
    }
  };

  constexpr int glyph_rise = 48;  // from the middle line of a stave to the top of a digit below it
  for (int stave_y : {0, static_cast<int>(ctr.barSpacing)}) {
    draw_number(time.getTop(), stave_y - glyph_rise - ctr.barWidth * 2);
    draw_number(time.getBottom(), stave_y - glyph_rise);
  }
}

void sheetController::drawKeySignature(const keySig& key, int x, const std::array<int, 2>& clefs) {
  const int y = ctr.barMargin + ctr.barWidth * 2;
  const colorRGB col = ctr.bgSheetNote;

  // for centering
  if constexpr (debug_layout) {
    drawRing({static_cast<float>(x), static_cast<float>(y)}, 0, 2, {255, 0, 0});
  }

  int symbol = SYM_NONE;
  int prevAcc = 0;
  int prevType = SYM_ACC_NATURAL;
  findKeyData(key, symbol, prevAcc, prevType);

  auto drawKeySigPart = [&](const int symbol, const int index, const int prevType) {
    if (index > accMax || index < 0) {
      return;
    }

    int* accHash = const_cast<int*>(flatHash);
    int* accSpacing = const_cast<int*>(flatSpacing);
    int* accY = const_cast<int*>(flatY);

    double posMod = 0;

    switch (symbol) {
      case SYM_ACC_SHARP:
        accHash = const_cast<int*>(sharpHash);
        accSpacing = const_cast<int*>(sharpSpacing);
        accY = const_cast<int*>(sharpY);
        posMod = accHash[index] - 1;
        break;
      case SYM_ACC_FLAT:
        accHash = const_cast<int*>(flatHash);
        accSpacing = const_cast<int*>(flatSpacing);
        accY = const_cast<int*>(flatY);
        posMod = accHash[index] - 1;
        break;
      case SYM_ACC_NATURAL:
        switch (prevType) {
          case SYM_ACC_SHARP:
            accHash = const_cast<int*>(sharpHash);
            accSpacing = const_cast<int*>(sharpSpacing);
            accY = const_cast<int*>(sharpY);
            posMod = accHash[index] - 1;
            break;
          case SYM_ACC_FLAT:
            accHash = const_cast<int*>(flatHash);
            accSpacing = const_cast<int*>(flatSpacing);
            accY = const_cast<int*>(flatY);
            posMod = accHash[index] - 1;
            break;
        }
        break;
    }
    // logQ(getGlyphWidth(symbol) + index*accConstSpacing+accSpacing[index]);

    const int key_x = x + index * accConstSpacing + accSpacing[index];
    // everything sits a line lower in bass clef
    const auto find_y = [&](int stave) {
      return y + posMod * (ctr.barWidth / 2.0f + 0.4) - accY[index] - key_glyph_rise +
             (stave == STAVE_BASS ? ctr.barSpacing : 0) + (clefs[stave] == CLEF_BASS ? ctr.barWidth + 1 : 0);
    };
    const float treble_y = find_y(STAVE_TREBLE);
    drawSymbol(symbol, fSize, key_x, treble_y, col);
    add_obstacle(key_x, key_x + getSymbolWidth(symbol), treble_y + glyph_baseline - find_acc_height(symbol),
                 treble_y + glyph_baseline + find_acc_depth(symbol));
    drawSymbol(symbol, fSize, key_x, find_y(STAVE_BASS), col);
  };

  int drawLimit = symbol == SYM_ACC_NATURAL ? prevAcc : key.getSize();

  for (auto i = 0; i < drawLimit; i++) {
    drawKeySigPart(symbol, i, prevType);
  }
}

int sheetController::findStaveY(int sheetY, int stave) const {
  if (stave == STAVE_TREBLE) {
    return ctr.barMargin + ctr.barWidth * 7 - ctr.barWidth / 2 * sheetY;
  }
  else {
    return ctr.barMargin + ctr.barSpacing + ctr.barWidth - ctr.barWidth / 2 * sheetY;
  }
}

int sheetController::getKeyWidth(const keySig& key) {
  int symbol = SYM_NONE;
  int prevAcc = 0;
  int prevType = SYM_ACC_NATURAL;
  findKeyData(key, symbol, prevAcc, prevType);

  // drawLine(x,0,x,ctr.getHeight(),ctr.bgNow);

  int xBound = 0;
  switch (symbol) {
    case SYM_ACC_SHARP:
      xBound += sharpWidths[key.getSize()];
      break;
    case SYM_ACC_FLAT:
      xBound += flatWidths[key.getSize()];
      break;
    case SYM_ACC_NATURAL:
      // adjustments are due to difference in width between the accidental
      // symbols
      switch (prevType) {
        case SYM_ACC_SHARP:
          xBound += sharpWidths[prevAcc] - 3;
          break;
        case SYM_ACC_FLAT:
          xBound += flatWidths[prevAcc] - 1;
          break;
      }
      break;
  }

  // drawLine(x+xBound,0,x+xBound,ctr.getHeight(),ctr.bgSheetNote);

  return xBound;
}

int sheetController::getTimeWidth(const timeSig& time) {
  return max(findTimePartWidth(time.getTop()), findTimePartWidth(time.getBottom()));
}

int sheetController::findTimePartWidth(const int part) {
  const string digits = std::to_string(part);
  int width = digits.size() > 1 && digits[0] == '1' ? -time_one_pad : 0;
  for (char digit : digits) {
    width += timeWidths[digit - '0'];
  }
  return width;
}

void sheetController::findKeyData(const keySig& key, int& symbol, int& prevAcc, int& prevType) {
  symbol = SYM_NONE;
  prevAcc = 0;
  prevType = SYM_NONE;

  if (key.getAcc() == 0) {
    // C major / A minor
    // find number of courtesy accidentals
    symbol = SYM_ACC_NATURAL;
    if (key.getPrev() != nullptr) {
      prevAcc = key.getPrev()->getSize();
    }
    if (prevAcc != 0) {
      prevType = key.getPrev()->isSharp() ? SYM_ACC_SHARP : SYM_ACC_FLAT;
    }
  }
  else if (key.isSharp()) {
    symbol = SYM_ACC_SHARP;
  }
  else {
    symbol = SYM_ACC_FLAT;
  }
}

namespace {

// beats strictly inside a value starting off the beat, which it would hide, or in compound meter (whose beats are
// dotted) inside one starting on the beat that does not last whole beats
int find_hidden_beats(int pos, int count, int beat) {
  const int inside = (pos + count - 1) / beat - pos / beat;
  if (pos % beat != 0) {
    return inside;
  }
  return beat % 3 == 0 && count % beat != 0 ? inside : 0;
}

// splits [begin, end) in 64ths into as few tied values as reads well: extra dots cost a little, a tied piece off
// its own grid costs a piece, and a value hiding the beats it crosses costs most of one per beat
template <typename F>
void split_duration(int begin, int end, int beat, F&& emit) {
  constexpr float dot_cost = 0.3f;
  constexpr float beat_cost = 0.75f;

  // most notes are one value that hides no beat
  const note_value exact = find_exact_value((end - begin) * unit_64th);
  if (exact.type != NOTE_NONE && find_hidden_beats(begin, exact.count, beat) == 0) {
    emit(begin, exact, true);
    return;
  }

  // cheapest split of each remainder, filled from the end
  const int len = end - begin;
  vector<float> cost(len + 1, std::numeric_limits<float>::max());
  vector<const note_value*> pick(len, nullptr);
  cost[len] = 0;
  for (int i = len - 1; i >= 0; --i) {
    const int pos = begin + i;
    for (const note_value& v : note_values) {
      if (v.count > len - i) {
        continue;
      }
      const int value = note_units[v.type] / unit_64th;
      const int grid = v.dots == 1 ? value / 2 : value;
      float c = 1 + dot_cost * std::max(0, v.dots - 1) + cost[i + v.count];
      c += i > 0 && pos % grid != 0 ? 1 : 0;
      c += beat_cost * find_hidden_beats(pos, v.count, beat);
      if (c < cost[i] - 0.001f) {
        cost[i] = c;
        pick[i] = &v;
      }
    }
  }

  for (int i = 0; i < len; i += pick[i]->count) {
    emit(begin + i, *pick[i], i + pick[i]->count == len);
  }
}

// leland's eighth flag (stem up) traced from the font, in px from the stem tip, tail widened to about 1.7px
constexpr int flag_trace_len = 11;
constexpr float flag_outer[flag_trace_len][2] = {
    {1.0f, -0.3f}, {1.4f, 1.4f},   {2.4f, 3.8f},   {3.6f, 6.0f},   {5.8f, 9.2f},  {8.2f, 12.4f},
    {10.2f, 15.5f}, {11.3f, 19.5f}, {11.1f, 24.0f}, {10.2f, 28.0f}, {8.9f, 31.4f},
};
constexpr float flag_inner[flag_trace_len][2] = {
    {0.0f, 8.9f},  {0.3f, 9.3f},  {2.0f, 9.8f},  {4.0f, 11.0f}, {5.9f, 13.0f}, {7.9f, 16.3f},
    {8.9f, 18.6f}, {9.3f, 21.3f}, {9.1f, 24.6f}, {8.4f, 28.0f}, {7.6f, 30.8f},
};

bool has_acc(const sheetNote* n) { return n->displayAcc >= 0 && n->displayAcc != ACC_NONE; }

}  // namespace

double sheetController::to_64ths(const midi& stream, int ticks) const {
  return ticks * 16.0 / std::max(1, stream.getTPQ());
}

int sheetController::count_64ths(const midi& stream, int ticks) const {
  return static_cast<int>(std::lround(to_64ths(stream, ticks)));
}

int sheetController::find_measure_count(const midi& stream, const measureController& measure) const {
  return std::max(1, count_64ths(stream, measure.getTickLen()));
}

bool sheetController::is_quantized() const { return ctr.option.get(OPTION::SET_QUANTIZE); }

int sheetController::find_grid() const {
  // the grid set for live play or for files, or else the shortest value there is
  if (is_quantized()) {
    return ctr.option.get(ctr.getLiveState() ? OPTION::QUANTIZE_LIVE : OPTION::QUANTIZE_MIDI);
  }
  return 1;
}

int sheetController::find_note_begin(const midi& stream, const measureController& measure, const note& n) const {
  // snap to the nearest grid position
  const int grid = find_grid();
  const int pos = static_cast<int>(std::lround(to_64ths(stream, n.tick - measure.getTick()) / grid)) * grid;
  return std::clamp(pos, 0, (find_measure_count(stream, measure) - 1) / grid * grid);
}

int sheetController::find_value_count(double count) const {
  const int value = find_raw_value_count(count);
  if (!is_quantized()) {
    return value;
  }
  // a quantized note lasts whole grid steps, so nothing shorter than the grid is written
  const int grid = find_grid();
  return std::max(grid, static_cast<int>(std::lround(static_cast<double>(value) / grid)) * grid);
}

int sheetController::find_raw_value_count(double count) const {
  const auto value_count = [](int value) { return note_units[value] / unit_64th; };

  // very short notes are rounded up
  for (int value = NOTE_64; value >= NOTE_16_DOT; --value) {
    if (count <= value_count(value)) {
      return value_count(value);
    }
  }

  // a close single value absorbs shortened or overlapping performed notes
  int best = 0;
  double best_err = value_tolerance;
  for (int value = NOTE_WHOLE_DOT; value <= NOTE_16_DOT; ++value) {
    const double err = std::abs(value_count(value) - count) / count;
    if (err <= best_err) {
      best = value_count(value);
      best_err = err;
    }
  }
  if (best) {
    return best;
  }

  // otherwise keep the real length so it splits into tied values
  const int quarter = value_count(NOTE_QUARTER);
  if (count > value_count(NOTE_WHOLE_DOT)) {
    return static_cast<int>(std::ceil(count / quarter)) * quarter;
  }
  const int sixteenth = value_count(NOTE_16);
  return std::max(sixteenth, static_cast<int>(std::lround(count / sixteenth)) * sixteenth);
}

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
  // each ledger line past the first few counts twice
  const int count = find_ledger_count(sheet_y, stave);
  return count + std::max(0, count - octave_easy_ledgers);
}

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

  // a stave gathering more parts than two hands, as in an orchestral file, only gets busier with lines coming and
  // going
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
        cost[ch][octaves] += after + octave_note_cost[octaves] + crowded + (at_edge ? octave_edge_cost : 0) +
                             (other_side && after > octave_far_side ? octave_far_cost : 0);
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

  // the cheapest state for each chord given the state before it, keeping the state when a change saves nothing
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
                                          : octave_stop_cost + held;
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

int sheetController::find_note_end(const midi& stream, const note& n) const {
  // in 64ths from the start of the song
  if (n.measure < 0 || n.measure >= static_cast<int>(stream.measureMap.size())) {
    return 0;
  }
  const measureController& measure = stream.measureMap[n.measure];
  return count_64ths(stream, measure.getTick()) + find_note_begin(stream, measure, n) +
         find_value_count(to_64ths(stream, n.written_ticks));
}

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
  // a very short note running straight into a clearly longer one nearby is a grace note, and so are up to two more
  // before it, but a longer run of short notes is written out, so the first of them must not follow another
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
  // notes struck in quick succession and left ringing together are one chord, rolled when it rises steadily and
  // spreads far enough to be heard that way, and otherwise only played loosely, which is looked for across all tracks
  // first, as a roll can pass from one hand to the other, and then in each track, as both hands can roll at once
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

    for (unsigned int i = 0; i < order.size();) {
      unsigned int j = i + 1;
      while (j < order.size() && (!by_track || at(j).track == at(i).track) && at(j).x - at(j - 1).x <= step &&
             at(j).x - at(i).x <= roll_span) {
        ++j;
      }

      // notes struck almost together are one strike, and a roll climbs through at least three
      const double spread = at(j - 1).x - at(i).x;
      bool rings = j - i >= 2;
      bool rising = true;
      bool apart = false;
      int strikes = 1;
      int strike_lo = at(i).y;
      int prev_hi = std::numeric_limits<int>::min();
      int strike_hi = at(i).y;
      for (unsigned int k = i; k < j; ++k) {
        rings = rings && at(k).x + at(k).duration >= at(j - 1).x + std::max(roll_hold, spread);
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
      const bool rolled = rings && rising && strikes >= 3 && spread >= roll_min_spread;
      // a chord played loosely is close in time, or a little further when that is still within a 32nd
      constexpr int thirty_second = 2 * unit_64th;
      int first_begin = onsets[order[i]].begin;
      int last_begin = first_begin;
      for (unsigned int k = i; k < j; ++k) {
        first_begin = std::min(first_begin, onsets[order[k]].begin);
        last_begin = std::max(last_begin, onsets[order[k]].begin);
      }
      const bool near = spread <= (is_played() ? roll_min_spread : chord_spread);
      const bool nearly = spread <= chord_spread_far && last_begin - first_begin <= thirty_second;
      // placed together for now, played notes can still come apart in a tuplet
      const bool loose = rings && (apart ? near || nearly : near && is_played());
      if (rings && rising && strikes >= 2 && (by_track || rolled || loose)) {
        climb& c = climbs.emplace_back(vector<int>(), at(i).x, at(j - 1).x,
                                       std::numeric_limits<double>::max(), at(i).y, strike_hi, strikes);
        for (unsigned int k = i; k < j; ++k) {
          c.members.push_back(order[k]);
          c.bottom = std::min(c.bottom, at(k).y);
          c.end = std::min(c.end, at(k).x + at(k).duration);
        }
      }
      if (!rolled && !loose) {
        // a shorter run from a later note may still be one
        i += rings ? j - i : 1;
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

void sheetController::find_performance(const midi& stream) {
  // most notes of a score start on 32nds or sixteenth triplets
  constexpr int samples = 4000;
  constexpr double places[] = {2.0, 8 / 3.0};
  constexpr double fit = 0.1;
  constexpr double least_fitting = 0.6;
  const int count = stream.notes.size();
  const int step = std::max(1, count / samples);
  const double error = fit + to_64ths(stream, 1) / 2;
  int checked = 0;
  int fitting = 0;
  for (int i = 0; i < count; i += step) {
    const double at = to_64ths(stream, stream.notes[i].tick);
    fitting += std::ranges::any_of(
        places, [&](double place) { return std::abs(at - std::round(at / place) * place) <= error; });
    ++checked;
  }
  is_performance = stream.is_recording() || fitting < least_fitting * checked;
}

bool sheetController::is_played() const { return ctr.getLiveState() || is_performance; }

void sheetController::find_tracks(const midi& stream) {
  // two tracks are two hands when few of their chords are too wide for one
  constexpr double widest = 17;  // semitones
  constexpr double most_wide = 0.1;
  struct chord {
    double begin = std::numeric_limits<double>::lowest();
    int low = 0;
    int high = 0;
  };
  two_hands = stream.getTrackCount() == 2 && std::ranges::none_of(stream.notes, &note::is_drum);
  hands.clear();
  if (!two_hands) {
    split_hands(stream);
    return;
  }
  double pitch[2] = {0, 0};
  int count[2] = {0, 0};
  for (int track = 0; track < 2; ++track) {
    int chords = 0;
    int wide = 0;
    chord last;
    const auto close = [&]() {
      chords += last.high > last.low;
      wide += last.high - last.low > widest;
    };
    for (const note& n : stream.notes) {
      if (n.track != track) {
        continue;
      }
      pitch[track] += n.y;
      ++count[track];
      if (n.x - last.begin > chord_spread) {
        close();
        last = {n.x, n.y, n.y};
      }
      last.low = std::min(last.low, n.y);
      last.high = std::max(last.high, n.y);
    }
    close();
    two_hands = two_hands && count[track] > 0 && wide <= most_wide * count[track];
  }
  upper_track = two_hands && pitch[0] / count[0] > pitch[1] / count[1] ? 0 : 1;
  two_hands = two_hands && !shares_register(stream);
  if (!two_hands) {
    split_hands(stream);
  }
}

bool sheetController::shares_register(const midi& stream) const {
  // two hands cross now and then, two parts all the time
  constexpr double most_crossed = 0.4;
  constexpr double least_held = 0.05 * UNIT_TPS;
  const auto& notes = stream.notes;
  vector<int> order(notes.size());
  std::iota(order.begin(), order.end(), 0);
  std::ranges::stable_sort(order, {}, [&](int idx) { return notes[idx].x; });

  int crossed = 0;
  int upper = 0;
  std::array<double, 128> held;  // end of the last note of each key in the lower track
  held.fill(std::numeric_limits<double>::lowest());
  for (unsigned int first = 0, last = 0; first < order.size(); first = last) {
    const double begin = notes[order[first]].x;
    for (last = first; last < order.size() && notes[order[last]].x - begin <= chord_spread; ++last) {
      const note& n = notes[order[last]];
      if (n.track != upper_track) {
        double& end = held[std::clamp(n.y, 0, 127)];
        end = std::max(end, n.x + n.duration);
      }
    }
    int top = 127;
    while (top >= 0 && held[top] <= begin + least_held) {
      --top;
    }
    for (unsigned int i = first; i < last; ++i) {
      const note& n = notes[order[i]];
      upper += n.track == upper_track;
      crossed += n.track == upper_track && n.y <= top;
    }
  }
  return crossed > most_crossed * upper;
}

void sheetController::split_hands(const midi& stream) {
  // the notes of a file are in order of their tracks
  vector<int> order(stream.notes.size());
  std::iota(order.begin(), order.end(), 0);
  std::ranges::stable_sort(order, {}, [&](int idx) { return stream.notes[idx].tick; });
  std::erase_if(order, [&](int idx) { return stream.notes[idx].is_drum; });

  vector<hand_note> played;
  played.reserve(order.size());
  const double tpq = std::max(1, stream.getTPQ());
  for (int idx : order) {
    const note& n = stream.notes[idx];
    played.push_back({n.tick / tpq, (n.tick + n.tickDuration) / tpq, std::clamp(n.y, 0, 127)});
  }
  const vector<char> found = find_hands(played);
  hands.assign(stream.notes.size(), STAVE_BASS);
  for (unsigned int i = 0; i < order.size(); ++i) {
    hands[order[i]] = found[i];
  }
}

void sheetController::find_clefs(midi& stream) {
  // each stave takes the clefs that leave its hand the fewest ledger lines, where a change costs some and a
  // note held well past it rules one out
  constexpr float change_cost = 10;
  constexpr float turn_cost = 14;  // for a change inside a measure
  constexpr float off_beat_cost = 3;
  constexpr float first_cost = 6;
  constexpr float tie_cost = 40;
  constexpr float stray_cost = 1;        // a note that would go to the other stave
  constexpr float octave_cost = 1.5f;    // or under an octave line
  constexpr float hidden_cost = 16;      // too far off to draw, even under one
  constexpr float unusual_scale = 1.5f;  // what a clef is not meant for
  constexpr float bias = 0.5f;           // towards the usual clef
  constexpr float full_count = 12;       // notes past which a measure weighs no more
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

double sheetController::find_64th_time(const midi& stream, const measureController& measure) const {
  if (!measure.beats.empty()) {
    return (measure.beats.back() - measure.beats.front()) / find_measure_count(stream, measure);
  }
  const double tempo = std::max(1, stream.getTempo(measure.getLocation()));
  return 60.0 / tempo / 16 * UNIT_TPS;
}

bool sheetController::is_early(const midi& stream, int measure, const note& n) const {
  // a note played just ahead of the barline belongs after it
  const measureController& m = stream.measureMap[measure];
  const double left = to_64ths(stream, m.getTick() + m.getTickLen() - n.tick);
  const double near = is_played() ? std::min(early_max_count, early_max_time / find_64th_time(stream, m)) : 0;
  return left <= std::max(near, find_grid() / 2.0 - 0.01);
}

void sheetController::link_ties(midi& stream) {
  find_performance(stream);
  find_tracks(stream);
  link_measures(stream, 0, 0);
  find_clefs(stream);
}

double sheetController::find_overhang(const midi& stream, const measureController& measure) const {
  if (!is_played()) {
    return tie_tolerance;
  }
  // longer for legato playing, but never a whole step of the grid
  const double overlap = legato_overlap / find_64th_time(stream, measure);
  return std::clamp<double>(overlap, tie_tolerance, std::max<double>(tie_tolerance, find_grid() - 0.5));
}

void sheetController::link_measures(midi& stream, int first_measure, int first_note) {
  auto& measures = stream.measureMap;
  const int count = measures.size();
  if (count == 0) {
    return;
  }

  for (int m = first_measure; m < count; ++m) {
    measures[m].notes.clear();
    measures[m].tie_out_notes.clear();
    if (m > first_measure) {
      measures[m].tie_in_notes.clear();
    }
  }

  cut_held_notes(stream, measures[first_measure].tie_in_notes, first_note);

  const int note_count = stream.notes.size();
  int at = first_measure;
  for (int i = first_note; i < note_count; ++i) {
    // notes come in time order within each track
    note& n = stream.notes[i];
    const auto starts_after = [&](int m) { return measures[m].getTick() > n.tick; };
    if (starts_after(at)) {
      at = first_measure;
    }
    while (at + 1 < count && !starts_after(at + 1)) {
      ++at;
    }
    n.measure = at;
    if (n.is_drum) {
      continue;
    }
    if (at + 1 < count && is_early(stream, at, n)) {
      n.measure = at + 1;
      // the notes struck with it come along
      auto& before = measures[at].notes;
      while (is_played() && !before.empty() && n.x - stream.notes[before.back()].x <= chord_spread) {
        note& struck = stream.notes[before.back()];
        struck.measure = at + 1;
        measures[at + 1].notes.push_back(struck.number);
        before.pop_back();
      }
    }
    measures[n.measure].notes.push_back(n.number);
  }

  const auto link = [&](const note& n, int from) {
    const int end = find_note_end(stream, n);
    const double played_end = to_64ths(stream, n.tick + n.written_ticks);
    for (int m = from; m + 1 < count; ++m) {
      // slight overhang from legato playing is clipped instead of tied
      const int bar_end = count_64ths(stream, measures[m].getTick() + measures[m].getTickLen());
      if (end <= bar_end || std::lround(played_end) <= bar_end + find_overhang(stream, measures[m])) {
        break;
      }
      measures[m].tie_out_notes.push_back(n.number);
      measures[m + 1].tie_in_notes.push_back(n.number);
    }
  };
  for (int idx : measures[first_measure].tie_in_notes) {
    link(stream.notes[idx], first_measure);
  }
  for (int i = first_note; i < note_count; ++i) {
    if (!stream.notes[i].is_drum) {
      link(stream.notes[i], stream.notes[i].measure);
    }
  }
}

bool sheetController::is_by_hand() const {
  return !ctr.getLiveState() || ctr.option.get(OPTION::TRACK_DIVISION_LIVE);
}

int sheetController::find_hand(const note& n) const {
  if (!ctr.getLiveState() && n.number < static_cast<int>(hands.size())) {
    return hands[n.number];
  }
  if (is_by_hand()) {
    return n.track == upper_track ? 0 : 1;
  }
  constexpr int middle_c = 60;
  return n.y >= middle_c ? 0 : 1;
}

void sheetController::cut_held_notes(midi& stream, const vector<int>& tied, int first_note) const {
  // a hand holding down the notes of a figure is written as its lowest or highest line held and the other
  // notes each until the next, starting with the notes tied into the first ones
  auto& notes = stream.notes;
  const int count = notes.size();
  for (int i = first_note; i < count; ++i) {
    notes[i].written_ticks = notes[i].tickDuration;
  }
  for (int i : tied) {
    notes[i].written_ticks = notes[i].tickDuration;
  }
  if (!is_played()) {
    return;
  }

  struct held_note {
    int idx;
    int strike;
    int next_tick;  // where the next strike is, or -1
    double next_x;
    bool can_be_low;
    bool can_be_high;
  };
  struct strike_info {
    int number = 0;
    int tick = 0;
    double begin = 0;
    double last = 0;
    int top = 0;
  };
  std::array<vector<held_note>, 2> held;
  std::array<strike_info, 2> strikes;

  const auto cut = [&](const held_note& h, int tick) {
    note& n = notes[h.idx];
    if (h.idx >= first_note || std::ranges::find(tied, h.idx) != tied.end()) {
      n.written_ticks = std::clamp(tick - n.tick, 1, std::max(1, n.tickDuration));
    }
  };
  // one held little longer than the time to the next is only played legato
  const auto release = [&](const held_note& h) {
    const note& n = notes[h.idx];
    if (h.next_tick >= 0 && n.duration < held_ratio * (h.next_x - n.x)) {
      cut(h, h.next_tick);
    }
  };

  int first = first_note;
  for (int i : tied) {
    first = std::min(first, i);
  }
  // a hand can play notes of many tracks, which a file keeps apart
  vector<int> order(count - first);
  std::iota(order.begin(), order.end(), first);
  std::erase_if(order, [&](int i) { return notes[i].is_drum; });
  if (!hands.empty()) {
    std::ranges::stable_sort(order, {}, [&](int i) { return notes[i].x; });
  }
  for (int i : order) {
    const note& n = notes[i];
    const int hand = find_hand(n);
    vector<held_note>& all = held[hand];
    strike_info& strike = strikes[hand];
    const auto rings = [&](const held_note& h) {
      return h.strike != strike.number || notes[h.idx].x + notes[h.idx].duration >= n.x + roll_hold;
    };
    const bool together = n.x - strike.last <= chord_spread;
    const bool rolled = n.x - strike.last <= roll_step && n.x - strike.begin <= roll_span &&
                        n.y > strike.top && std::ranges::all_of(all, rings);
    if (strike.number == 0 || (!together && !rolled)) {
      strike = {strike.number + 1, n.tick, n.x, n.x, n.y};
      std::erase_if(all, [&](const held_note& h) {
        const bool ended = notes[h.idx].x + notes[h.idx].duration <= n.x + legato_overlap;
        if (ended) {
          release(h);
        }
        return ended;
      });
      for (held_note& h : all) {
        if (h.next_tick < 0) {
          h.next_tick = n.tick;
          h.next_x = n.x;
        }
      }
    }
    strike.last = n.x;
    strike.top = std::max(strike.top, n.y);

    // a note played above one leaves it only the lowest line and one below only the highest, unless a note
    // from before has that already
    for (held_note& h : all) {
      if (h.strike != strike.number) {
        h.can_be_low = h.can_be_low && n.y > notes[h.idx].y;
        h.can_be_high = h.can_be_high && n.y < notes[h.idx].y;
      }
    }
    const auto is_older = [&](const held_note& a, const held_note& b) { return a.strike < b.strike; };
    const auto has_line = [&](const held_note& h) {
      if (h.strike == strike.number) {
        return true;
      }
      const auto takes = [&](bool low) {
        return std::ranges::any_of(all, [&](const held_note& o) {
          return is_older(o, h) && (low ? notes[o.idx].y < notes[h.idx].y : notes[o.idx].y > notes[h.idx].y);
        });
      };
      return (h.can_be_low && !takes(true)) || (h.can_be_high && !takes(false));
    };
    for (unsigned int k = 0; k < all.size();) {
      if (has_line(all[k])) {
        ++k;
        continue;
      }
      cut(all[k], strike.tick);
      all.erase(all.begin() + k);
      k = 0;
    }

    // a note between two held lines takes the place of the later one
    int below = 0;
    int above = 0;
    for (const held_note& h : all) {
      if (h.strike != strike.number) {
        int& side = notes[h.idx].y < n.y ? below : above;
        side = std::max(side, h.strike);
      }
    }
    if (below > 0 && above > 0) {
      const bool cuts_low = below > above || (below == above && hand == 0);
      std::erase_if(all, [&](const held_note& h) {
        const bool is_cut = h.strike != strike.number && (notes[h.idx].y < n.y) == cuts_low;
        if (is_cut) {
          cut(h, strike.tick);
        }
        return is_cut;
      });
    }
    all.push_back({i, strike.number, -1, 0, true, true});
  }
  for (const auto& all : held) {
    for (const held_note& h : all) {
      release(h);
    }
  }
}

void sheetController::place_onsets(measureController& measure, vector<note_onset>& onsets) const {
  // notes struck together are written together, on the grid or in the tuplets of their hand
  const midi& stream = ctr.getStream();
  const int count = find_measure_count(stream, measure);
  const double time_64th = find_64th_time(stream, measure);
  const int grid = find_grid();

  rhythm_options opt;
  opt.exact = !is_played();
  // in 64ths
  constexpr double least_spread = 0.3;
  constexpr double least_loose_spread = 0.5;
  constexpr double most_spread = 1.5;
  const double least = std::max(least_spread, least_loose_spread * measure.looseness);
  opt.spread =
      is_played() ? std::clamp(strike_spread * measure.looseness / time_64th, least, most_spread) : 0.25;
  constexpr int value_16th = note_units[NOTE_16] / unit_64th;
  const auto find_together = [&](double most, int shortest) {
    return is_played() ? std::max(roll_min_step, std::min(most, 0.75 * shortest * time_64th)) / time_64th
                       : 0.25;
  };
  const double usual_together = find_together(chord_spread, std::max(grid, value_16th));
  const double gap = chord_step / time_64th;

  measure.tuplets.clear();
  vector<pair<double, int>> order;
  const auto find_order = [&](int hand) {
    order.clear();
    for (unsigned int i = 0; i < onsets.size(); ++i) {
      const note& lead = stream.notes[onsets[i].lead >= 0 ? onsets[i].lead : onsets[i].note];
      if (hand < 0 || find_hand(stream.notes[onsets[i].note]) == hand) {
        order.push_back(make_pair(to_64ths(stream, lead.tick - measure.getTick()), i));
      }
    }
    std::ranges::sort(order);
  };

  // where the run of close notes that each is in begins, counting both hands
  vector<double> run_begin(onsets.size());
  find_order(-1);
  for (unsigned int k = 0; k < order.size(); ++k) {
    const bool close = k > 0 && order[k].first - order[k - 1].first <= gap;
    run_begin[order[k].second] = close ? run_begin[order[k - 1].second] : order[k].first;
  }

  // how far each chord is from whatever else either hand strikes
  vector<double> gaps(onsets.size(), 0);
  const double hands_together = std::max(usual_together, hand_spread / time_64th);
  const auto find_hand_at = [&](unsigned int k) {
    return find_hand(stream.notes[onsets[order[k].second].note]);
  };
  for (unsigned int first = 0, last = 0; first < order.size() && is_played(); first = last) {
    bool one_hand = true;
    for (last = first + 1; last < order.size(); ++last) {
      // the hands may strike further apart than the notes of a chord
      const double passed = order[last].first - order[first].first;
      one_hand = one_hand && find_hand_at(last) == find_hand_at(first);
      if (passed > usual_together && (passed > hands_together || one_hand)) {
        break;
      }
    }
    const double before = first == 0 ? count : order[first].first - order[first - 1].first;
    const double after = last == order.size() ? count : order[last].first - order[last - 1].first;
    for (unsigned int k = first; k < last; ++k) {
      gaps[order[k].second] = std::min(before, after);
    }
  }

  // whether a hand clearly plays 32nds, whatever the grid
  const auto has_fast_run = [&]() {
    constexpr int least_count = 6;
    constexpr double longest_step = 3;  // in 64ths
    constexpr double longest_mean = 2.3;
    const double shortest_step = find_together(chord_spread, 1);
    double begin = 0;
    double last = -count;
    int steps = 0;
    for (const auto& [at, i] : order) {
      if (at - last <= shortest_step) {
        continue;
      }
      steps = at - last <= longest_step ? steps + 1 : 0;
      begin = steps == 0 ? at : begin;
      last = at;
      if (steps >= least_count && (at - begin) / steps <= longest_mean) {
        return true;
      }
    }
    return false;
  };

  vector<strike> strikes;
  vector<int> strike_of;
  for (int hand = 0; hand < 2; ++hand) {
    find_order(hand);
    const bool is_fast = is_played() && grid == value_16th && has_fast_run();
    const int hand_grid = is_fast ? grid / 2 : grid;
    const int shortest = is_fast ? hand_grid : std::max(grid, value_16th);
    const double together = find_together(chord_spread, shortest);
    // a wide chord has no gap between its notes
    const double together_far = find_together(chord_spread_wide, shortest);
    opt.grid = hand_grid;
    strikes.clear();
    strike_of.clear();
    double first = 0;
    int held = 0;
    for (const auto& [at, i] : order) {
      const bool joins = at - first <= together || (at - first <= together_far && run_begin[i] <= first);
      if (strikes.empty() || !joins) {
        strikes.push_back({at, 0, gaps[i]});
        first = at;
        held = 1;
      }
      else {
        // a chord counts from the middle of its notes
        ++held;
        strikes.back().at += (at - strikes.back().at) / held;
      }
      strike_of.push_back(strikes.size() - 1);
    }

    for (tuplet t : find_rhythm(strikes, count, measure.currentTime, opt)) {
      t.hand = hand;
      measure.tuplets.push_back(t);
    }
    const int last = (count - 1) / hand_grid * hand_grid * unit_64th;
    for (unsigned int k = 0; k < order.size(); ++k) {
      note_onset& o = onsets[order[k].second];
      o.begin = strikes[strike_of[k]].pos;
      const auto is_inside = [&](int pos) {
        return [&, pos](const tuplet& t) { return t.hand == hand && t.has_inside(pos); };
      };
      if (o.begin > last && std::ranges::none_of(measure.tuplets, is_inside(o.begin))) {
        // the last place in the measure, which may be in a tuplet
        const auto t = std::ranges::find_if(measure.tuplets, is_inside(last));
        o.begin = t != measure.tuplets.end() ? t->end() - t->len / t->actual : last;
      }
    }
  }
}

int sheetController::fit_end(const measureController& measure, const vector<note_onset>& onsets, int hand,
                             int begin, int end, double real_end) const {
  // where a note of a hand ends once the tuplets around it are known, from its end on the grid and as played
  const midi& stream = ctr.getStream();
  for (const tuplet& t : measure.tuplets) {
    if (t.hand != hand) {
      continue;
    }
    const int part = t.len / t.actual;
    const bool starts_inside = t.has_inside(begin);
    if (starts_inside || (begin == t.begin && real_end < t.end() - part / 2.0)) {
      const int first = (begin - t.begin) / part;
      const int played = static_cast<int>(std::lround((real_end - t.begin) / part));
      if (played < t.actual || real_end - t.end() < std::max(part / 2, 2 * unit_64th)) {
        // an end just short of one written with a single value goes on to it
        int last = std::clamp(played, first + 1, t.actual);
        const int count = last - first;
        if (count >= 5 && std::popcount(static_cast<unsigned int>(count + 1)) <= 2 && last < t.actual) {
          ++last;
        }
        return t.begin + last * part;
      }
      end = t.end() + find_value_count((real_end - t.end()) / unit_64th) * unit_64th;
      continue;
    }
    if (!t.has_inside(end)) {
      continue;
    }
    // a note from before the tuplet lasts up to one of its notes, or to either side of it
    int best = begin < t.begin ? t.begin : t.end();
    const auto try_end = [&](int pos) {
      if (pos > begin && std::abs(pos - real_end) < std::abs(best - real_end)) {
        best = pos;
      }
    };
    try_end(t.end());
    for (const note_onset& o : onsets) {
      if (t.has_inside(o.begin) && find_hand(stream.notes[o.note]) == hand) {
        try_end(o.begin);
      }
    }
    return best;
  }
  return end;
}

void sheetController::write_note(measureController& measure, const written_note& w) const {
  // splits a note into tied values, those inside a tuplet apart from those outside of it
  const midi& stream = ctr.getStream();
  const int beat = sheetMeasure::find_beat(measure.currentTime) / unit_64th;

  const auto add_piece = [&](int pos, const note_value& value, int units, int tuplet) {
    const bool first = pos == w.begin;
    sheetNote piece{};
    piece.displayBegin = pos;
    piece.displayAcc = ACC_NONE;
    piece.stave = STAVE_NONE;
    piece.left = true;
    piece.visible = true;
    piece.oriNote = w.note;
    piece.display_type = value.type;
    piece.dots = value.dots;
    piece.tie_in = w.tie_in || !first;
    piece.tie_out = w.tie_out || pos + units < w.end;
    piece.sheet_y = stream.notes[w.note].sheetY;
    piece.arpeggio = first && !w.tie_in ? w.arpeggio : -1;
    piece.grace_of = -1;
    piece.trill = first && !w.tie_in ? w.trill : -1;
    piece.units = units;
    piece.ring_end = w.ring_end;
    piece.tuplet = tuplet;
    measure.displayNotes.push_back(piece);
  };
  const auto write_plain = [&](int begin, int end) {
    if (begin < end) {
      split_duration(begin / unit_64th, end / unit_64th, beat, [&](int pos, const note_value& value, bool) {
        add_piece(pos * unit_64th, value, value.count * unit_64th, -1);
      });
    }
  };
  const auto write_inside = [&](int index, int begin, int end) {
    const tuplet& t = measure.tuplets[index];
    const int whole = t.actual * t.unit / unit_64th;
    split_duration(t.to_written(begin - t.begin) / unit_64th, t.to_written(end - t.begin) / unit_64th, whole,
                   [&](int pos, const note_value& value, bool) {
                     add_piece(t.begin + t.to_real(pos * unit_64th), value,
                               t.to_real(value.count * unit_64th), index);
                   });
  };

  int pos = w.begin;
  for (int i = 0; i < static_cast<int>(measure.tuplets.size()); ++i) {
    const tuplet& t = measure.tuplets[i];
    if (t.hand != w.hand || pos >= w.end || (!t.has_inside(pos) && !t.has_inside(w.end))) {
      continue;
    }
    write_plain(pos, t.begin);
    const int end = std::min(w.end, t.end());
    write_inside(i, std::max(pos, t.begin), end);
    pos = end;
  }
  write_plain(pos, w.end);
}

int sheetController::round_end(const measureController& measure, const vector<note_onset>& onsets, int hand,
                               int begin, int end, double real_end) const {
  // a note let go at no particular time ends on the nearest eighth, unless the hand plays again before
  constexpr int step = note_units[NOTE_8];
  const bool brief = begin % step != 0 && end - begin < note_units[NOTE_QUARTER];
  if (end % step == 0 || brief || std::ranges::any_of(measure.tuplets, [&](const tuplet& t) {
        return t.hand == hand && t.has_inside(end);
      })) {
    return end;
  }
  int rounded = static_cast<int>(std::lround(real_end / step)) * step;
  if (rounded <= begin) {
    rounded += step;
  }
  for (const note_onset& o : onsets) {
    if (o.begin > begin && o.begin >= std::min(end, rounded) && o.begin <= rounded + step &&
        find_hand(ctr.getStream().notes[o.note]) == hand) {
      return end;
    }
  }
  return rounded;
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

void sheetController::build_display_notes(measureController& measure) {
  const midi& stream = ctr.getStream();
  const int bar_begin = count_64ths(stream, measure.getTick());
  const int len = find_measure_count(stream, measure) * unit_64th;

  measure.displayNotes.clear();

  // grace notes lead into a note of this measure from this measure or the end of the one before, and take no time,
  // so they are kept apart from the notes that do
  const int index = measure.notes.empty() ? -1 : stream.notes[measure.notes.front()].measure;
  vector<pair<int, int>> graces;  // grace note and the note it leads into
  vector<note_onset> onsets;
  const auto find_in = [](const vector<trill>& all, int idx) {
    return std::ranges::find_if(
        all, [&](const trill& t) { return std::ranges::find(t.notes, idx) != t.notes.end(); });
  };
  const vector<trill> trills = find_trills(measure);
  const auto find_trill = [&](int idx) { return find_in(trills, idx); };
  for (int idx : measure.notes) {
    const auto trilled = find_trill(idx);
    if (trilled != trills.end()) {
      // a trill can start on its upper note
      if (idx == trilled->main) {
        const int lead = trilled->notes.front();
        onsets.push_back(
            {idx, find_note_begin(stream, measure, stream.notes[lead]) * unit_64th, lead == idx ? -1 : lead});
      }
      continue;
    }
    const int main = find_grace_main(idx);
    const int ahead = main >= 0 ? stream.notes[main].measure - index : -1;
    if (ahead < 0 || ahead > 1) {
      onsets.push_back({idx, find_note_begin(stream, measure, stream.notes[idx]) * unit_64th});
    }
    else if (ahead == 0) {
      graces.push_back(make_pair(idx, main));
    }
  }
  if (index > 0) {
    const measureController& before = stream.measureMap[index - 1];
    const vector<trill> trills_before = find_trills(before);
    for (int idx : before.notes) {
      if (find_in(trills_before, idx) != trills_before.end()) {
        continue;
      }
      const int main = find_grace_main(idx);
      const bool leads_here = main >= 0 && stream.notes[main].measure == index;
      // a live note left out of the measure before stays a grace note when the one it leads into turns out
      // short
      const bool can_stay = ctr.getLiveState() && !onsets.empty() && is_grace_length(idx);
      if ((leads_here || can_stay) &&
          std::ranges::find(before.displayNotes, idx, &sheetNote::oriNote) == before.displayNotes.end()) {
        graces.push_back(make_pair(
            idx, leads_here ? main : std::ranges::min_element(onsets, {}, &note_onset::begin)->note));
      }
    }
  }
  std::ranges::sort(graces,
                    [&](const auto& a, const auto& b) { return stream.notes[a.first].x < stream.notes[b.first].x; });
  find_rolls(onsets);

  // a grace note leading into a rolled chord is where the roll begins, so it joins the chord instead
  std::erase_if(graces, [&](const pair<int, int>& grace) {
    auto it = std::ranges::find(onsets, grace.second, &note_onset::note);
    if (it == onsets.end() || it->arpeggio < 0) {
      return false;
    }
    const note_onset joined = {grace.first, it->begin, it->lead, it->arpeggio};
    onsets.push_back(joined);
    return true;
  });

  // a grace note on a stronger beat than the note it leads into brings that note's chord back onto it
  auto find_weight = [](int pos) {
    return pos == 0 ? 32 : std::countr_zero(static_cast<unsigned int>(pos / unit_64th));
  };
  for (const auto& [grace, main] : graces) {
    auto it = std::ranges::find(onsets, main, &note_onset::note);
    if (stream.notes[grace].measure != index || it == onsets.end()) {
      continue;
    }
    const int from = find_note_begin(stream, measure, stream.notes[grace]) * unit_64th;
    const int to = it->begin;
    if (from < to && find_weight(from) > find_weight(to)) {
      for (auto& o : onsets) {
        if (o.begin == to && stream.notes[o.note].track == stream.notes[main].track) {
          o.begin = from;
          o.lead = grace;
          o.keeps_length = true;
        }
      }
    }
  }

  place_onsets(measure, onsets);

  // where the same key is next played in this measure
  vector<std::array<int, 3>> strikes;  // track, key, and position
  strikes.reserve(onsets.size());
  for (const auto& o : onsets) {
    strikes.push_back({stream.notes[o.note].track, stream.notes[o.note].y, o.begin});
  }
  std::ranges::sort(strikes);
  auto find_restrike = [&](int idx, int begin) {
    const note& src = stream.notes[idx];
    const auto next = std::ranges::upper_bound(strikes, std::array<int, 3>{src.track, src.y, begin});
    const bool found = next != strikes.end() && (*next)[0] == src.track && (*next)[1] == src.y;
    return found ? std::min(len, (*next)[2]) : len;
  };

  // where the stave of each hand changes clef
  std::array<int, 2> clef_begin = {len, len};
  for (const auto& o : onsets) {
    const int hand = find_hand(stream.notes[o.note]);
    if (measure.clefs[hand] != measure.last_clefs[hand] && o.begin >= measure.clef_turns[hand]) {
      clef_begin[hand] = std::min(clef_begin[hand], o.begin);
    }
  }
  for (int hand = STAVE_TREBLE; hand <= STAVE_BASS; ++hand) {
    if (measure.clefs[hand] != measure.last_clefs[hand]) {
      measure.clef_turns[hand] = clef_begin[hand];
    }
  }

  // the pedal lets a played note last until the next one of its hand
  const double time_64th = find_64th_time(stream, measure);
  const auto find_ring_end = [&](const note& src, int begin, bool tie_in) {
    if (!is_played() || src.ring <= src.duration) {
      return 0;
    }
    const double sound = tie_in ? src.x + src.ring - measure.getLocation() : src.ring;
    return static_cast<int>(std::min<double>(2 * len, (tie_in ? 0 : begin) + sound / time_64th * unit_64th));
  };
  const auto find_next = [&](int hand, int begin) {
    int next = std::numeric_limits<int>::max();
    for (const note_onset& o : onsets) {
      if (o.begin > begin && find_hand(stream.notes[o.note]) == hand) {
        next = std::min(next, o.begin);
      }
    }
    return next;
  };

  auto add_note = [&](const note_onset& o, bool tie_in) {
    const int idx = o.note;
    const note& src = stream.notes[idx];
    const int hand = find_hand(src);
    const int begin = o.begin;
    const bool tie_out = std::ranges::find(measure.tie_out_notes, idx) != measure.tie_out_notes.end();
    int end = len;
    const int ring_end = find_ring_end(src, begin, tie_in);
    const auto trilled = tie_in ? trills.end() : find_trill(idx);
    const int last_tick = trilled != trills.end() ? trilled->end : src.tick + src.written_ticks;
    if (!tie_out) {
      // the notes of a chord last as if struck with its first, and one continued from another measure until
      // it ends
      const int from = o.lead >= 0 && !o.keeps_length ? stream.notes[o.lead].tick : src.tick;
      const double played = to_64ths(stream, last_tick - from);
      double real_end =
          tie_in ? to_64ths(stream, last_tick - measure.getTick()) * unit_64th : begin + played * unit_64th;
      end = tie_in ? (find_note_end(stream, src) - bar_begin) * unit_64th
                   : begin + find_value_count(played) * unit_64th;
      if (ring_end > end) {
        const int next = find_next(hand, begin);
        if (next > end && next < len && sheetMeasure::rings_until(ring_end, end, next)) {
          end = next;
          real_end = next;
        }
      }
      end = std::min(len, fit_end(measure, onsets, hand, begin, end, real_end));
      if (is_played()) {
        end = std::min(len, round_end(measure, onsets, hand, begin, end, real_end));
      }
    }
    if (trilled != trills.end() && trilled->next >= 0) {
      const auto next = std::ranges::find(onsets, trilled->next, &note_onset::note);
      end = next != onsets.end() && next->begin > begin ? next->begin : end;
    }
    // a rest too short to write is part of the note before it
    if (!tie_out && std::ranges::none_of(measure.tuplets, [&](const tuplet& t) {
          return t.hand == hand && (t.has_inside(end) || t.has_inside(begin) || t.begin == begin);
        })) {
      const int next = find_next(hand, end - 1);
      const bool nearly = is_played() && end - begin >= (next - begin) / 4 * 3;
      end = nearly || next - end < rest_min_units ? next : end;
    }
    // a key played again well before a note's rounded end cuts that note short, on the sixteenth grid if it can
    const int restrike = find_restrike(idx, begin);
    if (!tie_out && end > restrike) {
      const auto inside = [&](const tuplet& t) { return t.hand == hand && t.has_inside(restrike); };
      const int snapped = restrike - restrike % note_units[NOTE_16];
      if (std::ranges::any_of(measure.tuplets, inside)) {
        end = restrike;
      }
      else if (end - restrike >= legato_units) {
        end = snapped > begin ? snapped : restrike;
      }
    }
    // a held live note may have only just crossed the barline
    end = std::min(len, std::max(end, begin + (tie_in ? note_units[NOTE_16] : unit_64th)));
    if (begin < clef_begin[hand]) {
      end = std::min(end, clef_begin[hand]);
    }
    write_note(measure, {idx, hand, begin, end, o.arpeggio, tie_in, tie_out, ring_end,
                         trilled != trills.end() ? trilled->upper : -1});
  };

  for (const auto& o : onsets) {
    add_note(o, false);
  }
  for (int idx : measure.tie_in_notes) {
    if (displayMeasure.empty() || !displayMeasure.back().has_cut(idx)) {
      add_note({idx, 0}, true);
    }
  }

  // a lone grace note is an eighth and a group are sixteenths, all placed where their note begins
  for (const auto& [grace, main] : graces) {
    auto it = std::ranges::find(onsets, main, &note_onset::note);
    if (it == onsets.end()) {
      continue;
    }
    const int count = std::ranges::count(graces, main, &pair<int, int>::second);
    sheetNote piece{};
    piece.displayBegin = it->begin;
    piece.displayAcc = ACC_NONE;
    piece.stave = STAVE_NONE;
    piece.left = true;
    piece.visible = true;
    piece.oriNote = grace;
    piece.display_type = count == 1 ? NOTE_8 : NOTE_16;
    piece.sheet_y = stream.notes[grace].sheetY;
    piece.arpeggio = -1;
    piece.grace_of = main;
    piece.trill = -1;
    piece.units = note_units[piece.display_type];
    piece.tuplet = -1;
    measure.displayNotes.push_back(piece);
  }
}

void sheetController::disectMeasure(measureController& measure) {
  // two voices whose stems run into the other stave are no clearer than one, so a crowded measure is laid out again
  // with a stave in one voice, first the one whose voices sit closer together and both only when needed
  int crowded[2] = {0, 0};
  build_display_notes(measure);
  sheetMeasure dm = layout_measure(measure, {false, false}, crowded);
  int best = crowded[STAVE_TREBLE] + crowded[STAVE_BASS];

  if (best > 0) {
    // a layout points into the notes it was made from, which moving them keeps intact
    deque<sheetNote> best_notes = std::move(measure.displayNotes);
    build_display_notes(measure);
    const deque<sheetNote> notes = measure.displayNotes;

    const bool split[2] = {dm.two_voice[STAVE_TREBLE], dm.two_voice[STAVE_BASS]};
    const bool treble_first = dm.voice_gap[STAVE_TREBLE] <= dm.voice_gap[STAVE_BASS];
    const std::array<bool, 2> options[3] = {{treble_first, !treble_first}, {!treble_first, treble_first}, {true, true}};
    for (const auto& option : options) {
      if ((option[STAVE_TREBLE] && !split[STAVE_TREBLE]) || (option[STAVE_BASS] && !split[STAVE_BASS])) {
        continue;
      }
      int trial[2] = {0, 0};
      measure.displayNotes = notes;
      sheetMeasure trial_dm = layout_measure(measure, option, trial);
      if (trial[STAVE_TREBLE] + trial[STAVE_BASS] < best) {
        best = trial[STAVE_TREBLE] + trial[STAVE_BASS];
        dm = std::move(trial_dm);
        best_notes = std::move(measure.displayNotes);
      }
      if (best == 0) {
        break;
      }
    }
    measure.displayNotes = std::move(best_notes);
  }
  displayMeasure.push_back(std::move(dm));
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

void sheetController::assign_staves_by_pitch(sheetMeasure& dm) const {
  const midi& stream = ctr.getStream();

  // each note goes on the stave of its pitch, a middle c by its place in the chord
  for (const auto& c : dm.chords) {
    for (unsigned int ct = 0; const auto& n : c.second) {
      const note& src = stream.notes[n->oriNote];
      if (src.sheetY > 0) {
        n->stave = STAVE_TREBLE;
      }
      else if (src.sheetY < 0) {
        n->stave = STAVE_BASS;
      }
      else {
        ct >= c.second.size() / 2 ? n->stave = STAVE_TREBLE
                                  : (ct != 0 ? n->stave = STAVE_BASS : n->stave = STAVE_TREBLE);
      }
      ct++;
    }
  }

  // a low part under clearly higher treble notes, with nothing close above it at the time or near it a sixteenth
  // either side, goes down to the bass stave when nothing there reaches within a third of it, a chord's low notes
  // all together
  struct piece {
    const sheetNote* source;
    int note;
    int begin;
    int end;
    int sheet_y;
  };
  vector<piece> pieces;
  pieces.reserve(dm.measure->displayNotes.size());
  for (const auto& c : dm.chords) {
    for (const sheetNote* n : c.second) {
      pieces.push_back({n, n->oriNote, c.first, c.first + note_len(n), stream.notes[n->oriNote].sheetY});
    }
  }
  vector<sheetNote*> absorbed;
  for (unsigned int ch = 0; ch < dm.chords.size(); ++ch) {
    const int begin = dm.chords[ch].first;
    bool rejected = false;
    for (sheetNote* n : dm.chords[ch].second) {
      const int sheet_y = stream.notes[n->oriNote].sheetY;
      if (n->stave != STAVE_TREBLE || n->tie_in || sheet_y > absorb_top) {
        continue;
      }
      const int end = begin + note_len(n);
      bool above = false;
      bool blocked = false;
      constexpr int near = note_units[NOTE_16];
      for (const piece& m : pieces) {
        if (m.begin >= end + near || blocked) {
          break;
        }
        if (m.note == n->oriNote || m.end + near <= begin) {
          continue;
        }
        const bool during = m.begin < end && m.end > begin;
        if (m.source->stave == STAVE_TREBLE) {
          above = above || (during && m.sheet_y >= sheet_y + absorb_gap);
          blocked = m.sheet_y > absorb_top && m.sheet_y < sheet_y + (during ? absorb_gap : absorb_near);
        }
        else {
          blocked = during && m.sheet_y > sheet_y - 2;
        }
      }
      if (above && !blocked) {
        absorbed.push_back(n);
      }
      else {
        rejected = true;
      }
    }
    if (rejected) {
      std::erase_if(absorbed, [&](const sheetNote* m) { return m->displayBegin == begin; });
    }
  }
  for (sheetNote* n : absorbed) {
    n->stave = STAVE_BASS;
  }
}

void sheetController::assign_staves_by_hand(sheetMeasure& dm) const {
  // each hand has its stave, and notes reaching far into the gap go to the other one when they are nearer to
  // it
  const midi& stream = ctr.getStream();
  const auto find_ledgers = [&](const sheetNote* n, int stave) {
    // an octave line counts as one ledger line
    const int line = find_line(*dm.measure, n, stave);
    return std::min(find_ledger_count(line, stave),
                    find_ledger_count(find_octave_y(line, stave, 1), stave) + 1);
  };
  // how far a note reaches into the gap when the other stave is nearer, in steps
  const auto find_reach = [&](const sheetNote* n) {
    const int line = find_line(*dm.measure, n, n->stave);
    const int reach = n->stave == STAVE_TREBLE ? 2 - line : line + 2;
    return find_ledgers(n, find_other_stave(n->stave)) < find_ledgers(n, n->stave) ? reach : 0;
  };

  // a chord moves with most of its notes unless it is too wide, and the notes of a beat only move when most
  // of them stray or some would meet the other stave
  struct struck {
    vector<sheetNote*> notes;
    int beat;
    int stray;
    int reach;
    int most;  // steps into the gap that a note can go
  };
  const int beat_len = sheetMeasure::find_beat(dm.measure->currentTime);
  vector<struck> hands[2];

  // whether the other hand's notes closest in time are an octave or more away
  const auto is_far = [&](unsigned int ch, int hand) {
    constexpr int octave = 7;
    int lo = std::numeric_limits<int>::max();
    int hi = std::numeric_limits<int>::lowest();
    int nearest = std::numeric_limits<int>::max();
    int other_lo = lo;
    int other_hi = hi;
    const int begin = dm.chords[ch].first;
    for (const auto& c : dm.chords) {
      for (const sheetNote* n : c.second) {
        const int sheet_y = stream.notes[n->oriNote].sheetY;
        if (find_hand(stream.notes[n->oriNote]) == hand) {
          lo = c.first == begin ? std::min(lo, sheet_y) : lo;
          hi = c.first == begin ? std::max(hi, sheet_y) : hi;
          continue;
        }
        const bool during = c.first <= begin && begin < c.first + note_len(n);
        const int away = during ? 0 : std::abs(c.first - begin);
        if (away < nearest) {
          nearest = away;
          other_lo = sheet_y;
          other_hi = sheet_y;
        }
        else if (away == nearest) {
          other_lo = std::min(other_lo, sheet_y);
          other_hi = std::max(other_hi, sheet_y);
        }
      }
    }
    if (other_hi < other_lo) {
      return false;
    }
    return hand == 0 ? lo - other_hi >= octave : other_lo - hi >= octave;
  };

  for (unsigned int ch = 0; ch < dm.chords.size(); ++ch) {
    const auto& c = dm.chords[ch];
    struck chord[2];
    for (sheetNote* n : c.second) {
      const int hand = find_hand(stream.notes[n->oriNote]);
      n->stave = hand == 0 ? STAVE_TREBLE : STAVE_BASS;
      if (!n->tie_in) {
        chord[hand].notes.push_back(n);
      }
    }
    for (int hand = 0; hand < 2; ++hand) {
      if (chord[hand].notes.empty()) {
        continue;
      }
      chord[hand].beat = c.first / beat_len;
      chord[hand].reach = 0;
      for (const sheetNote* n : chord[hand].notes) {
        chord[hand].reach = std::max(chord[hand].reach, find_reach(n));
      }
      const bool strays = chord[hand].reach >= 2 * stray_ledgers;
      chord[hand].most = 2 * (strays && is_far(ch, hand) ? far_stray_ledgers : stray_ledgers);
      chord[hand].stray = std::ranges::count_if(
          chord[hand].notes, [&](const sheetNote* n) { return find_reach(n) >= chord[hand].most; });
      hands[hand].push_back(chord[hand]);
    }
  }

  // whether a hand played its last notes of the measure before on the other stave
  const auto ended_away = [&](int hand) {
    const int before = dm.measure->getNumber() - 2;
    if (before < 0 || before >= static_cast<int>(stream.measureMap.size())) {
      return false;
    }
    int latest = -1;
    bool away = false;
    for (const sheetNote& n : stream.measureMap[before].displayNotes) {
      if (!n.tie_in && n.displayBegin >= latest && find_hand(stream.notes[n.oriNote]) == hand) {
        latest = n.displayBegin;
        away = n.stave != (hand == 0 ? STAVE_TREBLE : STAVE_BASS);
      }
    }
    return away;
  };

  constexpr int wide = 10;  // steps
  struct beat_run {
    unsigned int first;
    unsigned int last;
    int stray = 0;
    int total = 0;
    int nearer = 0;     // notes that the other stave is nearer to
    bool deep = false;  // whether most notes only stay as the hands are far apart
    bool moves = false;
  };
  for (auto& chords : hands) {
    vector<beat_run> beats;
    for (unsigned int first = 0, last = 0; first < chords.size(); first = last) {
      beat_run b = {first, first};
      bool meets = false;
      int deep = 0;
      for (last = first; last < chords.size() && chords[last].beat == chords[first].beat; ++last) {
        b.stray += chords[last].stray;
        b.total += chords[last].notes.size();
        meets = meets || chords[last].reach >= chords[last].most + 2;
        for (const sheetNote* n : chords[last].notes) {
          const int reach = find_reach(n);
          b.nearer += reach > 0;
          deep += reach >= 2 * stray_ledgers;
        }
      }
      b.last = last;
      b.deep = 2 * deep > b.total;
      b.moves = b.stray > 0 && (2 * b.stray > b.total || meets);
      beats.push_back(b);
    }

    // a hand stays on the other stave for as long as that is nearer, and goes there a beat early when it can
    const int count = beats.size();
    bool away = ended_away(&chords == &hands[0] ? 0 : 1);
    for (beat_run& b : beats) {
      b.moves = b.moves || (away && (b.deep || b.nearer == b.total));
      away = b.moves;
    }
    for (int i = count - 2; i >= 0; --i) {
      const bool first = i == 0 || beats[i - 1].moves;
      beats[i].moves = beats[i].moves || (beats[i + 1].moves &&
                                          (beats[i].deep || (first && beats[i].nearer == beats[i].total)));
    }

    for (const beat_run& b : beats) {
      if (!b.moves) {
        continue;
      }
      const bool whole = b.stray == 0;
      for (unsigned int i = b.first; i < b.last; ++i) {
        auto& notes = chords[i].notes;
        const int low = stream.notes[notes.front()->oriNote].sheetY;
        const int high = stream.notes[notes.back()->oriNote].sheetY;
        const int other = find_other_stave(notes.front()->stave);
        const int count = notes.size();
        const bool splits = high - low > wide;
        for (sheetNote* n : notes) {
          const bool nearer = find_ledgers(n, other) <= find_ledgers(n, n->stave);
          const bool goes = splits
                                ? find_reach(n) >= (whole ? 2 * stray_ledgers : chords[i].most)
                                : 2 * chords[i].stray > count || ((whole || 2 * b.stray > b.total) && nearer);
          n->stave = goes ? other : n->stave;
        }
      }
    }
  }

  // where the hands cross between the staves, the one nearer to the other stave goes there
  for (const auto& c : dm.chords) {
    float upper_low = std::numeric_limits<float>::lowest();
    float lower_high = std::numeric_limits<float>::max();
    int over[2][2] = {};
    for (const sheetNote* n : c.second) {
      const float y = findStaveY(find_line(*dm.measure, n, n->stave), n->stave);
      if (n->stave == STAVE_TREBLE) {
        upper_low = std::max(upper_low, y);
      }
      else {
        lower_high = std::min(lower_high, y);
      }
      over[n->stave][STAVE_TREBLE] += find_ledgers(n, STAVE_TREBLE);
      over[n->stave][STAVE_BASS] += find_ledgers(n, STAVE_BASS);
    }
    if (upper_low + 2 * head_half <= lower_high ||
        std::ranges::any_of(c.second, [](const sheetNote* n) { return n->tie_in; })) {
      continue;
    }
    const int to_bass = over[STAVE_TREBLE][STAVE_BASS] - over[STAVE_TREBLE][STAVE_TREBLE];
    const int to_treble = over[STAVE_BASS][STAVE_TREBLE] - over[STAVE_BASS][STAVE_BASS];
    for (sheetNote* n : c.second) {
      n->stave = to_treble <= to_bass ? STAVE_TREBLE : STAVE_BASS;
    }
  }
}

sheetMeasure sheetController::layout_measure(measureController& measure, const std::array<bool, 2>& one_voice,
                                             int (&crowded)[2]) {
  const midi& stream = ctr.getStream();

  sheetMeasure dm;
  dm.setParent(measure);
  dm.one_voice[STAVE_TREBLE] = one_voice[STAVE_TREBLE];
  dm.one_voice[STAVE_BASS] = one_voice[STAVE_BASS];
  dm.buildChordMap(measure.displayNotes);

  if (is_by_hand()) {
    assign_staves_by_hand(dm);
  }
  else {
    assign_staves_by_pitch(dm);
  }

  // the piece that a tied one goes on from, or the first when that is in another measure
  const auto find_earlier = [&](unsigned int ch, const sheetNote* n) -> const sheetNote* {
    const note& src = stream.notes[n->oriNote];
    for (int earlier = static_cast<int>(ch) - 1; earlier >= 0; --earlier) {
      for (const sheetNote* m : dm.chords[earlier].second) {
        if (m->oriNote == n->oriNote) {
          return m;
        }
      }
    }
    if (src.measure >= 0 && src.measure < static_cast<int>(stream.measureMap.size()) &&
        &stream.measureMap[src.measure] != &measure) {
      for (const sheetNote& m : stream.measureMap[src.measure].displayNotes) {
        if (m.oriNote == n->oriNote && !m.tie_in) {
          return &m;
        }
      }
    }
    return nullptr;
  };

  // a tie never switches staves, so a continued note stays where it started
  for (unsigned int ch = 0; ch < dm.chords.size(); ++ch) {
    for (sheetNote* n : dm.chords[ch].second) {
      if (!n->tie_in) {
        continue;
      }
      const sheetNote* prev = find_earlier(ch, n);
      if (prev && prev->stave != STAVE_NONE) {
        n->stave = prev->stave;
      }
    }
  }

  // notes on the same line share a stave, unless each hand has its own
  for (const auto& c : dm.chords) {
    for (unsigned int ct = is_by_hand() ? c.second.size() : 1; ct < c.second.size(); ++ct) {
      if (stream.notes[c.second[ct]->oriNote].sheetY == stream.notes[c.second[ct - 1]->oriNote].sheetY) {
        c.second[ct]->stave = c.second[ct - 1]->stave;
      }
    }
  }

  // a grace note goes with the note it leads into
  auto find_main = [&](const sheetNote* g) -> sheetNote* {
    for (const auto& c : dm.chords) {
      for (sheetNote* n : c.second) {
        if (c.first == g->displayBegin && n->oriNote == g->grace_of && !n->tie_in) {
          return n;
        }
      }
    }
    return nullptr;
  };
  for (sheetNote* g : dm.graces) {
    const sheetNote* main = find_main(g);
    g->stave = main ? main->stave : (stream.notes[g->oriNote].sheetY >= 0 ? STAVE_TREBLE : STAVE_BASS);
  }

  // a stave far from its lines moves an octave nearer under an 8va or 8vb line, and notes still too far away get
  // markers instead, though they keep their stave for rests
  const sheetMeasure* prev = displayMeasure.empty() ? nullptr : &displayMeasure.back();
  for (int idx : measure.tie_out_notes) {
    if (prev && prev->has_cut(idx)) {
      dm.cut_notes.push_back(idx);
    }
  }
  vector<int> octave[2];
  for (int stave = STAVE_TREBLE; stave <= STAVE_BASS; ++stave) {
    find_octaves(dm, stave, prev ? prev->octave_out[stave] : 0, octave[stave]);
  }
  auto place = [&](sheetNote* n, int ch) {
    const sheetNote* earlier = n->tie_in && ch >= 0 ? find_earlier(ch, n) : nullptr;
    n->octaves = earlier ? earlier->octaves : ch >= 0 ? octave[n->stave][ch] : 0;
    n->sheet_y = find_octave_y(find_line(measure, n, n->stave), n->stave, n->octaves);
    n->out_of_bounds = n->sheet_y > getStaveRenderLimit().first || n->sheet_y < getStaveRenderLimit().second;
  };
  for (unsigned int ch = 0; ch < dm.chords.size(); ++ch) {
    for (sheetNote* n : dm.chords[ch].second) {
      place(n, ch);
    }
  }
  for (sheetNote* g : dm.graces) {
    auto it = std::ranges::find(dm.chords, g->displayBegin, &pair<int, vector<sheetNote*>>::first);
    place(g, it == dm.chords.end() ? -1 : it - dm.chords.begin());
  }

  // accidentals in force on each line of each stave, starting with those of the key signature
  constexpr int acc_unknown = -1;
  constexpr int line_count = MAX_STAVE_IDX - MIN_STAVE_IDX + 1;
  std::array<std::array<int, line_count>, 2> in_force;
  for (int line = 0; line < line_count; ++line) {
    in_force[STAVE_TREBLE][line] = find_key_accidental(measure.currentKey, line + MIN_STAVE_IDX);
    in_force[STAVE_BASS][line] = in_force[STAVE_TREBLE][line];
  }

  // tied continuations keep the accidental shown on their first piece, and grace notes come before their
  // chord
  auto read_acc = [&](sheetNote* n) {
    const note& src = stream.notes[n->oriNote];
    int& acc = in_force[n->stave][src.sheetY - MIN_STAVE_IDX];
    if (!n->out_of_bounds && !n->tie_in && acc != src.accType) {
      n->displayAcc = src.accType == ACC_NONE ? ACC_NATURAL : src.accType;
      acc = src.accType;
    }
  };
  auto grace = dm.graces.begin();
  for (const auto& c : dm.chords) {
    for (; grace != dm.graces.end() && (*grace)->displayBegin <= c.first; ++grace) {
      read_acc(*grace);
    }
    // two pitches on one line both show theirs, as does the next note there
    const auto find_pair = [&](unsigned int i) {
      return i + 1 < c.second.size() && c.second[i]->stave == c.second[i + 1]->stave &&
             stream.notes[c.second[i]->oriNote].sheetY == stream.notes[c.second[i + 1]->oriNote].sheetY &&
             stream.notes[c.second[i]->oriNote].y != stream.notes[c.second[i + 1]->oriNote].y;
    };
    for (unsigned int i = 0; i < c.second.size(); ++i) {
      const bool with_next = find_pair(i);
      const bool with_last = i > 0 && find_pair(i - 1);
      int& acc = in_force[c.second[i]->stave][stream.notes[c.second[i]->oriNote].sheetY - MIN_STAVE_IDX];
      if (with_next || with_last) {
        acc = acc_unknown;
      }
      read_acc(c.second[i]);
      if (with_last && !with_next) {
        acc = acc_unknown;
      }
    }
  }

  const int len = find_measure_count(stream, measure) * unit_64th;
  dm.find_voices(len);
  for (sheetNote* g : dm.graces) {
    const sheetNote* main = find_main(g);
    g->voice = main ? main->voice : 0;
  }

  // a duplicate within one voice is hidden behind the first, which is the continuing tie if there is one
  for (const auto& c : dm.chords) {
    for (unsigned int ct = 1; ct < c.second.size(); ++ct) {
      sheetNote* n = c.second[ct];
      for (unsigned int prev = 0; prev < ct; ++prev) {
        const sheetNote* m = c.second[prev];
        if (m->visible && m->voice == n->voice && m->stave == n->stave &&
            stream.notes[m->oriNote].y == stream.notes[n->oriNote].y) {
          n->visible = false;
          break;
        }
      }
    }
  }

  const bool open = ctr.getLiveState() && &measure == &stream.measureMap.back();
  dm.cut_ties(len);
  dm.close_gaps(len, open, is_played());
  dm.find_rests(len, open);

  dm.build_stem_groups(len);
  place_rests(dm);
  dm.build_beams(len);
  dm.set_stem_dirs();
  keep_in_sheet(dm);
  separate_staves(dm, crowded);
  avoid_ties(dm);
  dm.find_tuplet_marks();
  dm.place_heads();

  find_chord_widths(dm);
  find_spacing(dm);

  return dm;
}

float sheetController::find_sheet_top() const { return ctr.menuHeight + sheet_margin; }

float sheetController::find_sheet_bottom() const {
  // the sheet's height is fixed even while it is hidden, so layout does not depend on it being shown
  return ctr.menuHeight + ctr.menuHeight + ctr.sheetHeight - sheet_margin;
}

void sheetController::place_rests(sheetMeasure& dm) {
  for (auto& cd : dm.s_chordData) {
    for (int part = 0; part < part_count; ++part) {
      const int stave = part_stave(part);
      const int type = cd.rests[part];
      if (type < 0) {
        continue;
      }
      if (!dm.two_voice[stave] || cd.rest_shared[stave]) {
        // a stave's only rest moves outwards past notes of the other stave
        const bool treble = stave == STAVE_TREBLE;
        const stem_group& near = cd.groups[find_part(find_other_stave(stave), treble ? 0 : 1)];
        const stem_group& far = cd.groups[find_part(find_other_stave(stave), treble ? 1 : 0)];
        const stem_group& other = near.empty() ? far : near;
        for (int step = 0; !other.empty() && step < rest_shift_max; ++step) {
          const float y = find_rest_y(type, stave, cd.rest_shift[part]);
          const bool clear =
              treble ? y + find_rest_extent(type, true) <= findStaveY(other.hi, STAVE_BASS) - head_half
                     : y - find_rest_extent(type, false) >= findStaveY(other.lo, STAVE_TREBLE) + head_half;
          if (clear) {
            break;
          }
          cd.rest_shift[part] += treble ? 2 : -2;
        }
        continue;
      }

      // a voice's rest moves towards its side of the stave and on past the other voice's notes,
      // whole and half rests staying on a line
      const bool upper = part_voice(part) == 0;
      const stem_group& other = cd.groups[find_part(stave, upper ? 1 : 0)];
      const bool is_block = type == NOTE_WHOLE || type == NOTE_HALF;
      int shift = upper ? (is_block ? 2 : 4) : -4;
      bool clear = other.empty();
      const float room = head_half + (is_block ? block_rest_clearance : rest_clearance) +
                         (other.staccato ? staccato_room : 0);
      for (int step = 0; !clear && step < rest_shift_max; ++step) {
        const float y = find_rest_y(type, stave, shift);
        clear = upper ? y + find_rest_extent(type, true) <= findStaveY(other.hi, stave) - room
                      : y - find_rest_extent(type, false) >= findStaveY(other.lo, stave) + room;
        if (!clear) {
          shift += upper ? 2 : -2;
        }
      }

      // a rest with no room, or only room far from its stave, is left out
      const float y = find_rest_y(type, stave, shift);
      for (int voice = 0; voice < 2; ++voice) {
        const int near = find_other_stave(stave);
        const stem_group& g = cd.groups[find_part(near, voice)];
        clear =
            clear && (g.empty() || y + find_rest_extent(type, true) <= findStaveY(g.hi, near) - head_half ||
                      y - find_rest_extent(type, false) >= findStaveY(g.lo, near) + head_half);
      }
      const bool in_gap = stave == STAVE_TREBLE
                              ? !upper && y + find_rest_extent(type, true) > findStaveY(-4, stave)
                              : upper && y - find_rest_extent(type, false) < findStaveY(4, stave);
      const bool at_edge = y - find_rest_extent(type, false) < find_sheet_top() + rest_edge_room ||
                           y + find_rest_extent(type, true) > find_sheet_bottom() - rest_edge_room;
      if (!clear || in_gap || at_edge) {
        cd.rests[part] = -1;
      }
      else {
        cd.rest_shift[part] = shift;
      }
    }
  }

  // a column that only held those rests goes too
  for (int ch = static_cast<int>(dm.chords.size()) - 1; ch >= 0; --ch) {
    const sheetChordData& cd = dm.s_chordData[ch];
    if (dm.chords[ch].second.empty() && std::ranges::all_of(cd.rests, [](int r) { return r < 0; })) {
      dm.chords.erase(dm.chords.begin() + ch);
      dm.s_chordData.erase(dm.s_chordData.begin() + ch);
    }
  }
}

float sheetController::find_other_voice_bound(const sheetMeasure& dm, int first, int last, int part, int dir) {
  // the nearest edge of the other voice's notes and rests in these chords, which a stem pointing at it stops short of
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

bool sheetController::clears_other_voice(const sheetMeasure& dm, int first, int last, int part, int dir, int lo, int hi,
                                         float len) {
  // a stem or beam turned towards the other voice of its stave must stop short of that voice's notes and rests in
  // every chord it reaches over, its own and those between
  const int stave = part_stave(part);
  const float bound = find_other_voice_bound(dm, first, last, part, dir);
  if (dir == FLAG_DOWN) {
    return findStaveY(lo, stave) + len + stave_clearance <= bound;
  }
  return findStaveY(hi, stave) - len - stave_clearance >= bound;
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

  // a voice turns around only when its stems, shortened as far as they may go, then stop short of the other voice,
  // and otherwise drawing shortens them against the edge of the sheet
  auto stops_short = [&](int first, int last, int part, int dir, int lo, int hi, float len, float give, float& limit) {
    const int stave = part_stave(part);
    limit = find_other_voice_bound(dm, first, last, part, dir) + (dir == FLAG_DOWN ? -1 : 1) * stave_clearance;
    return dir == FLAG_DOWN ? findStaveY(lo, stave) + len - give <= limit : findStaveY(hi, stave) - len + give >= limit;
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
    if (dir == b.dir ||
        (b.fixed && !stops_short(b.chords.front(), b.chords.back(), b.part(), dir, lo, hi, len,
                                 beam_stem_len - beam_min_len, limit))) {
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
                            std::abs((hi - mid) - (mid - lo)), beam, ch, part, fixed, flag, lo, hi, len, false});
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
    return !u.fixed && (stave == STAVE_TREBLE ? u.flipped_tip >= sheet_top(u) : u.flipped_tip <= sheet_bottom(u));
  };
  // or, for a beam in the way of another, when its shortened stems do
  auto fits_short = [&](const stem_unit& u, int stave) {
    return !u.fixed && (stave == STAVE_TREBLE ? u.flipped_tip + u.give >= sheet_top(u)
                                              : u.flipped_tip - u.give <= sheet_bottom(u));
  };
  // a voice may still turn away from the gap when that keeps it clear of the other voice on its own stave
  auto turns_aside = [&](const stem_unit& u, int stave) {
    const bool fits = stave == STAVE_TREBLE ? u.flipped_tip >= sheet_top(u) : u.flipped_tip <= sheet_bottom(u);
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
            if (std::ranges::find(dm.chords[e].second, n->oriNote, &sheetNote::oriNote) != dm.chords[e].second.end()) {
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
        if (std::ranges::find(dm.chords[e].second, n->oriNote, &sheetNote::oriNote) != dm.chords[e].second.end()) {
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
    // a beam may overshoot by as much as its stems can shorten, since it is pulled back inside the sheet when drawn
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
          fits_away(b.chords.front(), b.chords.back(), lo, hi, beam_stem_len + levels * beam_step + beam_thickness,
                    beam_stem_len - beam_min_len)) {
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

int sheetController::place_accidentals(vector<sheetNote*>& marked) {
  int width = 0;
  for (unsigned int low = 0, high = marked.size(); low < high;) {
    const bool from_top = low + high == marked.size();
    const unsigned int at = from_top ? --high : low++;
    sheetNote* n = marked[at];
    const int symbol = getAccType(n->displayAcc);
    const int y = -n->sheet_y * ctr.barWidth / 2;
    n->acc_x = 0;
    for (bool moved = true; moved;) {
      moved = false;
      for (unsigned int i = 0; i < marked.size(); ++i) {
        // those not placed yet are the ones between
        if (i == at || (i >= low && i < high)) {
          continue;
        }
        const int other = getAccType(marked[i]->displayAcc);
        const int other_y = -marked[i]->sheet_y * ctr.barWidth / 2;
        const int other_end = marked[i]->acc_x + getSymbolWidth(other) + acc_gap;
        const bool apart = y - find_acc_height(symbol) >= other_y + find_acc_depth(other) ||
                           y + find_acc_depth(symbol) <= other_y - find_acc_height(other);
        if (!apart && n->acc_x < other_end &&
            n->acc_x + getSymbolWidth(symbol) + acc_gap > marked[i]->acc_x) {
          n->acc_x = other_end;
          moved = true;
        }
      }
    }
    width = std::max(width, n->acc_x + getSymbolWidth(symbol));
  }
  return width;
}

int sheetController::step_past_accidentals(vector<sheetNote*> (&marked)[2], const int (&marks_left)[2]) {
  // those of the bass stave move left together until they clear those of the treble stave between the staves
  int step = 0;
  for (bool moved = true; moved;) {
    moved = false;
    for (const sheetNote* a : marked[STAVE_TREBLE]) {
      for (const sheetNote* b : marked[STAVE_BASS]) {
        const int symbol_a = getAccType(a->displayAcc);
        const int symbol_b = getAccType(b->displayAcc);
        const int y_a = findStaveY(a->sheet_y, STAVE_TREBLE);
        const int y_b = findStaveY(b->sheet_y, STAVE_BASS);
        const int x_a = marks_left[STAVE_TREBLE] + a->acc_x;
        const int x_b = marks_left[STAVE_BASS] + b->acc_x + step;
        const int end_a = x_a + getSymbolWidth(symbol_a) + acc_gap;
        const bool apart = y_a + find_acc_depth(symbol_a) <= y_b - find_acc_height(symbol_b) ||
                           y_b + find_acc_depth(symbol_b) <= y_a - find_acc_height(symbol_a);
        if (!apart && x_b < end_a && x_b + getSymbolWidth(symbol_b) + acc_gap > x_a) {
          step += end_a - x_b;
          moved = true;
        }
      }
    }
  }
  for (sheetNote* b : marked[STAVE_BASS]) {
    b->acc_x += step;
  }
  return step;
}

bool sheetController::shares_head(const sheetMeasure& dm, int ch, int stave) const {
  // one pitch where the voices meet is a single notehead with two stems when both draw it alike
  const stem_group& upper = dm.s_chordData[ch].groups[find_part(stave, 0)];
  const stem_group& lower = dm.s_chordData[ch].groups[find_part(stave, 1)];
  if (upper.lo != lower.hi || upper.flipped || lower.flipped || !upper.has_stem() || !lower.has_stem() ||
      upper.dir != FLAG_UP || lower.dir != FLAG_DOWN) {
    return false;
  }
  const auto& c = dm.chords[ch].second;
  const auto find_meeting = [&](int part) {
    const auto it = std::ranges::find_if(
        c, [&](const sheetNote* n) { return in_part(n, part) && n->sheet_y == upper.lo; });
    return it != c.end() ? *it : nullptr;
  };
  const sheetNote* above = find_meeting(find_part(stave, 0));
  const sheetNote* below = find_meeting(find_part(stave, 1));
  const auto& notes = ctr.getStream().notes;
  return above != nullptr && below != nullptr && notes[above->oriNote].y == notes[below->oriNote].y &&
         above->dots == below->dots &&
         getSymbolType(above->display_type) == getSymbolType(below->display_type);
}

void sheetController::find_chord_widths(sheetMeasure& dm) {
  const int head = getSymbolWidth(SYM_HEAD_STD);

  for (unsigned int ch = 0; ch < dm.chords.size(); ++ch) {
    sheetChordData& cd = dm.s_chordData[ch];
    const auto& c = dm.chords[ch].second;

    int left = 0;
    int right = 0;

    // notes of the bass stave step right of those of the treble stave on the same height
    vector<sheetNote*> marked[2];
    int marks_left[2] = {0, 0};
    int cross_shift = 0;
    for (const sheetNote* n : c) {
      for (const sheetNote* m : c) {
        const bool drawn = n->visible && m->visible && !n->out_of_bounds && !m->out_of_bounds;
        if (drawn && n->stave == STAVE_TREBLE && m->stave == STAVE_BASS &&
            std::abs(findStaveY(n->sheet_y, STAVE_TREBLE) - findStaveY(m->sheet_y, STAVE_BASS)) <
                ctr.barWidth - 1) {
          cross_shift = head;
        }
      }
    }

    for (int stave = STAVE_TREBLE; stave <= STAVE_BASS; ++stave) {
      stem_group& upper = cd.groups[find_part(stave, 0)];
      stem_group& lower = cd.groups[find_part(stave, 1)];
      if (upper.empty() && lower.empty()) {
        continue;
      }

      for (int part = find_part(stave, 0); part <= find_part(stave, 1); ++part) {
        stem_group& g = cd.groups[part];
        g.head_width = 0;
        for (int i = g.first; !g.empty() && i <= g.last; ++i) {
          if (in_part(c[i], part)) {
            g.head_width = std::max(g.head_width, getSymbolWidth(getSymbolType(c[i]->display_type)));
          }
        }
      }

      // a lower voice reaching the upper one steps right, so their stems line up between the heads
      upper.shift = stave == STAVE_BASS ? cross_shift : 0;
      lower.shift = 0;
      if (!upper.empty() && !lower.empty() && upper.lo - lower.hi <= 1 && !shares_head(dm, ch, stave)) {
        const int upper_right = upper.flipped && upper.dir != FLAG_DOWN ? head + upper.head_width : upper.head_width;
        const int lower_left = lower.flipped && lower.dir == FLAG_DOWN ? -head : 0;
        lower.shift = upper_right - lower_left;
        // crossing voices would have their stems side by side over the same notes, so they move further apart
        if (upper.has_stem() && lower.has_stem() && upper.stem_lo < lower.stem_hi) {
          lower.shift += voice_cross_gap;
        }
      }
      lower.shift += upper.shift;

      // accidentals of both voices go leftwards from the outer notes inwards, each as close as the others
      // allow
      for (unsigned int i = 0; i < c.size(); ++i) {
        if (c[i]->visible && !c[i]->out_of_bounds && c[i]->stave == stave && has_acc(c[i])) {
          marked[stave].push_back(c[i]);
        }
      }
      int acc_width = place_accidentals(marked[stave]);

      int stave_left = 0;
      for (const stem_group* g : {&upper, &lower}) {
        if (!g->empty() && g->flipped && g->dir == FLAG_DOWN) {
          stave_left = std::max(stave_left, head - g->shift);
        }
      }
      marks_left[stave] = stave_left;
      if (stave == STAVE_BASS && acc_width > 0) {
        acc_width += step_past_accidentals(marked, marks_left);
      }
      if (acc_width > 0) {
        left = std::max(left, stave_left + accSpacing + acc_width);
      }
      left = std::max(left, stave_left);

      for (int part = find_part(stave, 0); part <= find_part(stave, 1); ++part) {
        stem_group& g = cd.groups[part];
        if (g.empty()) {
          continue;
        }
        // measured from the voice's own anchor, so both voices share the accidental columns
        g.acc_x = stave_left + accSpacing + g.shift;

        int g_right = g.head_width;
        if (g.flipped && g.dir != FLAG_DOWN) {
          g_right = head + g.head_width;
        }

        // dots sit right after the noteheads, tucked under an up flag rather than past it
        if (g.dots > 0) {
          g.dot_x = g_right + dotSpacing;
          // the upper voice's dots also step past a lower voice moved in beside them
          if (part_voice(part) == 0 && lower.shift > upper.shift) {
            g.dot_x = std::max(g.dot_x, lower.shift - upper.shift + lower.head_width + dotSpacing);
          }
          g_right = g.dot_x + find_dots_width(g.dots);
        }

        if (g.has_flag()) {
          const int flag_w = getSymbolWidth(g.flag_type, g.dir);
          g_right = std::max(g_right, g.dir == FLAG_DOWN ? flag_w : head - stemWidth + flag_w);
        }

        right = std::max(right, g.shift + g_right);
      }
    }

    // a rolled chord's wavy line stands left of its noteheads and accidentals
    cd.arpeggio_x = 0;
    if (std::ranges::any_of(c, [](const sheetNote* n) { return n->arpeggio >= 0 && !n->out_of_bounds; })) {
      cd.arpeggio_x = std::lround(left + arpeggio_gap + arpeggio_width / 2);
      left = std::lround(left + arpeggio_gap + arpeggio_width);
    }

    // grace notes stand left of everything else, each stave's in a row
    cd.grace_x = 0;
    int grace_w[2] = {0, 0};
    for (const sheetNote* g : dm.graces) {
      if (g->displayBegin == dm.chords[ch].first && !g->out_of_bounds) {
        grace_w[g->stave] += find_grace_width(g);
      }
    }
    if (grace_w[STAVE_TREBLE] + grace_w[STAVE_BASS] > 0) {
      cd.grace_x = left + grace_lead + std::max(grace_w[STAVE_TREBLE], grace_w[STAVE_BASS]);
      left = cd.grace_x;
    }

    // a new clef stands left of all of them
    cd.clef_x = 0;
    if (starts_clef(dm, STAVE_TREBLE, ch) || starts_clef(dm, STAVE_BASS, ch)) {
      cd.clef_x = left + sigSpacing + small_clef_width;
      left = cd.clef_x;
    }

    // rests are centered on the notehead column
    for (int part = 0; part < part_count; ++part) {
      if (cd.rests[part] < 0) {
        continue;
      }
      const int rest_w = getSymbolWidth(get_rest_symbol(cd.rests[part]));
      const int rest_x = (head - rest_w) / 2;
      const int dot_w = is_dotted_type(cd.rests[part]) ? dotSpacing + getSymbolWidth(SYM_DOT) : 0;
      left = std::max(left, -rest_x);
      right = std::max(right, rest_x + rest_w + dot_w);
    }

    // room for the out-of-bounds marker, centered on the notehead column
    for (const auto* n : c) {
      if (n->out_of_bounds) {
        if (n->stave == STAVE_TREBLE) {
          cd.oob_high = true;
        }
        else {
          cd.oob_low = true;
        }
        left = std::max(left, oobWidth / 2 - head / 2);
        right = std::max(right, head / 2 + oobWidth / 2);
      }
    }

    cd.leftWidth = left;
    cd.rightWidth = right;
  }
}

void sheetController::find_spacing(sheetMeasure& dm) {
  const int len = find_measure_count(ctr.getStream(), *dm.measure) * unit_64th;
  const float quarter = note_units[NOTE_QUARTER];

  // space is linear in time within a measure, so equal durations always get equal room,
  // and the shortest gap sets the rate so busy measures get more of it
  int shortest = len;
  for (unsigned int ch = 0; ch < dm.chords.size(); ++ch) {
    const int next = ch + 1 < dm.chords.size() ? dm.chords[ch + 1].first : len;
    shortest = std::min(shortest, std::max(1, next - dm.chords[ch].first));
  }
  // live measures keep one rate so notes already placed stay put as more arrive
  const int reference = ctr.getLiveState() ? live_unit : std::max(shortest, min_unit);
  const float per_unit = std::sqrt(quarter / reference) / quarter;

  for (unsigned int ch = 0; ch < dm.chords.size(); ++ch) {
    sheetChordData& cd = dm.s_chordData[ch];
    const bool last = ch + 1 == dm.chords.size();
    const int next = last ? len : dm.chords[ch + 1].first;
    cd.ideal = std::max(1, next - dm.chords[ch].first) * per_unit;
    cd.min_space = cd.rightWidth + (last ? trail_pad : chord_gap + dm.s_chordData[ch + 1].leftWidth);
  }

  dm.rest_ideal = len * per_unit;
}

int sheetController::find_measure_fixed(int measureNum, bool includeSig) {
  sheetMeasure& dm = displayMeasure[measureNum];

  int width = sigSpacing * 2;  // default side spacing
  if (find_clef_change(measureNum) != nullptr) {
    width += small_clef_width + sigSpacing;
  }

  width += draw_signatures(*dm.measure, 0, includeSig, false);

  // double bar line on time/key changes
  if (!dm.measure->keySignatures.empty() || !dm.measure->timeSignatures.empty()) {
    width += sigSpacing;
  }

  // ending bar line
  if (measureNum + 1 == ctr.getMeasureCount()) {
    if (!ctr.getLiveState()) {
      width += sigSpacing + endSpacing;
    }
  }

  return width;
}

int sheetController::draw_signatures(const measureController& measure, int x, bool page_start, bool visible) {
  // the last of several in a measure stands for all of them, and a page starts with its key either way
  int width = 0;
  const bool changes = !measure.keySignatures.empty();
  const keySig& key = changes ? measure.keySignatures.back() : measure.currentKey;
  if (key.getAcc() != 0 ? changes || page_start : changes && key.getPrev() != nullptr) {
    if (visible) {
      drawKeySignature(key, x, measure.clefs);
    }
    width += getKeyWidth(key) + sigSpacing;
  }
  if (!measure.timeSignatures.empty()) {
    const timeSig& time = measure.timeSignatures.back();
    if (visible) {
      drawTimeSignature(time, x + width);
    }
    width += getTimeWidth(time) + sigSpacing;
  }
  return width;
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

float sheetController::find_content_width(const sheetMeasure& dm, float scale) {
  // a measure holding only tied notes is not empty
  if (dm.chords.empty()) {
    return lead_pad + std::max(dm.rest_ideal * scale, static_cast<float>(getSymbolWidth(SYM_REST_WHOLE)) + lead_pad);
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
  if (ctr.getLiveState()) {
    draw_layer();
    draw_playhead();
    return;
  }

  const int measure = std::max(1, ctr.getCurrentMeasure());
  lay_out_page(ctr.getStream(), measure);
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
    measure_labels.push_back({m, measure_x + sigSpacing / 20.0f, static_cast<float>(barline_x),
                              m == measureRange.first});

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
      // double bar line on time/key changes
      const measureController& next_measure = stream.measureMap[m];
      if (!next_measure.keySignatures.empty() || !next_measure.timeSignatures.empty()) {
        offset += sigSpacing;
        drawLineEx(offset, ctr.menuHeight + ctr.barMargin, offset,
                   ctr.menuHeight + ctr.barMargin + 4 * ctr.barWidth + ctr.barSpacing, 2, ctr.bgSheetNote);
        barline_x = offset;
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

  const bool last_page = next >= ctr.getMeasureCount();
  add_playhead_stop(last_page ? ctr.getLastTime() : displayMeasure[next].measure->getLocation(), system_end);
}

void sheetController::draw_playhead() {
  if (playhead_stops.empty()) {
    return;
  }
  constexpr float arrow_size = 10;
  constexpr float arrow_side = 4;
  const float x = find_playhead_x();
  const float tip = ctr.menuHeight + arrow_size;
  draw_line_smooth(x, ctr.menuHeight, x, tip, 1, ctr.bgNow);
  draw_line_smooth(x - arrow_side, tip - arrow_side, x, tip, 1, ctr.bgNow);
  draw_line_smooth(x + arrow_side, tip - arrow_side, x, tip, 1, ctr.bgNow);
}

void sheetController::add_playhead_stop(double time, float x) {
  if (playhead_stops.empty() || (time > playhead_stops.back().time && x > playhead_stops.back().x)) {
    playhead_stops.push_back({time, x});
  }
}

float sheetController::find_playhead_x() {
  const auto after = std::upper_bound(playhead_stops.begin(), playhead_stops.end(), ctr.timeOffset,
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
  // a line runs over the chords whose notes on the stave are moved, until those notes stop sounding, and carries on
  // the line of the measure before when there is one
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
    add_obstacle(span.x0, x1, y - half, y + (hooked ? hook : 1));
  }
}

void sheetController::add_obstacle(float x0, float x1, float top, float bottom) {
  // only what rises above the treble stave can meet a measure number
  if (top < ctr.menuHeight + ctr.barMargin) {
    label_obstacles.push_back({x0, x1, top, bottom});
  }
}

float sheetController::find_label_y(float x, float width, float ink_top, float ink_bottom, float y) const {
  // at its default height a label may sit under floating ties, but once displaced it goes over the whole
  // column, so it never ends up wedged between ties and notes
  const auto in_column = [&](const label_obstacle& ob) {
    return ob.x1 >= x - label_pad && ob.x0 <= x + width + label_pad;
  };
  float column_top = std::numeric_limits<float>::max();
  bool clear = true;
  for (const auto& ob : label_obstacles) {
    if (in_column(ob)) {
      column_top = std::min(column_top, ob.top);
      clear &= ob.bottom <= y + ink_top - label_pad;
    }
  }
  const float over = clear ? y : std::min(y, column_top - ink_bottom - label_pad);
  if (over >= ctr.menuHeight) {
    return over;
  }

  // with no room over it, the lowest gap it fits in
  for (float gap = y; gap >= ctr.menuHeight; --gap) {
    const auto hits = [&](const label_obstacle& ob) {
      return in_column(ob) && ob.bottom > gap + ink_top - label_pad && ob.top < gap + ink_bottom + label_pad;
    };
    if (std::ranges::none_of(label_obstacles, hits)) {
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

void sheetController::draw_measure(const sheetMeasure& dm, int measure_x, int measure_end) {
  beam_lines.resize(dm.beams.size());
  for (unsigned int b = 0; b < dm.beams.size(); ++b) {
    beam_lines[b] = find_beam_line(dm, dm.beams[b]);
  }

  // how far each chord reaches above and below the staves, so markers can stack past it
  chord_top.assign(dm.chords.size(), findStaveY(10, STAVE_TREBLE));
  chord_bottom.assign(dm.chords.size(), findStaveY(-10, STAVE_BASS));
  part_reach.assign(dm.chords.size(), {});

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
          add_obstacle(rest_x, rest_x + rest_w, y - find_rest_extent(rest, false), y + find_rest_extent(rest, true));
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

int sheetController::stem_anchor(const sheetMeasure& dm, const beam_group& beam, int ch) const {
  return chord_x[ch] + dm.s_chordData[ch].groups[beam.part()].shift;
}

float sheetController::find_stem_x(int anchor, int dir) const {
  // stems sit on the right edge of the notehead going up, the left edge going down, on whole pixels to stay crisp
  return std::round(dir == FLAG_DOWN ? anchor + stemWidth / 2.0f : anchor + head_width_exact - stemWidth / 2.0f);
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
  // a dot follows whatever is on its own row, so it only moves past a flipped notehead or a lower voice right beside it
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
  const int lo_y = findStaveY(g.stem_lo, stave);
  const int hi_y = findStaveY(g.stem_hi, stave);

  if (g.dir == FLAG_DOWN) {
    int tip = lo_y + len;
    // pulled back to clear the other stave, but never past the shortest allowed stem
    if (g.limited) {
      tip = std::max<int>(std::min<float>(tip, g.limit), lo_y + shortest);
    }
    // even when nothing else works, a stem stops at the edge of the sheet, and short of an octave line there as
    // long as it keeps its shortest length
    const float edge = std::max<float>(bottom, lo_y + shortest);
    return std::min<int>(tip, std::min(edge, find_sheet_bottom()));
  }
  int tip = hi_y - len;
  if (g.limited) {
    tip = std::min<int>(std::max<float>(tip, g.limit), hi_y - shortest);
  }
  const float edge = std::min<float>(top, hi_y - shortest);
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

    if (has_acc(n)) {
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

    // ties around the heads run from centre to centre, ties between them from edge to edge, never from the dots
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
    if (hidden->visible || hidden->out_of_bounds || hidden->stave != stave || hidden->voice != part_voice(part) ||
        !(hidden->tie_in || hidden->tie_out)) {
      continue;
    }
    const int sheet_y = hidden->sheet_y;
    auto twin =
        std::ranges::find_if(c, [&](const sheetNote* n) { return in_part(n, part) && n->sheet_y == sheet_y; });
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
    const float base = down ? findStaveY(g.stem_hi, stave) + stem_attach : findStaveY(g.stem_lo, stave) - stem_attach;

    float tip = 0;
    if (g.beam >= 0) {
      const beam_line& line = beam_lines[g.beam];
      tip = line.y0 + line.slope * (stem_x - line.x0);
    }
    else {
      tip = find_flag_y(g, stave, find_stem_edge(dm, ch, ch, part, true), find_stem_edge(dm, ch, ch, part, false));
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

    if (has_acc(n)) {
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
  if (g.staccato && g.has_stem()) {
    draw_staccato(dm, ch, part);
  }
}

void sheetController::draw_staccato(const sheetMeasure& dm, int ch, int part) {
  // on the side of the noteheads, in the middle of a space, unless notes of another part are there
  const stem_group& g = dm.s_chordData[ch].groups[part];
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
    return;
  }
  for (const sheetNote* n : dm.chords[ch].second) {
    if (n->visible && !n->out_of_bounds && std::abs(findStaveY(n->sheet_y, n->stave) - y) < ctr.barWidth) {
      return;
    }
  }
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

void sheetController::draw_arpeggios(const sheetMeasure& dm, int ch) {
  // each rolled chord gets one wavy line from its lowest note to its highest, across both staves when it spans them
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

    // whole segments of leland's wiggle turned upright, centred on the notes, each glyph's baseline running up its
    // right edge once turned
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
  const int acc = has_acc(g) ? getGlyphWidth(getAccType(g->displayAcc), grace_size) + grace_acc_gap : 0;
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
      const float acc = has_acc(g) ? getGlyphWidth(getAccType(g->displayAcc), grace_size) + grace_acc_gap : 0;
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
        if (has_acc(g)) {
          const int acc = getAccType(g->displayAcc);
          drawSymbol(acc, grace_size, row[i].x - grace_acc_gap - getGlyphWidth(acc, grace_size), row[i].y - baseline,
                     ctr.bgSheetNote);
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

    const float left = row[0].x - (has_acc(row[0].n) ? grace_acc_gap + 8 : 0);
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
    tip = up ? std::min(tip, findStaveY(g.hi, beam.stave) - clear) : std::max(tip, findStaveY(g.lo, beam.stave) + clear);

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

      // nor past a stemless note on the beam's side, which matters more than a little room from the other stave
      const stem_group& g = dm.s_chordData[ch].groups[beam.part()];
      const float clear = head_half + 2 + (levels - 1) * beam_step + beam_thickness;
      room = std::min(room, up ? findStaveY(g.hi, beam.stave) - clear - line_y
                               : line_y - findStaveY(g.lo, beam.stave) - clear);
    }
    y0 += (up ? 1.0f : -1.0f) * std::clamp(shift, 0.0f, std::max(room, 0.0f));
  }

  // even when nothing else works, a beam stays inside the sheet (its other levels stack towards the notes), and short
  // of an octave line there as long as its stems keep their shortest length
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
  auto levels = [&](int i) { return dm.s_chordData[beam.chords[i]].groups[beam.part()].flag_type - FLAGTYPE_8 + 1; };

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
        segment(stem_x(i) - std::min(beamlet_width, (stem_x(i) - stem_x(i - 1)) / 2), stem_x(i) + half, level);
      }
      i = j + 1;
    }
  }
}

float sheetController::find_tie_arc(float t, float shoulder) const {
  // flat at the ends' height, rising with shoulders that grow on longer ties
  return 1.0f - std::pow(std::abs(2.0f * t - 1.0f), shoulder);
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

void sheetController::draw_tie(float x0, float x1, float y, bool up, float flip_y, int start_note, int end_note,
                               float top, float bottom) {
  if (x1 - x0 < tie_min_len) {
    const float mid = (x0 + x1) / 2;
    x0 = mid - tie_min_len / 2;
    x1 = mid + tie_min_len / 2;
  }

  // doubled notes tied to doubled notes would stack identical ties, so only the first is drawn
  for (const auto& t : drawn_ties) {
    if (t.up == up && std::abs(t.y - y) < 3 && std::abs(t.x1 - x1) < 3 && std::abs(t.x0 - x0) < tie_merge_gap) {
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
  // a flat tie slips between close noteheads, and when nothing fits the usual shape is kept rather than a deep arc
  const float flatter = std::max(tie_min_height, height * 0.5f);
  const candidate candidates[] = {
      {y, up, height},         {y, up, flatter},           {y, up, tie_min_height},
      {y, up, height * 1.6f},  {flip_y, !up, height},      {flip_y, !up, flatter},
      {flip_y, !up, tie_min_height},
  };
  // the first that misses noteheads and stays clear of an octave line, else the first missing noteheads
  auto clear_of_heads = [&](const candidate& c) {
    return !tie_hits_heads(x0, x1, c.y, c.up, c.height, shoulder, std::min(thickness, c.height * 0.7f), start_note,
                           end_note);
  };
  auto clear_of_edge = [&](const candidate& c) {
    return c.up ? c.y - c.height - tie_end_width >= top : c.y + c.height + tie_end_width <= bottom;
  };
  auto clear_of_both = [&](const candidate& c) { return clear_of_heads(c) && clear_of_edge(c); };
  auto it = std::ranges::find_if(candidates, clear_of_both);
  if (it == std::end(candidates)) {
    it = std::ranges::find_if(candidates, clear_of_heads);
  }
  const candidate chosen = it == std::end(candidates) ? candidates[0] : *it;

  const float sign = chosen.up ? -1.0f : 1.0f;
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

int sheetController::getSymbolWidth(const int symbol) {
  switch (symbol) {
    case SYM_HEAD_WHOLE:
      return 15;
    case SYM_HEAD_HALF:
      return 13;
    case SYM_HEAD_STD:
      return 13;
    case SYM_FLAG_8U:
      return 12;
    case SYM_FLAG_8D:
      return 13;
    case SYM_FLAG_16U:
      return 11;
    case SYM_FLAG_16D:
      return 13;
    case SYM_FLAG_32U:
      return 11;
    case SYM_FLAG_32D:
      return 13;
    case SYM_FLAG_64U:
      return 11;
    case SYM_FLAG_64D:
      return 13;
    case SYM_ACC_FLAT:
      return 8;
    case SYM_ACC_NATURAL:
      return 7;
    case SYM_ACC_SHARP:
      return 10;
    case SYM_ACC_DSHARP:
      return 11;
    case SYM_ACC_DFLAT:
      return 15;
    case SYM_DOT:
      return 4;
    case SYM_REST_WHOLE:
      return 18;
    case SYM_REST_HALF:
      return 13;
    case SYM_REST_4:
      return 9;
    case SYM_REST_8:
      return 11;
    case SYM_REST_16:
      return 13;
    case SYM_REST_32:
      return 15;
    case SYM_REST_64:
      return 17;
    default:
      logQ("invalid symbol:", symbol);
      break;
  }

  return -1;
}

int sheetController::getSymbolWidth(const int flagType, const int dir) {
  switch (flagType) {
    case FLAGTYPE_STEM:
      return stemWidth;
    case FLAGTYPE_8:
      switch (dir) {
        case FLAG_UP:
          return getSymbolWidth(SYM_FLAG_8U);
        case FLAG_DOWN:
          return getSymbolWidth(SYM_FLAG_8D);
      }
      break;
    case FLAGTYPE_16:
      switch (dir) {
        case FLAG_UP:
          return getSymbolWidth(SYM_FLAG_16U);
        case FLAG_DOWN:
          return getSymbolWidth(SYM_FLAG_16D);
      }
      break;
    case FLAGTYPE_32:
      switch (dir) {
        case FLAG_UP:
          return getSymbolWidth(SYM_FLAG_32U);
        case FLAG_DOWN:
          return getSymbolWidth(SYM_FLAG_32D);
      }
      break;
    case FLAGTYPE_64:
      switch (dir) {
        case FLAG_UP:
          return getSymbolWidth(SYM_FLAG_64U);
        case FLAG_DOWN:
          return getSymbolWidth(SYM_FLAG_64D);
      }
      break;
    case FLAGTYPE_NONE:
      return 0;
  }

  return -1;
}

int sheetController::getAccType(const int accType) {
  switch (accType) {
    case ACC_FLAT:
      return SYM_ACC_FLAT;
    case ACC_SHARP:
      return SYM_ACC_SHARP;
    case ACC_NATURAL:
      return SYM_ACC_NATURAL;
    case ACC_DSHARP:
      return SYM_ACC_DSHARP;
    case ACC_DFLAT:
      return SYM_ACC_DFLAT;
    default:
      return 0;
  }
}

int sheetController::find_acc_height(const int symbol) {
  switch (symbol) {
    case SYM_ACC_FLAT:
    case SYM_ACC_DFLAT:
      return 18;
    case SYM_ACC_DSHARP:
      return 6;
    default:
      return 13;
  }
}

int sheetController::find_acc_depth(const int symbol) {
  switch (symbol) {
    case SYM_ACC_FLAT:
    case SYM_ACC_DFLAT:
      return 7;
    case SYM_ACC_DSHARP:
      return 6;
    default:
      return 13;
  }
}

int sheetController::get_rest_symbol(const int noteType) {
  switch (noteType) {
    case NOTE_WHOLE:
      return SYM_REST_WHOLE;
    case NOTE_HALF:
      return SYM_REST_HALF;
    case NOTE_QUARTER_DOT:
    case NOTE_QUARTER:
      return SYM_REST_4;
    case NOTE_8:
      return SYM_REST_8;
    case NOTE_16:
      return SYM_REST_16;
    case NOTE_32:
      return SYM_REST_32;
    default:
      return SYM_REST_64;
  }
}

int sheetController::getSymbolType(const int noteType) {
  switch (noteType) {
    case NOTE_LARGE:
    case NOTE_WHOLE_DOT:
    case NOTE_WHOLE:
      return SYM_HEAD_WHOLE;
    case NOTE_HALF_DOT:
    case NOTE_HALF:
      return SYM_HEAD_HALF;
    case NOTE_QUARTER_DOT:
    case NOTE_QUARTER:
    case NOTE_8_DOT:
    case NOTE_8:
    case NOTE_16_DOT:
    case NOTE_16:
    case NOTE_32:
    case NOTE_64:
      return SYM_HEAD_STD;
    default:
      logQ("invalid note type:", noteType);
      break;
  }

  return -1;
}
