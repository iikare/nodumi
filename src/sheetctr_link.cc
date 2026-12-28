#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

#include "define.h"
#include "enum.h"
#include "sheetctr.h"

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

int sheetController::find_note_begin(const midi& stream, const measureController& measure,
                                     const note& n) const {
  // snap to the nearest grid position
  const int grid = find_grid();
  const int pos = static_cast<int>(std::lround(to_64ths(stream, n.tick - measure.getTick()) / grid)) * grid;
  return std::clamp(pos, 0, (find_measure_count(stream, measure) - 1) / grid * grid);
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
  read_dynamics(stream);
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
