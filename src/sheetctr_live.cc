#include <algorithm>
#include <bit>

#include "define.h"
#include "sheetctr.h"

namespace {

// tells different runs of values apart
class fingerprint {
 public:
  template <class... T>
  void add(const T&... values) {
    (mix(std::bit_cast<uint64_t>(static_cast<double>(values))), ...);
  }
  void add_list(const vector<int>& values) {
    add(values.size());
    for (int value : values) {
      add(value);
    }
  }
  void add_signatures(const measureController& m) {
    add(m.currentTime.getTop(), m.currentTime.getBottom(), m.currentKey.getKey());
  }
  uint64_t get() const { return state; }

 private:
  void mix(uint64_t value) {
    state = (state ^ value) * 0x9E3779B97F4A7C15ull;
    state ^= state >> 32;
  }

  uint64_t state = 1;
};

}  // namespace

void sheetController::pop_live_measure() {
  sheetMeasure& last = displayMeasure.back();
  measureController& measure = *last.measure;
  popped.push_back({static_cast<int>(displayMeasure.size()) - 1, measure.getLocation(),
                    std::move(live_inputs.back()), std::move(last), std::move(measure.displayNotes)});
  displayMeasure.pop_back();
  live_inputs.pop_back();
}

uint64_t sheetController::find_played_input(const midi& stream, int index) const {
  const auto& measures = stream.measureMap;
  const auto& notes = stream.notes;
  const int count = measures.size();
  fingerprint all;
  const auto add_note = [&](const note& n) {
    all.add(n.tick, n.tickDuration, n.written_ticks, n.track, n.measure, n.duration, n.ring, n.x, n.y,
            n.sheetY, n.accType);
  };
  all.add(find_grid(), is_quantized(), is_by_hand(), index + 1 == count);

  int first = notes.size();
  int last = -1;
  for (int m = std::max(0, index - 1); m < std::min(count, index + 2); ++m) {
    const measureController& measure = measures[m];
    all.add(measure.getTick(), measure.getTickLen(), measure.getLocation(), measure.beats.back(),
            measure.looseness);
    all.add_signatures(measure);
    if (m > index) {
      break;
    }
    all.add_list(measure.notes);
    all.add_list(measure.tie_in_notes);
    all.add_list(measure.tie_out_notes);
    for (int idx : measure.tie_in_notes) {
      add_note(notes[idx]);
    }
    for (int idx : measure.notes) {
      first = std::min(first, idx);
      last = std::max(last, idx);
    }
  }

  // grace notes and their runs can reach into the measures around
  constexpr double reach = 0.6 * UNIT_TPS;
  if (last >= 0) {
    const double from = notes[first].x - reach;
    const double until = notes[last].x + reach;
    while (first > 0 && notes[first - 1].x >= from) {
      --first;
    }
    for (int i = first; i < static_cast<int>(notes.size()) && notes[i].x <= until; ++i) {
      add_note(notes[i]);
    }
  }
  return all.get();
}

uint64_t sheetController::find_looks_input(const midi& stream, int index) const {
  const measureController& measure = stream.measureMap[index];
  fingerprint all;
  all.add(is_by_hand(), index + 1 == static_cast<int>(stream.measureMap.size()), measure.getTickLen());
  all.add_signatures(measure);
  all.add_list(measure.tie_out_notes);
  for (const sheetNote& piece : measure.displayNotes) {
    const note& n = stream.notes[piece.oriNote];
    all.add(n.y, n.sheetY, n.accType, n.track, n.measure);
  }
  return all.get();
}

bool sheetController::lay_out_live(midi& stream) {
  auto& measures = stream.measureMap;
  const int count = measures.size();
  bool changed = displayMeasure.size() + popped.size() != measures.size();
  // a layout also depends on the measures before it
  bool same_before = true;
  for (int m = displayMeasure.size(); m < count; ++m) {
    measureController& measure = measures[m];
    const auto old = std::ranges::find(popped, m, &popped_measure::index);
    same_before = same_before && old != popped.end();

    const uint64_t played = find_played_input(stream, m);
    bool same = same_before && old->input.played == played;
    layout_input input;
    if (!same) {
      build_display_notes(measure);
      input = {played,
               find_looks_input(stream, m),
               {measure.displayNotes.begin(), measure.displayNotes.end()},
               measure.tuplets};
      same = same_before && old->input.looks == input.looks && old->input.written == input.written &&
             old->input.tuplets == input.tuplets;
    }

    if (same) {
      changed = changed || old->location != measure.getLocation();
      old->input.played = played;
      measure.displayNotes = std::move(old->notes);
      measure.tuplets = old->input.tuplets;
      displayMeasure.push_back(std::move(old->layout));
      displayMeasure.back().setParent(measure);
      live_inputs.push_back(std::move(old->input));
    }
    else {
      lay_out_notes(measure);
      live_inputs.push_back(std::move(input));
      same_before = false;
      changed = true;
    }
  }
  popped.clear();
  return changed;
}
