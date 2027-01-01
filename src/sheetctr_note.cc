#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>

#include "define.h"
#include "enum.h"
#include "sheetctr.h"

namespace {

// beats strictly inside a value starting off the beat, which it would hide, or in compound meter (whose beats
// are dotted) inside one starting on the beat that does not last whole beats
int find_hidden_beats(int pos, int count, int beat) {
  const int inside = (pos + count - 1) / beat - pos / beat;
  if (pos % beat != 0) {
    return inside;
  }
  return beat % 3 == 0 && count % beat != 0 ? inside : 0;
}

// splits [begin, end) in 64ths into as few tied values as reads well: extra dots cost a little, a tied piece
// off its own grid costs a piece, and a value hiding the beats it crosses costs most of one per beat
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

}  // namespace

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
    piece.accent = !piece.tie_in && w.note < static_cast<int>(accented.size()) && accented[w.note];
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

void sheetController::build_display_notes(measureController& measure) {
  const midi& stream = ctr.getStream();
  const int bar_begin = count_64ths(stream, measure.getTick());
  const int len = find_measure_count(stream, measure) * unit_64th;

  measure.displayNotes.clear();

  // grace notes lead into a note of this measure from this measure or the end of the one before, and take no
  // time, so they are kept apart from the notes that do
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
  std::ranges::sort(graces, [&](const auto& a, const auto& b) {
    return stream.notes[a.first].x < stream.notes[b.first].x;
  });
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
    // a key played again well before a note's rounded end cuts that note short, on the sixteenth grid if it
    // can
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
  build_display_notes(measure);
  lay_out_notes(measure);
}

void sheetController::lay_out_notes(measureController& measure) {
  // two voices whose stems run into the other stave are no clearer than one, so a crowded measure is laid out
  // again with a stave in one voice, first the one whose voices sit closer together and both only when needed
  int crowded[2] = {0, 0};
  sheetMeasure dm = layout_measure(measure, {false, false}, crowded);
  int best = crowded[STAVE_TREBLE] + crowded[STAVE_BASS];

  if (best > 0) {
    // a layout points into the notes it was made from, which moving them keeps intact
    deque<sheetNote> best_notes = std::move(measure.displayNotes);
    build_display_notes(measure);
    const deque<sheetNote> notes = measure.displayNotes;

    const bool split[2] = {dm.two_voice[STAVE_TREBLE], dm.two_voice[STAVE_BASS]};
    const bool treble_first = dm.voice_gap[STAVE_TREBLE] <= dm.voice_gap[STAVE_BASS];
    const std::array<bool, 2> options[3] = {
        {treble_first, !treble_first}, {!treble_first, treble_first}, {true, true}};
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
  place_dynamics(dm);
  displayMeasure.push_back(std::move(dm));
}
