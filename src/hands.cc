#include "hands.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <limits>

namespace {

constexpr int key_count = 128;
constexpr int middle_c = 60;
constexpr int lowest_split = 43;  // lowest key that can go to the right hand
constexpr int split_count = 37;

constexpr double chord_spread = 0.03;  // quarter notes
constexpr double held_least = 0.05;    // that a note must go on for to be held under the next chord

// tuned on piano pieces with a track for each hand
constexpr float start_cost = 0.3f;      // per semitone the first split is from middle c
constexpr float move_cost = 1.2f;       // per semitone the split moves, less after a pause
constexpr float repeat_cost = 20;       // for it to move past a key that is struck again
constexpr double repeat_time = 1.1;     // quarter notes
constexpr float repeat_weight = 0.25f;  // of a chord made up of such keys
constexpr float ledger_cost = 0.25f;    // per ledger line between the staves past the first
constexpr float first_ledger_cost = 0.1f;
constexpr float wide_cost = 5;  // per semitone past the span of a hand
constexpr int usual_span = 12;
constexpr float gap_worth = 0.3f;  // per semitone between the hands
constexpr int gap_most = 12;
constexpr float full_ledger_weight = 4;  // when two hands can't play all that sounds
constexpr float full_gap_worth = 0.1f;

using split_costs = std::array<float, split_count>;

// ledger lines a key needs on the side of the other stave
float find_inner_cost(int key, bool right) {
  constexpr int steps[] = {0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6};
  const int step = (key / 12 - middle_c / 12) * 7 + steps[key % 12];
  const int ledgers = std::max(0, (right ? 2 - step : step + 2) / 2);
  return ledgers == 0 ? 0 : first_ledger_cost + ledger_cost * (ledgers - 1);
}

}  // namespace

vector<char> find_hands(const vector<hand_note>& notes, int hand_range) {
  const int hand_span = std::min(usual_span, hand_range) + std::max(0, hand_range - MAX_HAND_RANGE);
  const int note_count = notes.size();
  vector<char> hands(note_count, 0);
  vector<std::array<char, split_count>> from;  // the split before each one, for every chord
  vector<int> chord_begin;

  split_costs best;
  for (int i = 0; i < split_count; ++i) {
    best[i] = start_cost * std::abs(lowest_split + i - middle_c);
  }

  std::array<double, key_count> held;  // end of the last note of each key
  held.fill(std::numeric_limits<double>::lowest());
  std::array<double, key_count> last_struck = held;
  std::array<int, key_count> struck;
  split_costs steps;  // for the split to move between each one and the one under it
  for (int first = 0, last = 0; first < note_count; first = last) {
    const double begin = notes[first].begin;
    struck.fill(0);
    for (last = first; last < note_count && notes[last].begin - begin < chord_spread; ++last) {
      ++struck[notes[last].key];
    }
    const double pause = first == 0 ? 0 : begin - notes[chord_begin.back()].begin;
    chord_begin.push_back(first);

    // the cheapest way from any split to each one
    const auto is_repeated = [&](int key) { return begin - last_struck[key] < repeat_time; };
    auto& before = from.emplace_back();
    for (int i = 0; i < split_count; ++i) {
      const int key = lowest_split + i - 1;
      steps[i] =
          move_cost / (1 + std::max(0.0, pause)) + (struck[key] > 0 && is_repeated(key) ? repeat_cost : 0);
      before[i] = i;
      if (i > 0 && best[i - 1] + steps[i] < best[i]) {
        best[i] = best[i - 1] + steps[i];
        before[i] = before[i - 1];
      }
    }
    for (int i = split_count - 2; i >= 0; --i) {
      if (best[i + 1] + steps[i + 1] < best[i]) {
        best[i] = best[i + 1] + steps[i + 1];
        before[i] = before[i + 1];
      }
    }

    // what each split makes of the keys down
    const auto is_down = [&](int key) { return struck[key] > 0 || held[key] > begin + held_least; };
    int lowest = 0;
    int highest = key_count - 1;
    while (!is_down(lowest)) {
      ++lowest;
    }
    while (!is_down(highest)) {
      --highest;
    }

    // chords too wide or full for two hands only follow the staves
    constexpr int most_struck = 10;
    int reach = lowest + hand_range;
    while (reach >= lowest && (reach >= key_count || !is_down(reach))) {
      --reach;
    }
    int rest_low = reach + 1;
    while (rest_low < highest && !is_down(rest_low)) {
      ++rest_low;
    }
    const bool playable = last - first <= most_struck && highest - rest_low <= hand_range;
    const float wide_weight = playable ? wide_cost : 0;
    const float inner_weight = playable ? 1 : full_ledger_weight;
    const float gap_weight = playable ? gap_worth : full_gap_worth;

    const bool repeats = std::all_of(notes.begin() + first, notes.begin() + last,
                                     [&](const hand_note& n) { return is_repeated(n.key); });
    const float weight = (repeats ? repeat_weight : 1) / (last - first);

    float inner = 0;
    int left_top = -1;
    for (int key = 0; key < key_count; ++key) {
      const bool right = key >= lowest_split;
      inner += struck[key] * find_inner_cost(key, right);
      left_top = !right && is_down(key) ? key : left_top;
    }
    int right_low = lowest_split;
    for (int i = 0; i < split_count; ++i) {
      const int split = lowest_split + i;
      if (i > 0) {
        const int key = split - 1;
        inner += struck[key] * (find_inner_cost(key, false) - find_inner_cost(key, true));
        left_top = is_down(key) ? key : left_top;
      }
      right_low = std::max(right_low, split);
      while (right_low <= highest && !is_down(right_low)) {
        ++right_low;
      }
      float cost = inner * inner_weight;
      const bool has_left = left_top >= 0;
      const bool has_right = right_low <= highest;
      if (has_left) {
        cost += wide_weight * std::max(0, left_top - lowest - hand_span);
      }
      if (has_right) {
        cost += wide_weight * std::max(0, highest - right_low - hand_span);
      }
      if (has_left && has_right) {
        cost -= gap_weight * std::min(gap_most, right_low - left_top);
      }
      best[i] += cost * weight;
    }

    for (int i = first; i < last; ++i) {
      held[notes[i].key] = std::max(held[notes[i].key], notes[i].end);
      last_struck[notes[i].key] = begin;
    }
  }

  int split = std::ranges::min_element(best) - best.begin();
  for (int chord = static_cast<int>(chord_begin.size()) - 1, last = note_count; chord >= 0; --chord) {
    for (int i = chord_begin[chord]; i < last; ++i) {
      hands[i] = notes[i].key < lowest_split + split;
    }
    last = chord_begin[chord];
    split = from[chord][split];
  }
  return hands;
}
