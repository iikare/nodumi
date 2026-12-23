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
constexpr float beyond_cost = 30;  // past the range of a hand
constexpr float gap_worth = 0.3f;  // per semitone between the hands
constexpr int gap_most = 12;
constexpr float full_ledger_weight = 4;  // when two hands can't play all that sounds
constexpr float full_gap_worth = 0.1f;
constexpr float known_cost = 0.12f;    // for a chord to change from the hand already shown
constexpr double solo_time = 8;        // quarter notes to the nearest chord that takes two hands
constexpr float solo_change_cost = 5;  // for a hand playing alone to hand over to the other
constexpr float solo_split_cost = 4;   // or to share a chord with it
constexpr double solo_overlap =
    0.25;                       // quarter notes that keys can stay down for under the hand's next chord
constexpr double run_time = 2;  // quarter notes
constexpr int run_step = 9;     // furthest between two notes of a run
constexpr int run_reach = 24;   // furthest that one hand goes in a run

using split_costs = std::array<float, split_count>;
using split_origins = std::array<char, split_count>;

// ledger lines a key needs on the side of the other stave
float find_inner_cost(int key, bool right) {
  constexpr int steps[] = {0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6};
  const int step = (key / 12 - middle_c / 12) * 7 + steps[key % 12];
  const int ledgers = std::max(0, (right ? 2 - step : step + 2) / 2);
  return ledgers == 0 ? 0 : first_ledger_cost + ledger_cost * (ledgers - 1);
}

int find_chord_end(const vector<hand_note>& notes, int first) {
  int last = first;
  while (last < static_cast<int>(notes.size()) && notes[last].begin - notes[first].begin < chord_spread) {
    ++last;
  }
  return last;
}

// whether the notes up to this one run too far for one hand
bool is_wide_run(const vector<hand_note>& notes, int last) {
  int dir = 0;
  for (int i = last - 1; i >= 0 && notes[last].begin - notes[i].begin < run_time; --i) {
    const int step = notes[i].key - notes[i + 1].key;
    const int step_dir = (step > 0) - (step < 0);
    if (std::abs(step) > run_step || step_dir * dir < 0) {
      return false;
    }
    dir = step_dir == 0 ? dir : step_dir;
    if (std::abs(notes[i].key - notes[last].key) > run_reach) {
      return true;
    }
  }
  return false;
}

// whether each chord belongs to a passage that one hand can play
vector<char> find_solos(const vector<hand_note>& notes, int hand_span) {
  vector<double> begins;
  vector<char> wide;
  std::array<double, key_count> held;
  held.fill(std::numeric_limits<double>::lowest());
  const double now = notes.empty() ? 0 : notes.back().begin;  // keys that are still down may be let go
  for (int first = 0, last = 0; first < static_cast<int>(notes.size()); first = last) {
    const double begin = notes[first].begin;
    last = find_chord_end(notes, first);
    for (int i = first; i < last; ++i) {
      const double end = std::max(std::min(notes[i].end, now), begin + solo_overlap + held_least);
      held[notes[i].key] = std::max(held[notes[i].key], end);
    }
    const auto is_down = [&](double end) { return end > begin + solo_overlap; };
    const int low = std::ranges::find_if(held, is_down) - held.begin();
    const int high = held.rend() - std::find_if(held.rbegin(), held.rend(), is_down) - 1;
    begins.push_back(begin);
    wide.push_back(high - low > hand_span || is_wide_run(notes, last - 1));
  }

  const int count = begins.size();
  vector<char> solos(count, true);
  double nearest = std::numeric_limits<double>::lowest();
  for (int i = 0; i < count; ++i) {
    nearest = wide[i] ? begins[i] : nearest;
    solos[i] = begins[i] - nearest >= solo_time;
  }
  nearest = std::numeric_limits<double>::max();
  for (int i = count - 1; i >= 0; --i) {
    nearest = wide[i] ? begins[i] : nearest;
    solos[i] = solos[i] && nearest - begins[i] >= solo_time;
  }
  return solos;
}

// moves the split any number of keys, given the cost to reach each one from the one under it
void move_split(split_costs& costs, const split_costs& steps, split_origins& from) {
  for (int i = 0; i < split_count; ++i) {
    from[i] = i;
    if (i > 0 && costs[i - 1] + steps[i] < costs[i]) {
      costs[i] = costs[i - 1] + steps[i];
      from[i] = from[i - 1];
    }
  }
  for (int i = split_count - 2; i >= 0; --i) {
    if (costs[i + 1] + steps[i + 1] < costs[i]) {
      costs[i] = costs[i + 1] + steps[i + 1];
      from[i] = from[i + 1];
    }
  }
}

}  // namespace

vector<char> find_hands(const vector<hand_note>& notes, int hand_range) {
  const int hand_span = std::min(usual_span, hand_range) + std::max(0, hand_range - MAX_HAND_RANGE);
  const int note_count = notes.size();
  vector<char> hands(note_count, 0);
  vector<split_origins> from;  // the split before each one, for every chord
  vector<int> chord_begin;
  const vector<char> solos = find_solos(notes, hand_span);

  split_costs best;
  for (int i = 0; i < split_count; ++i) {
    best[i] = start_cost * std::abs(lowest_split + i - middle_c);
  }

  std::array<double, key_count> held;  // end of the last note of each key
  held.fill(std::numeric_limits<double>::lowest());
  std::array<double, key_count> last_struck = held;
  std::array<int, key_count> struck;
  split_costs steps;  // for the split to move between each one and the one under it
  int low = 0;        // of the chord before
  int high = 0;
  for (int first = 0, last = 0; first < note_count; first = last) {
    const double begin = notes[first].begin;
    struck.fill(0);
    last = find_chord_end(notes, first);
    for (int i = first; i < last; ++i) {
      ++struck[notes[i].key];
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
    }
    const bool solo = solos[from.size() - 1];
    const auto is_struck = [](int notes) { return notes > 0; };
    const int new_low = std::ranges::find_if(struck, is_struck) - struck.begin();
    const int new_high = struck.rend() - std::find_if(struck.rbegin(), struck.rend(), is_struck) - 1;
    if (!solo || first == 0) {
      move_split(best, steps, before);
    }
    else {
      // a hand playing alone goes on with the next chord
      constexpr float never = 1e9f;
      const float change = solo_change_cost / (1 + std::max(0.0, pause - 1));
      split_costs left = best;
      split_costs right = best;
      split_origins from_left;
      split_origins from_right;
      for (int i = 0; i < split_count; ++i) {
        const int split = lowest_split + i;
        left[i] = low >= split ? never : left[i];
        right[i] = high < split ? never : right[i];
      }
      move_split(left, steps, from_left);
      move_split(right, steps, from_right);
      for (int i = 0; i < split_count; ++i) {
        const int split = lowest_split + i;
        left[i] += new_low >= split ? change : 0;
        right[i] += new_high < split ? change : 0;
        best[i] = std::min(left[i], right[i]);
        before[i] = left[i] < right[i] ? from_left[i] : from_right[i];
      }
    }
    low = new_low;
    high = new_high;

    // what each split makes of the keys down
    bool counts_held = true;
    const auto is_down = [&](int key) {
      return struck[key] > 0 ||
             (counts_held && (solo ? std::min(held[key], notes.back().begin) > begin + solo_overlap
                                   : held[key] > begin + held_least));
    };
    int lowest = 0;
    int highest = 0;
    const auto is_in_reach = [&] {
      lowest = 0;
      highest = key_count - 1;
      while (!is_down(lowest)) {
        ++lowest;
      }
      while (!is_down(highest)) {
        --highest;
      }
      int reach = lowest + hand_range;
      while (reach >= lowest && (reach >= key_count || !is_down(reach))) {
        --reach;
      }
      int rest_low = reach + 1;
      while (rest_low < highest && !is_down(rest_low)) {
        ++rest_low;
      }
      return highest - rest_low <= hand_range;
    };

    // chords too wide or full for two hands only follow the staves, and keys held out of reach are left out
    constexpr int most_struck = 10;
    bool playable = is_in_reach();
    if (!playable) {
      counts_held = false;
      playable = is_in_reach();
    }
    playable = playable && last - first <= most_struck;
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
      float beyond = 0;
      if (has_left) {
        cost += wide_weight * std::max(0, left_top - lowest - hand_span);
        beyond += playable && left_top - lowest > hand_range ? beyond_cost : 0;
      }
      if (has_right) {
        cost += wide_weight * std::max(0, highest - right_low - hand_span);
        beyond += playable && highest - right_low > hand_range ? beyond_cost : 0;
      }
      if (has_left && has_right) {
        cost +=
            solo ? solo_split_cost * (last - first) : -gap_weight * std::min(gap_most, right_low - left_top);
      }
      const int changed = std::count_if(notes.begin() + first, notes.begin() + last, [&](const hand_note& n) {
        return n.hand >= 0 && n.hand != (n.key < split);
      });
      best[i] += cost * weight + beyond + known_cost * changed / (last - first);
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
