#include "spelling.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <numeric>
#include <tuple>

#include "define.h"

namespace {

// pitch names count fifths from c, with sharps upwards and flats downwards
constexpr int fifths_per_step[TONIC_COUNT] = {0, -5, 2,  -3, 4,  -1,
                                              6, 1,  -4, 3,  -2, 5};  // by semitones over a tonic
constexpr int letter_of_fifth[7] = {0, 4, 1, 5, 2, 6, 3};             // c g d a e b f

constexpr int pitch_count = 128;
constexpr int min_fifth = -15;  // f double flat
constexpr int max_fifth = 19;   // b double sharp

constexpr double chord_time = 0.035 * UNIT_TPS;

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

int find_key(const note& n, const deque<measureController>& measures) {
  const bool has_measure = n.measure >= 0 && n.measure < static_cast<int>(measures.size());
  return has_measure ? measures[n.measure].currentKey.getAcc() : 0;
}

void set_name(note& n, int fifth) {
  n.sheetY = std::clamp(find_sheet_y(n.y, fifth), MIN_STAVE_IDX, MAX_STAVE_IDX);
  n.accType = find_accidental(find_alteration(fifth));
}

// chromatic scales on the way up are written with raised notes, though never with double accidentals
void spell_runs(const vector<note>& notes, const vector<int>& order, int first,
                const deque<measureController>& measures, vector<int>& fifths) {
  constexpr int run_least = 5;  // notes
  struct line {
    int last_begin = 0;  // of the last chord in run_notes
    int begin = 0;
    double x = 0;
    vector<int> run_notes;
  };
  const int count = order.size();
  vector<line> lines;
  vector<int> before(count, -1);  // note of the run a semitone lower
  vector<int> length(count, 1);
  for (int k = 0; k < count; ++k) {
    const note& n = notes[order[k]];
    if (n.track >= static_cast<int>(lines.size())) {
      lines.resize(n.track + 1);
    }
    line& l = lines[n.track];
    if (l.run_notes.empty() || n.x - l.x > chord_time) {
      l.last_begin = l.begin;
      l.begin = l.run_notes.size();
      l.x = n.x;
    }
    for (int i = l.last_begin; i < l.begin; ++i) {
      const int other = l.run_notes[i];
      if (notes[order[other]].y + 1 == n.y) {
        before[k] = other;
        length[k] = length[other] + 1;
      }
    }
    l.run_notes.push_back(k);
  }

  const auto spell = [&](int k) {
    const note& n = notes[order[k]];
    const int key = find_key(n, measures);
    const int lowest = key - 1;  // name in the key
    const int raise = wrap(7 * n.y - lowest, TONIC_COUNT);
    const int fifth = lowest + raise;
    // a flat key takes its seventh lowered rather than its sixth raised to a sharp
    const int alteration = find_alteration(fifth);
    const bool lowered = std::abs(alteration) > 1 || (key < 0 && raise == TONIC_COUNT - 1 && alteration > 0);
    fifths[k] = lowered ? fifth - TONIC_COUNT : fifth;
  };
  for (int k = count - 1; k >= first; --k) {
    if (length[k] >= run_least) {
      for (int i = k; i >= first && length[i] > 0; i = before[i]) {
        spell(i);
        length[i] = 0;
        if (before[i] < 0) {
          break;
        }
      }
    }
  }
}

// how much more votes a name has than those of the same key next to it
struct rival_names {
  float flatter;
  float sharper;
};

// perfect fourths and fifths struck together are named as such
void spell_fifths(const vector<note>& notes, const vector<int>& order, int first,
                  const vector<rival_names>& rivals, vector<int>& fifths) {
  const int count = order.size();
  const auto is_simple = [](int fifth) { return std::abs(find_alteration(fifth)) <= 1; };
  for (int k = first; k < count; ++k) {
    const note& high = notes[order[k]];
    for (int i = k - 1; i >= first && high.x - notes[order[i]].x <= chord_time; --i) {
      const int interval = wrap(high.y - notes[order[i]].y, TONIC_COUNT);
      const int apart = fifths[k] - fifths[i];
      if ((interval != 5 && interval != 7) || std::abs(apart) <= 1) {
        continue;
      }
      // the name with less to say for it changes
      const int step = apart > 0 ? -TONIC_COUNT : TONIC_COUNT;
      const float lead = step < 0 ? rivals[k].flatter : rivals[k].sharper;
      const float other_lead = step < 0 ? rivals[i].sharper : rivals[i].flatter;
      const bool changes = is_simple(fifths[k] + step);
      const bool other_changes = is_simple(fifths[i] - step);
      if (changes && (lead <= other_lead || !other_changes)) {
        fifths[k] += step;
      }
      else if (other_changes) {
        fifths[i] -= step;
      }
    }
  }
}

// notes octaves apart struck together share a name
void spell_octaves(const vector<note>& notes, const vector<int>& order, int first,
                   const vector<int>& by_harmony, vector<int>& fifths) {
  const int count = order.size();
  for (int k = first; k < count; ++k) {
    const note& n = notes[order[k]];
    for (int i = k - 1; i >= first && n.x - notes[order[i]].x <= chord_time; --i) {
      if ((n.y - notes[order[i]].y) % TONIC_COUNT == 0 && fifths[i] != fifths[k]) {
        fifths[i] = by_harmony[i];
        fifths[k] = by_harmony[i];
      }
    }
  }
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

  const int first = std::min(first_note, before);
  vector<int> order(std::max(0, static_cast<int>(notes.size()) - first_note + first));
  std::iota(order.begin(), order.end(), first_note - first);
  std::ranges::sort(order, [&](int a, int b) {
    return std::tie(notes[a].x, notes[a].y, a) < std::tie(notes[b].x, notes[b].y, b);
  });
  std::erase_if(order, [&](int idx) { return notes[idx].is_drum; });

  const int count = order.size();
  std::array<int, TONIC_COUNT> heard = {};
  int from = 0;
  int to = 0;
  vector<int> fifths(count);
  vector<rival_names> rivals(count);
  constexpr float change_lead = 4;  // for a key to change its name within a measure
  std::array<int, pitch_count> last_measure;
  std::array<int, pitch_count> last_fifth = {};
  last_measure.fill(-1);
  int last_key = std::numeric_limits<int>::max();
  std::array<int, TONIC_COUNT> nearest = {};  // name of each pitch class in the key

  for (int k = first; k < count; ++k) {
    note& n = notes[order[k]];
    for (; to < std::min(count, k + after); ++to) {
      ++heard[notes[order[to]].y % TONIC_COUNT];
    }
    for (; from < k - before; ++from) {
      --heard[notes[order[from]].y % TONIC_COUNT];
    }

    const int key = find_key(n, measures);
    const double center = key + center_offset;
    if (key != last_key) {
      last_key = key;
      for (int i = 0; i < TONIC_COUNT; ++i) {
        nearest[i] = find_nearest_fifth(i, center);
      }
    }
    const int major_tonic = wrap(7 * key, TONIC_COUNT);
    const int minor_tonic = wrap(major_tonic + 9, TONIC_COUNT);
    const int pitch_class = n.y % TONIC_COUNT;

    std::array<float, max_fifth - min_fifth + 1> votes = {};
    for (int tonic = 0; tonic < TONIC_COUNT; ++tonic) {
      const float weight = heard[tonic] + (tonic == major_tonic ? major_weight : 0) +
                           (tonic == minor_tonic ? minor_weight : 0);
      const int fifth = nearest[tonic] + fifths_per_step[wrap(pitch_class - tonic, TONIC_COUNT)];
      if (weight > 0 && fifth >= min_fifth && fifth <= max_fifth) {
        votes[fifth - min_fifth] += weight;
      }
    }
    int best = nearest[pitch_class];
    for (int fifth = min_fifth; fifth <= max_fifth; ++fifth) {
      const float lead = votes[fifth - min_fifth] - votes[best - min_fifth];
      if (lead > 0 || (lead == 0 && std::abs(fifth - center) < std::abs(best - center))) {
        best = fifth;
      }
    }
    const auto find_lead = [&](int fifth) {
      return fifth >= min_fifth && fifth <= max_fifth ? votes[best - min_fifth] - votes[fifth - min_fifth]
                                                      : std::numeric_limits<float>::max();
    };
    const int pitch = std::clamp(n.y, 0, pitch_count - 1);
    if (last_measure[pitch] == n.measure && std::abs(find_alteration(last_fifth[pitch])) <= 1 &&
        find_lead(last_fifth[pitch]) < change_lead) {
      best = last_fifth[pitch];
    }
    last_measure[pitch] = n.measure;
    last_fifth[pitch] = best;
    fifths[k] = best;
    rivals[k] = {find_lead(best - TONIC_COUNT), find_lead(best + TONIC_COUNT)};
  }
  spell_fifths(notes, order, first, rivals, fifths);

  const vector<int> by_harmony = fifths;
  spell_runs(notes, order, first, measures, fifths);
  spell_octaves(notes, order, first, by_harmony, fifths);

  // two pitches struck together on one line are named a step apart when neither needs a double accidental for
  // it
  constexpr int no_name = max_fifth + 1;
  std::array<int, pitch_count> names;
  names.fill(no_name);
  const auto is_simple = [](int fifth) { return std::abs(find_alteration(fifth)) <= 1; };
  for (int begin = first; begin < count;) {
    int end = begin + 1;
    while (end < count && notes[order[end]].x - notes[order[begin]].x <= chord_time) {
      ++end;
    }
    // notes of one pitch share a name
    vector<int> pitches;
    for (int i = begin; i < end; ++i) {
      const int pitch = notes[order[i]].y;
      if (names[pitch] == no_name) {
        names[pitch] = fifths[i];
        pitches.push_back(pitch);
      }
    }
    for (const int low : pitches) {
      const int high = low + 1;
      if (high >= pitch_count || names[high] == no_name ||
          find_sheet_y(low, names[low]) != find_sheet_y(high, names[high])) {
        continue;
      }
      const auto is_free = [&](int pitch, int fifth) {
        return is_simple(fifth) && std::ranges::none_of(pitches, [&](int other) {
                 return other != pitch && find_sheet_y(other, names[other]) == find_sheet_y(pitch, fifth);
               });
      };
      if (is_free(high, names[high] - TONIC_COUNT)) {
        names[high] -= TONIC_COUNT;
      }
      else if (is_free(low, names[low] + TONIC_COUNT)) {
        names[low] += TONIC_COUNT;
      }
    }
    for (int i = begin; i < end; ++i) {
      fifths[i] = names[notes[order[i]].y];
    }
    for (const int pitch : pitches) {
      names[pitch] = no_name;
    }
    begin = end;
  }

  for (int k = first; k < count; ++k) {
    set_name(notes[order[k]], fifths[k]);
  }
}
