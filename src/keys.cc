#include "keys.h"

#include <algorithm>
#include <cmath>

#include "enum.h"

namespace {
// log of how often each pitch is heard in a major key or its relative minor, by semitones over the tonic
constexpr std::array<double, TONIC_COUNT> pitch_weights = {-1.78, -4.88, -2.04, -4.83, -1.88, -2.24,
                                                           -4.1,  -1.86, -4.21, -2.07, -4.78, -2.24};

constexpr double start_cost = 2;
constexpr double live_start_cost = 0.5;

double find_presence(int count) {
  // a pitch struck over and over says little more than one struck twice
  return std::sqrt(std::min(count, 2));
}

key_scores score_keys(const pitch_counts& counts) {
  key_scores scores = {};
  for (int i = 0; i < key_count; ++i) {
    const int tonic = 7 * (i + least_sharps + TONIC_COUNT) % TONIC_COUNT;
    for (int step = 0; step < TONIC_COUNT; ++step) {
      scores[i] += pitch_weights[step] * find_presence(counts[(tonic + step) % TONIC_COUNT]);
    }
  }
  return scores;
}

int find_best(const key_scores& scores, int near) {
  // six sharps and six flats sound the same, so the one like the key before is taken
  int best = near;
  for (int i = 0; i < key_count; ++i) {
    const bool like = i + least_sharps == most_sharps ? near + least_sharps >= 0 : near + least_sharps < 0;
    if (scores[i] > scores[best] || (scores[i] == scores[best] && best != near && like)) {
      best = i;
    }
  }
  return best;
}

key_scores find_start(double cost) {
  // each sharp or flat of the first key has to pay off
  key_scores scores = {};
  for (int i = 0; i < key_count; ++i) {
    scores[i] = -cost * std::abs(i + least_sharps);
  }
  return scores;
}

int find_type(int index) {
  constexpr std::array<int, key_count> types = {
      KEYSIG_GFLAT, KEYSIG_DFLAT, KEYSIG_AFLAT, KEYSIG_EFLAT, KEYSIG_BFLAT, KEYSIG_F,     KEYSIG_C,
      KEYSIG_G,     KEYSIG_D,     KEYSIG_A,     KEYSIG_E,     KEYSIG_B,     KEYSIG_FSHARP};
  return types[index];
}
}  // namespace

void key_tracker::start() {
  *this = {};
  leads = find_start(live_start_cost);
}

void key_tracker::add_measure(const pitch_counts& counts) {
  constexpr double first_lead = 3;
  constexpr double change_lead = 12;
  constexpr double least_heard = 6;
  const key_scores scores = score_keys(counts);
  const key_scores least = is_found ? key_scores{} : find_start(live_start_cost);
  for (int i = 0; i < key_count; ++i) {
    leads[i] = std::max(least[i], leads[i] + scores[i] - scores[current]);
  }
  for (int count : counts) {
    heard += find_presence(count);
  }
  const int best = find_best(leads, current);
  if (heard >= least_heard && leads[best] >= (is_found ? change_lead : first_lead)) {
    current = best;
    leads = {};
    is_found = true;
  }
}

int key_tracker::find_key() const { return find_type(current); }

vector<int> find_keys(const vector<pitch_counts>& measures) {
  // the best path through the keys, where each change costs as much as it should save
  constexpr double change_cost = 25;
  if (measures.empty()) {
    return {};
  }
  const int count = measures.size();
  vector<std::array<int, key_count>> came(count);
  key_scores best = find_start(start_cost);
  for (int m = 0; m < count; ++m) {
    const key_scores scores = score_keys(measures[m]);
    for (int i = 0; i < key_count; ++i) {
      came[m][i] = i;
    }
    const int top = find_best(best, -least_sharps);
    const double changed = best[top] - change_cost;
    for (int i = 0; i < key_count; ++i) {
      if (m > 0 && changed > best[i]) {
        best[i] = changed;
        came[m][i] = top;
      }
      best[i] += scores[i];
    }
  }

  vector<int> keys(count);
  int key = find_best(best, -least_sharps);
  for (int m = count - 1; m >= 0; --m) {
    keys[m] = find_type(key);
    key = came[m][key];
  }
  return keys;
}
