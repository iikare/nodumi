#include "meter.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>

#include "data.h"

namespace {
constexpr int parts = 4;        // of a beat
constexpr double early = 0.13;  // beats that a note can come ahead of its beat
constexpr int none = std::numeric_limits<int>::max();

// what is struck in each beat
struct beat_info {
  int low = none;      // lowest key on the beat itself
  double longest = 0;  // and its longest note
  int count = 0;
  std::array<double, TONIC_COUNT> pitches = {};
  std::array<unsigned int, 2> rhythm = {0, 0};  // of low and high notes
};

// how much each property of a beat speaks for it being the first of a bar, or the third of four
struct beat_weights {
  double bias;
  double depth;
  double harmony;
  double rest;
  double length;
};
constexpr beat_weights first_weights = {1.34, 0.3, 0.26, -0.11, 0.24};
constexpr beat_weights middle_weights = {0.68, 0.04, -0.15, 0.06, -0.2};
constexpr double same_weight = 0.26;
constexpr double same_depth_weight = 0.25;

constexpr double inside_cost = 3;   // starting inside a bar
constexpr double entry_gain = 4;    // unless the bass enters on the next one
constexpr double three_cost = 0.8;  // starting in three
constexpr double new_cost = 1.5;    // or in another meter than before a silence
constexpr double meter_cost = 5;    // changing the meter
constexpr double cut_cost = 9;      // cutting a bar short
constexpr double silence_cost = 1;  // either after a silence
constexpr double turn_cost = 2;     // falling out of line with a bar found before
constexpr int silence = 3;          // beats without a note

vector<beat_info> find_beat_info(const vector<beat_note>& notes, int count) {
  vector<int> keys;
  for (const beat_note& n : notes) {
    keys.push_back(n.key);
  }
  std::ranges::nth_element(keys, keys.begin() + keys.size() / 2);
  const int middle = keys[keys.size() / 2];

  constexpr double longest = 4;
  constexpr double longest_pitch = 2;
  vector<beat_info> info(count);
  for (const beat_note& n : notes) {
    const int beat = std::clamp(static_cast<int>(std::floor(n.begin + early)), 0, count - 1);
    const double after = n.begin - beat;
    beat_info& b = info[beat];
    if (after < early) {
      b.low = std::min(b.low, n.key);
      b.longest = std::max(b.longest, std::min(n.length, longest));
    }
    ++b.count;
    b.pitches[n.key % TONIC_COUNT] += std::sqrt(std::min(n.length, longest_pitch));
    b.rhythm[n.key >= middle] |= 1u << std::clamp(static_cast<int>(std::lround(after * parts)), 0, parts - 1);
  }
  return info;
}

double find_harmony_change(const vector<beat_info>& info, int beat) {
  // between the two beats before and the two from there on
  constexpr int reach = 2;
  double both = 0;
  double before = 0;
  double after = 0;
  for (int pitch = 0; pitch < TONIC_COUNT; ++pitch) {
    double a = 0;
    double b = 0;
    for (int i = 0; i < reach; ++i) {
      a += beat - 1 - i >= 0 ? info[beat - 1 - i].pitches[pitch] : 0;
      b += beat + i < static_cast<int>(info.size()) ? info[beat + i].pitches[pitch] : 0;
    }
    both += a * b;
    before += a * a;
    after += b * b;
  }
  return before > 0 && after > 0 ? 1 - both / std::sqrt(before * after) : 0;
}

double find_depth(const vector<beat_info>& info, int beat) {
  // how far the lowest note is under those of the beats around it, in octaves
  constexpr int reach = 4;
  constexpr double most = 1.5;
  if (info[beat].low == none) {
    return -0.5;
  }
  double sum = 0;
  int count = 0;
  for (int i = std::max(0, beat - reach); i <= std::min<int>(info.size() - 1, beat + reach); ++i) {
    if (info[i].low != none) {
      sum += info[i].low;
      ++count;
    }
  }
  return std::clamp((sum / count - info[beat].low) / TONIC_COUNT, -most, most);
}

// the beat that the bass enters on after an upbeat, or -1
int find_entry(const vector<beat_info>& info, int first) {
  constexpr int longest = 3;
  constexpr int least_drop = 9;  // semitones
  int low = info[first].low;
  for (int beat = first + 1; beat < static_cast<int>(info.size()) && beat <= first + longest; ++beat) {
    if (low != none && info[beat].low != none && info[beat].low <= low - least_drop) {
      return beat;
    }
    low = std::min(low, info[beat].low);
  }
  return -1;
}

double find_likeness(const vector<beat_info>& info, int beat, int other) {
  // of the rhythm and bass of two beats
  if (other >= static_cast<int>(info.size())) {
    return 0.5;
  }
  const beat_info& a = info[beat];
  const beat_info& b = info[other];
  double like = 0;
  for (int hand = 0; hand < 2; ++hand) {
    const int all = std::popcount(a.rhythm[hand] | b.rhythm[hand]);
    like += all > 0 ? std::popcount(a.rhythm[hand] & b.rhythm[hand]) / (2.0 * all) : 0.25;
  }
  const bool same_bass = a.low != none && b.low != none && std::abs(a.low - b.low) <= 2;
  return like + (same_bass ? 0.3 : 0);
}
}  // namespace

vector<bar> find_bars(const vector<beat_note>& notes, const bar_start& start, const bar& before,
                      double* lead) {
  if (notes.empty()) {
    return {};
  }
  double last = 0;
  for (const beat_note& n : notes) {
    last = std::max(last, n.begin);
  }
  const int count = static_cast<int>(std::floor(last + early)) + 1;
  const vector<beat_info> info = find_beat_info(notes, count);

  // the best way to reach each place in a bar of three or four at each beat
  constexpr std::array<int, 2> meters = {3, 4};
  constexpr int places = 4;
  constexpr int states = 2 * places;
  vector<std::array<int, states>> came(count);
  std::array<double, states> best;
  best.fill(-none);
  int first = 0;
  while (info[first].count == 0) {
    ++first;
  }
  const int entry = find_entry(info, first);
  vector<double> depths(count);
  for (int beat = 0; beat < count; ++beat) {
    depths[beat] = find_depth(info, beat);
  }
  int silent = 0;
  for (int beat = 0; beat < count; ++beat) {
    const beat_info& b = info[beat];
    const double depth = depths[beat];
    const double harmony = find_harmony_change(info, beat);
    const double rest = std::clamp((beat > 0 ? info[beat - 1].count : 0) - b.count, -3, 3) / 3.0;
    const auto weigh = [&](const beat_weights& w) {
      return w.bias + w.depth * depth + w.harmony * harmony + w.rest * rest + w.length * b.longest / 4;
    };
    const double first_score = weigh(first_weights);
    const double middle_score = weigh(middle_weights);
    const bool restarts = silent >= silence && b.count > 0;

    std::array<double, states> next;
    next.fill(-none);
    for (int m = 0; m < 2; ++m) {
      const int other = beat + meters[m];
      const double same_depth = other < count ? std::max(0.0, 1 - 2 * std::abs(depth - depths[other])) : 0.5;
      const double same = same_weight * find_likeness(info, beat, other) + same_depth_weight * same_depth;
      for (int place = 0; place < meters[m]; ++place) {
        const int s = m * places + place;
        const double score = same + (place == 0                     ? first_score
                                     : meters[m] == 4 && place == 2 ? middle_score
                                                                    : 0);
        const auto try_from = [&](int from, double cost) {
          if (best[from] - cost + score > next[s]) {
            next[s] = best[from] - cost + score;
            came[beat][s] = from;
          }
        };
        if (beat == 0) {
          double cost = 0;
          if (start.goes_on) {
            cost = (place == 0 ? 0 : cut_cost) + (meters[m] == start.meter ? 0 : meter_cost);
          }
          else {
            cost = (place + first) % meters[m] == 0 ? 0 : inside_cost;
            cost -= entry >= 0 && (place + entry) % meters[m] == 0 ? entry_gain : 0;
            cost += start.meter > 0  ? (meters[m] == start.meter ? 0 : new_cost)
                    : meters[m] == 3 ? three_cost
                                     : 0;
          }
          next[s] = score - cost;
          came[beat][s] = -1;
          continue;
        }
        if (place > 0) {
          try_from(s - 1, 0);
          continue;
        }
        for (int from = 0; from < states; ++from) {
          const int from_meter = from / places;
          if (from % places >= meters[from_meter]) {
            continue;
          }
          const bool whole = from % places == meters[from_meter] - 1;
          const double cost = (whole ? 0 : cut_cost) + (from_meter == m ? 0 : meter_cost);
          try_from(from, restarts ? std::min(cost, silence_cost) : cost);
        }
      }
    }
    best = next;
    silent = b.count > 0 ? 0 : silent + 1;
  }

  for (int m = 0; m < 2; ++m) {
    if (meters[m] == before.beats) {
      const int place = (count - 1 - before.begin) % meters[m];
      best[m * places + (place + meters[m]) % meters[m]] += turn_cost;
    }
  }
  int s = std::ranges::max_element(best) - best.begin();
  if (lead != nullptr) {
    *lead = none;
    for (int other = 0; other < states; ++other) {
      if (other != s && other % places < meters[other / places]) {
        *lead = std::min(*lead, best[s] - best[other]);
      }
    }
  }
  vector<int> found(count);
  for (int beat = count - 1; beat >= 0; --beat) {
    found[beat] = s;
    s = came[beat][s];
  }

  vector<bar> bars = {{-(found[0] % places), meters[found[0] / places], 0}};
  for (int beat = 1; beat < count; ++beat) {
    if (found[beat] % places != 0) {
      continue;
    }
    bar& b = bars.back();
    const int whole = b.beats;
    b.beats = beat - b.begin;
    const bool ends_silent =
        beat >= silence && info[beat - 1].count + info[beat - 2].count + info[beat - 3].count == 0;
    b.missing = ends_silent ? whole - b.beats : 0;
    bars.push_back({beat, meters[found[beat] / places], 0});
  }
  return bars;
}

bool are_in_two(const vector<beat_note>& notes, const vector<bar>& bars, bool before) {
  constexpr double most_count = 3;  // notes of a chord
  constexpr double most_change = 2;
  constexpr double most_lead = 10;
  constexpr double clear_lead = 4;
  constexpr std::array<double, 3> places = {1, 1.5, 2};  // beats, with the second half between them
  bool in_two = before;
  double lead = 0;
  unsigned int next = 0;
  for (unsigned int i = 0; i + 1 < bars.size(); ++i) {
    std::array<int, 3> count = {0, 0, 0};
    const double end = bars[i].begin + bars[i].beats - early;
    for (; next < notes.size() && notes[next].begin < end; ++next) {
      for (unsigned int place = 0; place < places.size(); ++place) {
        count[place] += std::abs(notes[next].begin - bars[i].begin - places[place]) < early ? 1 : 0;
      }
    }
    if (bars[i].beats != 3) {
      continue;
    }
    const auto weigh = [&](int place) { return std::min<double>(count[place], most_count); };
    const double change = weigh(1) - (weigh(0) + weigh(2)) / 2;
    lead = std::clamp(lead + std::clamp(change, -most_change, most_change), -most_lead, most_lead);
    in_two = std::abs(lead) >= clear_lead ? lead > 0 : in_two;
  }
  return in_two;
}

int find_bar_beats(const vector<bar>& bars, int begin) {
  // a single beat joins the bar after it
  constexpr int shortest = 2;
  for (const bar& b : bars) {
    if (b.begin + b.beats - begin >= shortest || (begin == 0 && b.begin < 0)) {
      return b.begin + b.beats - begin;
    }
  }
  const int beats = bars.back().beats;
  const int end = bars.back().begin + beats;
  const int left = begin < end ? end - begin : beats - (begin - end) % beats;
  return left >= shortest ? left : left + beats;
}
