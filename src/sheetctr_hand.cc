#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>

#include "define.h"
#include "enum.h"
#include "hands.h"
#include "sheetctr.h"

void sheetController::find_tracks(const midi& stream) {
  // two tracks are two hands when few of their chords are too wide for one
  constexpr double widest = 17;  // semitones
  constexpr double most_wide = 0.1;
  struct chord {
    double begin = std::numeric_limits<double>::lowest();
    int low = 0;
    int high = 0;
  };
  two_tracks = stream.getTrackCount() == 2 && std::ranges::none_of(stream.notes, &note::is_drum);
  two_hands = two_tracks;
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

  // a low part under clearly higher treble notes, with nothing close above it at the time or near it a
  // sixteenth either side, goes down to the bass stave when nothing there reaches within a third of it, a
  // chord's low notes all together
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
      // a chord with many ledger lines goes there even when the hands are far apart
      int ledgers = 0;
      for (const sheetNote* n : chord[hand].notes) {
        ledgers += find_reach(n) > 0 ? find_ledgers(n, n->stave) : 0;
      }
      const int count = chord[hand].notes.size();
      const bool is_dense = count >= 3 && ledgers > stray_ledgers * count;
      chord[hand].most = 2 * (strays && !is_dense && is_far(ch, hand) ? far_stray_ledgers : stray_ledgers);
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
    bool follows = false;  // goes along with the beat before or after it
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
      b.follows = away && (b.deep || b.nearer == b.total);
      b.moves = b.moves || b.follows;
      away = b.moves;
    }
    for (int i = count - 2; i >= 0; --i) {
      const bool first = i == 0 || beats[i - 1].moves;
      beat_run& b = beats[i];
      if (beats[i + 1].moves && (b.deep || (first && b.nearer == b.total))) {
        b.follows = true;
        b.moves = true;
      }
    }

    for (const beat_run& b : beats) {
      if (!b.moves) {
        continue;
      }
      for (unsigned int i = b.first; i < b.last; ++i) {
        auto& notes = chords[i].notes;
        const int low = stream.notes[notes.front()->oriNote].sheetY;
        const int high = stream.notes[notes.back()->oriNote].sheetY;
        const int other = find_other_stave(notes.front()->stave);
        const int count = notes.size();
        const bool splits = high - low > wide;
        for (sheetNote* n : notes) {
          const bool nearer = find_ledgers(n, other) <= find_ledgers(n, n->stave);
          const bool goes =
              splits ? find_reach(n) >= (b.follows ? 2 * stray_ledgers : chords[i].most)
                     : 2 * chords[i].stray > count || ((b.follows || 2 * b.stray > b.total) && nearer);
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
