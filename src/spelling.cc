#include "spelling.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <numeric>
#include <tuple>

#include "define.h"

namespace {

// pitch names count fifths from c, with sharps upwards and flats downwards
constexpr int fifths_per_step[TONIC_COUNT] = {0, -5, 2,  -3, 4,  -1,
                                              6, 1,  -4, 3,  -2, 5};  // by semitones over a tonic
constexpr int letter_of_fifth[7] = {0, 4, 1, 5, 2, 6, 3};             // c g d a e b f
constexpr int letter_semitones[7] = {0, 2, 4, 5, 7, 9, 11};

constexpr int min_fifth = -15;  // f double flat
constexpr int max_fifth = 19;   // b double sharp

int wrap(int value, int size) { return (value % size + size) % size; }

int find_letter(int fifth) { return letter_of_fifth[wrap(fifth, 7)]; }

// how many semitones a name is raised
int find_alteration(int fifth) { return (fifth + 1 - wrap(fifth + 1, 7)) / 7; }

int find_accidental(int alteration) {
  switch (alteration) {
    case -2:
      return ACC_DFLAT;
    case -1:
      return ACC_FLAT;
    case 1:
      return ACC_SHARP;
    case 2:
      return ACC_DSHARP;
    default:
      return ACC_NONE;
  }
}

int find_sheet_y(int key, int fifth) {
  const int natural = key - find_alteration(fifth);
  const int octave = (natural - wrap(natural, TONIC_COUNT)) / TONIC_COUNT - 1;
  return (octave - 4) * 7 + find_letter(fifth);
}

// the name of a pitch class closest to a point on the line of fifths
int find_nearest_fifth(int pitch_class, double center) {
  const int base = wrap(7 * pitch_class, TONIC_COUNT);
  return base + TONIC_COUNT * static_cast<int>(std::lround((center - base) / TONIC_COUNT));
}

void set_name(note& n, int fifth) {
  n.sheetY = std::clamp(find_sheet_y(n.y, fifth), MIN_STAVE_IDX, MAX_STAVE_IDX);
  n.accType = find_accidental(find_alteration(fifth));
}

}  // namespace

int find_key_accidental(const keySig& key, int sheet_y) {
  // the fifth of each letter without an accidental
  constexpr int letter_fifths[7] = {0, 2, 4, -1, 1, 3, 5};
  const int fifth = letter_fifths[wrap(sheet_y, 7)];
  const int count = key.getAcc();
  if (count > 0) {
    return fifth + 1 < count ? ACC_SHARP : ACC_NONE;
  }
  return 5 - fifth < -count ? ACC_FLAT : ACC_NONE;
}

void spell_notes(vector<note>& notes, int first_note, const deque<measureController>& measures) {
  // every pitch heard around a note counts as a possible tonic, and each votes for the name the note has in
  // its key
  constexpr int before = 12;
  constexpr int after = 36;
  constexpr float major_weight = 5;
  constexpr float minor_weight = 8;
  constexpr double center_offset =
      2.5;  // from the tonic of a major key to the middle of the names used in it
  constexpr double chord_time = 0.035 * UNIT_TPS;

  const int first = std::min(first_note, before);
  vector<int> order(std::max(0, static_cast<int>(notes.size()) - first_note + first));
  std::iota(order.begin(), order.end(), first_note - first);
  std::ranges::sort(order, [&](int a, int b) {
    return std::tie(notes[a].x, notes[a].y, a) < std::tie(notes[b].x, notes[b].y, b);
  });

  const int count = order.size();
  std::array<int, TONIC_COUNT> heard = {};
  int from = 0;
  int to = 0;
  vector<int> fifths(count);

  for (int k = first; k < count; ++k) {
    note& n = notes[order[k]];
    for (; to < std::min(count, k + after); ++to) {
      ++heard[notes[order[to]].y % TONIC_COUNT];
    }
    for (; from < k - before; ++from) {
      --heard[notes[order[from]].y % TONIC_COUNT];
    }

    const bool has_measure = n.measure >= 0 && n.measure < static_cast<int>(measures.size());
    const int key = has_measure ? measures[n.measure].currentKey.getAcc() : 0;
    const double center = key + center_offset;
    const int major_tonic = wrap(7 * key, TONIC_COUNT);
    const int minor_tonic = wrap(major_tonic + 9, TONIC_COUNT);
    const int pitch_class = n.y % TONIC_COUNT;

    std::array<float, max_fifth - min_fifth + 1> votes = {};
    for (int tonic = 0; tonic < TONIC_COUNT; ++tonic) {
      const float weight = heard[tonic] + (tonic == major_tonic ? major_weight : 0) +
                           (tonic == minor_tonic ? minor_weight : 0);
      const int fifth =
          find_nearest_fifth(tonic, center) + fifths_per_step[wrap(pitch_class - tonic, TONIC_COUNT)];
      if (weight > 0 && fifth >= min_fifth && fifth <= max_fifth) {
        votes[fifth - min_fifth] += weight;
      }
    }
    int best = find_nearest_fifth(pitch_class, center);
    for (int fifth = min_fifth; fifth <= max_fifth; ++fifth) {
      const float lead = votes[fifth - min_fifth] - votes[best - min_fifth];
      if (lead > 0 || (lead == 0 && std::abs(fifth - center) < std::abs(best - center))) {
        best = fifth;
      }
    }
    fifths[k] = best;
  }

  // two pitches struck together on one line are named a step apart when neither needs a double accidental for
  // it
  const auto is_simple = [](int fifth) { return std::abs(find_alteration(fifth)) <= 1; };
  for (int begin = first; begin < count;) {
    int end = begin + 1;
    while (end < count && notes[order[end]].x - notes[order[begin]].x <= chord_time) {
      ++end;
    }
    for (int i = begin; i < end; ++i) {
      for (int j = begin; j < end; ++j) {
        const int low = notes[order[i]].y;
        const int high = notes[order[j]].y;
        if (high != low + 1 || find_sheet_y(low, fifths[i]) != find_sheet_y(high, fifths[j])) {
          continue;
        }
        const auto is_free = [&](int key, int fifth) {
          return is_simple(fifth) &&
                 std::none_of(order.begin() + begin, order.begin() + end, [&](const int& o) {
                   const int m = &o - order.data();
                   return notes[o].y != key &&
                          find_sheet_y(notes[o].y, fifths[m]) == find_sheet_y(key, fifth);
                 });
        };
        if (is_free(high, fifths[j] - TONIC_COUNT)) {
          fifths[j] -= TONIC_COUNT;
        }
        else if (is_free(low, fifths[i] + TONIC_COUNT)) {
          fifths[i] += TONIC_COUNT;
        }
      }
    }
    begin = end;
  }

  for (int k = first; k < count; ++k) {
    set_name(notes[order[k]], fifths[k]);
  }
}
