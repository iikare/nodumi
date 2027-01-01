#include "sheetcomp.h"

#include <algorithm>
#include <array>
#include <climits>
#include <cstdlib>
#include <limits>

#include "define.h"
#include "note.h"
#include "sheetctr.h"
#include "voice.h"

using std::max;
using std::min;

namespace {

int find_stem_dir(int lo, int hi, int stave) {
  // the note furthest from the middle line decides, ties point down
  const int mid = stave == STAVE_TREBLE ? 6 : -6;
  return hi - mid >= mid - lo ? FLAG_DOWN : FLAG_UP;
}

// splits a silence into rests that each start on a multiple of their own length
template <typename F>
void split_rest(int begin, int end, int dotted_beat, F&& emit) {
  int pos = begin;
  while (pos < end) {
    const int remain = end - pos;

    // a whole beat of silence in compound time takes one dotted rest
    if (dotted_beat > 0 && pos % dotted_beat == 0 && remain >= dotted_beat) {
      emit(pos, find_exact_type(dotted_beat));
      pos += dotted_beat;
      continue;
    }

    const int room = dotted_beat > 0 ? min(remain, dotted_beat - pos % dotted_beat) : remain;
    int value = note_units[NOTE_WHOLE];
    while (value > unit_64th && (value > room || pos % value != 0)) {
      value /= 2;
    }
    if (value > room) {
      break;
    }
    emit(pos, find_exact_type(value));
    pos += value;
  }
}

}  // namespace

int sheetMeasure::find_beat(const timeSig& ts) {
  // dotted in compound meter
  const int unit = std::clamp(64 / std::max(1, ts.getBottom()), 1, 64);
  const bool compound = ts.getTop() % 3 == 0 && ts.getTop() > 3 && unit < 64;
  return unit * (compound ? 3 : 1) * unit_64th;
}

void sheetMeasure::buildChordMap(deque<sheetNote>& vecNote) {
  const midi& stream = ctr.getStream();

  // grace notes take no time, so they stay out of the chords
  vector<sheetNote*> order;
  order.reserve(vecNote.size());
  graces.clear();
  for (auto& n : vecNote) {
    (n.grace_of < 0 ? order : graces).push_back(&n);
  }
  std::stable_sort(graces.begin(), graces.end(),
                   [](const sheetNote* a, const sheetNote* b) { return a->displayBegin < b->displayBegin; });

  // chords in time order, notes low to high within each chord
  std::sort(order.begin(), order.end(), [&](const sheetNote* a, const sheetNote* b) {
    if (a->displayBegin != b->displayBegin) {
      return a->displayBegin < b->displayBegin;
    }
    const note& na = stream.notes[a->oriNote];
    const note& nb = stream.notes[b->oriNote];
    if (na.sheetY != nb.sheetY) {
      return na.sheetY < nb.sheetY;
    }
    if (na.y != nb.y) {
      return na.y < nb.y;
    }
    // a continuing tie comes first among duplicates so it is the one left visible, then the longest so the rests
    // after it line up
    if (a->tie_in != b->tie_in) {
      return a->tie_in > b->tie_in;
    }
    return note_len(a) > note_len(b);
  });

  chords.clear();
  for (auto* n : order) {
    if (chords.empty() || chords.back().first != n->displayBegin) {
      chords.push_back(make_pair(n->displayBegin, vector<sheetNote*>{}));
    }
    chords.back().second.push_back(n);
  }

  s_chordData.assign(chords.size(), sheetChordData{});
}

void sheetMeasure::find_voices(int len) {
  // notes sounding over the same span form one group, and the pieces of a tied note share its span
  vector<voice_group> groups;
  vector<int> span_group;  // the group of each span

  struct note_span {
    int note;
    int stave;
    int begin;
    int end;
    int sheet_y;
    bool tied;
    int track;
  };
  vector<note_span> spans;
  vector<int> note_spans;  // the span of each note in chord order, or -1
  const vector<note>& notes = ctr.getStream().notes;
  for (const auto& c : chords) {
    for (sheetNote* n : c.second) {
      if (n->out_of_bounds || n->stave == STAVE_NONE) {
        note_spans.push_back(-1);
        continue;
      }
      const int end = c.first + note_len(n);
      // only a continued note can already have a span
      auto it = n->tie_in ? std::ranges::find(spans, n->oriNote, &note_span::note) : spans.end();
      note_spans.push_back(it - spans.begin());
      if (it == spans.end()) {
        spans.push_back({n->oriNote, n->stave, c.first, end, n->sheet_y, n->tie_out && end >= len,
                         by_track ? notes[n->oriNote].track : 0});
      }
      else {
        it->begin = min(it->begin, c.first);
        it->end = max(it->end, end);
        it->tied = it->tied || (n->tie_out && end >= len);
      }
    }
  }
  for (const auto& sp : spans) {
    // a gap of more than an octave inside a chord splits it, so each side can join its own line
    auto it = std::find_if(groups.begin(), groups.end(), [&](const voice_group& g) {
      return g.stave == sp.stave && g.track == sp.track && g.begin == sp.begin && g.end == sp.end &&
             sp.sheet_y >= g.lo - voice_apart && sp.sheet_y <= g.hi + voice_apart;
    });
    if (it == groups.end()) {
      groups.push_back({sp.stave, sp.begin, sp.end, 0, sp.sheet_y, sp.sheet_y, 0, 0, sp.tied, sp.track});
      it = groups.end() - 1;
    }
    it->pitch += sp.sheet_y;
    it->lo = min(it->lo, sp.sheet_y);
    it->hi = max(it->hi, sp.sheet_y);
    ++it->count;
    span_group.push_back(it - groups.begin());
  }
  for (auto& g : groups) {
    g.pitch /= g.count;
  }

  for (int stave = STAVE_TREBLE; stave <= STAVE_BASS; ++stave) {
    vector<voice_group*> members;
    for (auto& g : groups) {
      if (g.stave == stave) {
        members.push_back(&g);
      }
    }

    // a crowded stave stays in one voice
    vector<pair<int, int>> heads;
    for (const auto& sp : spans) {
      if (sp.stave == stave) {
        heads.push_back(make_pair(sp.begin, sp.sheet_y));
      }
    }
    std::sort(heads.begin(), heads.end());
    heads.erase(std::unique(heads.begin(), heads.end()), heads.end());
    const int most = max(heads.size(), members.size());
    const bool crowded =
        most * static_cast<int64_t>(note_units[NOTE_QUARTER]) > voice_max_density * static_cast<int64_t>(len);
    const bool split =
        !one_voice[stave] && !crowded && (by_track ? split_tracks(members) : split_voices(members));

    two_voice[stave] = split;
    if (!split) {
      for (voice_group* g : members) {
        g->voice = 0;
      }
      continue;
    }

    float pitch_sum[2] = {0, 0};
    int note_count[2] = {0, 0};
    for (const voice_group* g : members) {
      pitch_sum[g->voice] += g->pitch * g->count;
      note_count[g->voice] += g->count;
    }
    voice_gap[stave] = pitch_sum[0] / note_count[0] - pitch_sum[1] / note_count[1];
  }

  for (auto span = note_spans.begin(); const auto& c : chords) {
    for (sheetNote* n : c.second) {
      const int note_span = *span++;
      if (note_span >= 0) {
        n->voice = groups[span_group[note_span]].voice;
      }
      else {
        // notes off the stave keep rests away from the voice on their side
        n->voice = n->stave == STAVE_BASS && two_voice[STAVE_BASS] ? 1 : 0;
      }
    }
  }
}

void sheetMeasure::cut_ties(int len) {
  // a tied note stops at the next note of its part when that starts inside one of its pieces, and within a
  // chord whose longest note goes on alone
  const auto find_chord = [&](int pos) {
    return std::ranges::lower_bound(chords, pos, {}, [](const auto& c) { return c.first; });
  };
  bool emptied = false;
  for (auto chord = chords.begin(); chord != chords.end(); ++chord) {
    for (sheetNote* n : chord->second) {
      if (!n->tie_out) {
        continue;
      }
      const auto follows = [&](const sheetNote* m) {
        return !m->tie_in && m->stave == n->stave && m->voice == n->voice;
      };
      const auto next = std::find_if(chord + 1, chords.end(),
                                     [&](const auto& c) { return std::ranges::any_of(c.second, follows); });
      const int next_begin = next != chords.end() ? next->first : INT_MAX;
      const int end = chord->first + note_len(n);
      int longest = end;
      for (const sheetNote* m : chord->second) {
        if (m->stave == n->stave && m->voice == n->voice) {
          longest = max(longest, chord->first + note_len(m));
        }
      }
      if (next_begin >= end && min(longest, next_begin) == end) {
        continue;
      }
      vector<sheetNote*> rest;
      const sheetNote* last = n;
      while (last != nullptr && last->tie_out && last->displayBegin + note_len(last) < len) {
        const auto at = find_chord(last->displayBegin + note_len(last));
        last = nullptr;
        if (at != chords.end()) {
          const auto piece = std::ranges::find(at->second, n->oriNote, &sheetNote::oriNote);
          if (piece != at->second.end()) {
            rest.push_back(*piece);
            last = *piece;
          }
        }
      }
      if (last == nullptr) {
        continue;
      }
      if (last->tie_out) {
        cut_notes.push_back(n->oriNote);
      }
      n->tie_out = false;
      for (sheetNote* piece : rest) {
        piece->visible = false;
        auto& at = find_chord(piece->displayBegin)->second;
        std::erase(at, piece);
        emptied = emptied || at.empty();
      }
    }
  }
  if (emptied) {
    std::erase_if(chords, [](const auto& c) { return c.second.empty(); });
  }
}

bool sheetMeasure::rings_until(int ring_end, int end, int next) {
  // the pedal often comes up a little early
  return ring_end > end && ring_end >= next - (next - end) / 4;
}

void sheetMeasure::close_gaps(int len, bool open, bool played) {
  // a note stopping within a rest of the next one in its part is held until it, when that makes one
  // value, and a played one is written as an eighth or as half the way to the next one at least
  const auto find_held = [&](int units, int room) {
    if (room - units < rest_min_units || units >= room - room / 4) {
      return room;
    }
    if (room <= note_units[NOTE_8] || (room <= note_units[NOTE_QUARTER] && 2 * units >= room)) {
      return room;
    }
    return max(units, note_units[NOTE_8]);
  };
  // one in a file ends where it would on paper, on the next half beat when it nearly lasts that long or is
  // short
  const auto find_written = [&](int pos, int units, int room) {
    if (room - units < rest_min_units) {
      return room;
    }
    constexpr int half_beat = note_units[NOTE_8];
    const int full = min(room, (pos + units + half_beat - 1) / half_beat * half_beat - pos);
    const bool nearly = full - units <= rest_min_units && units >= full - full / 4;
    const bool is_short = full <= half_beat && 4 * units >= full;
    if (nearly || is_short) {
      return full;
    }
    // one longer than a 16th ends on one, so no 32nd rests follow it
    constexpr int step = note_units[NOTE_16];
    const int over = (pos + units) % step;
    return units > step && pos % step == 0 && over > 0 ? min(room, units + step - over) : units;
  };
  // the other voice of its stave can strike a note again first
  const auto find_repeat = [&](int ch, const sheetNote* n) {
    for (int later = ch + 1; later < static_cast<int>(chords.size()); ++later) {
      for (const sheetNote* m : chords[later].second) {
        if (!m->tie_in && m->stave == n->stave && m->sheet_y == n->sheet_y) {
          return chords[later].first;
        }
      }
    }
    return std::numeric_limits<int>::max();
  };
  for (int part = 0; part < part_count; ++part) {
    const int stave = part_stave(part);
    const int voice = part_voice(part);
    auto in_line = [&](const sheetNote* n) { return n->stave == stave && n->voice == voice; };

    int next = open ? -1 : len;
    int next_tuplet = -1;
    for (int ch = static_cast<int>(chords.size()) - 1; ch >= 0; --ch) {
      const int pos = chords[ch].first;
      bool present = false;
      int tuplet_here = -1;
      for (sheetNote* n : chords[ch].second) {
        if (!in_line(n)) {
          continue;
        }
        present = true;
        tuplet_here = max(tuplet_here, n->tuplet);
        int units = note_len(n);
        if (n->tie_out || pos + units == next) {
          continue;
        }
        const int repeat = next > pos + units ? find_repeat(ch, n) : next;
        const int until = repeat < pos + units ? next : min(next, repeat);
        if (pos + units == until) {
          continue;
        }
        if (n->tuplet < 0 && pos + units < until && rings_until(n->ring_end, pos + units, until)) {
          units = until - pos;
        }
        // the next note can start inside a tuplet this one lasts through
        const bool joins = n->tuplet < 0 && next_tuplet >= 0 && pos + units > next &&
                           pos >= measure->tuplets[next_tuplet].begin;
        if (n->tuplet >= 0 || joins) {
          // one in a tuplet is only cut short
          const int index = joins ? next_tuplet : n->tuplet;
          const tuplet& t = measure->tuplets[index];
          const note_value value = find_exact_value(t.to_written(next - pos));
          if (pos + units > next && next <= t.end() && value.type != NOTE_NONE) {
            n->display_type = value.type;
            n->dots = value.dots;
            n->units = next - pos;
            n->tuplet = index;
            tuplet_here = index;
          }
          continue;
        }
        const int room = until - pos;
        int held = units > room || played ? find_held(units, room) : find_written(pos, units, room);
        note_value value = find_exact_value(held);
        // or as long as one value can be
        for (const note_value& v : note_values) {
          if (value.type == NOTE_NONE && v.dots <= 1 && v.count * unit_64th < held) {
            value = v;
          }
        }
        if (units <= room && value.count * unit_64th < note_len(n)) {
          continue;
        }
        held = value.count * unit_64th;
        if (held != note_len(n) && value.type != NOTE_NONE) {
          n->staccato = !played && !n->tie_in && held == note_units[NOTE_8] && 2 * units <= held;
          n->display_type = value.type;
          n->dots = value.dots;
          n->units = held;
        }
      }
      if (present) {
        next = pos;
        next_tuplet = tuplet_here;
      }
    }
  }
}

void sheetMeasure::find_rests(int len, bool open) {
  const timeSig& ts = measure->currentTime;
  const int beat = find_beat(ts);
  const bool compound = ts.getTop() % 3 == 0 && ts.getBottom() >= 8;
  const int whole_beat = compound ? (ts.getTop() > 3 ? beat : 3 * beat) : 0;
  const int dotted_beat = find_exact_type(whole_beat) != NOTE_NONE ? whole_beat : 0;

  struct rest_span {
    int pos;
    int type;
    int len;
    int tuplet;
    bool edge;  // before the voice's first note or after its last
    int gap;    // rests of one silence share a number
  };
  int gap_count = 0;
  vector<rest_span> found[part_count];
  vector<pair<int, int>> sounding[part_count];  // when each part has a note, hidden and out-of-bounds ones included
  int onsets[part_count] = {0, 0, 0, 0};

  for (int part = 0; part < part_count; ++part) {
    const int stave = part_stave(part);
    const int voice = part_voice(part);
    if (voice == 1 && !two_voice[stave]) {
      continue;
    }

    int cursor = 0;

    // tuplets this part has notes in
    vector<int> inside;
    for (const auto& c : chords) {
      for (const sheetNote* n : c.second) {
        if (n->stave == stave && n->voice == voice && n->tuplet >= 0 &&
            std::ranges::find(inside, n->tuplet) == inside.end()) {
          inside.push_back(n->tuplet);
        }
      }
    }
    std::ranges::sort(inside, {}, [&](int t) { return measure->tuplets[t].begin; });

    auto fill_plain = [&](int begin, int end, bool edge) {
      if (end - begin >= note_units[NOTE_32]) {
        split_rest(begin, end, dotted_beat, [&](int pos, int type) {
          found[part].push_back({pos, type, note_units[type], -1, edge, gap_count});
        });
        ++gap_count;
      }
    };
    auto fill = [&](int begin, int end, bool edge) {
      for (int i : inside) {
        const tuplet& t = measure->tuplets[i];
        if (end <= t.begin || begin >= t.end() || begin >= end) {
          continue;
        }
        fill_plain(begin, t.begin, edge);
        const int from = max(begin, t.begin) - t.begin;
        const int to = min(end, t.end()) - t.begin;
        split_rest(t.to_written(from), t.to_written(to), 0, [&](int pos, int type) {
          found[part].push_back({t.begin + t.to_real(pos), type, t.to_real(note_units[type]), i, false, -1});
        });
        begin = t.end();
      }
      fill_plain(begin, end, edge);
    };

    // hidden and out-of-bounds notes still sound, so they keep rests away too
    for (const auto& c : chords) {
      bool onset = false;
      for (const sheetNote* n : c.second) {
        if (n->stave != stave || n->voice != voice) {
          continue;
        }
        onset = true;
        fill(cursor, c.first, sounding[part].empty());
        const int end = c.first + note_len(n);
        sounding[part].push_back(make_pair(c.first, end));
        cursor = max(cursor, end);
      }
      onsets[part] += onset;
    }

    // a live measure still being played has no trailing silence yet
    if (sounding[part].empty()) {
      bar_rest[stave] = !open;
    }
    else if (!open) {
      fill(cursor, len, true);
    }
  }

  // while the other voice plays, a voice leaves out short silences unless it has more notes in a finished
  // measure, and the sparser voice also those before it joins or after it leaves
  for (int part = 0; part < part_count; ++part) {
    if (!two_voice[part_stave(part)] || (!open && onsets[part] > onsets[part ^ 1])) {
      continue;
    }
    const auto& other = sounding[part ^ 1];
    const bool sparser = onsets[part] < onsets[part ^ 1];
    const auto is_covered = [&](const rest_span& r) {
      const int end = r.pos + r.len;
      return r.tuplet < 0 &&
             std::ranges::any_of(other, [&](const auto& s) { return s.first < end && r.pos < s.second; });
    };
    vector<int> kept;
    for (const rest_span& r : found[part]) {
      if (is_covered(r) && r.len >= note_units[NOTE_QUARTER] && !(r.edge && sparser)) {
        kept.push_back(r.gap);
      }
    }
    std::erase_if(found[part], [&](const rest_span& r) {
      return is_covered(r) && std::ranges::find(kept, r.gap) == kept.end();
    });
  }

  // a rest starting where no note does gets a column of its own
  for (const auto& part_rests : found) {
    for (const auto& r : part_rests) {
      auto it = std::lower_bound(chords.begin(), chords.end(), r.pos,
                                 [](const auto& c, int pos) { return c.first < pos; });
      if (it == chords.end() || it->first != r.pos) {
        chords.insert(it, make_pair(r.pos, vector<sheetNote*>{}));
      }
    }
  }

  s_chordData.assign(chords.size(), sheetChordData{});
  for (int part = 0; part < part_count; ++part) {
    for (const auto& r : found[part]) {
      auto it = std::lower_bound(chords.begin(), chords.end(), r.pos,
                                 [](const auto& c, int pos) { return c.first < pos; });
      s_chordData[it - chords.begin()].rests[part] = r.type;
      s_chordData[it - chords.begin()].rest_tuplet[part] = r.tuplet;
    }
  }

  // both voices resting alike share one rest in the usual place
  for (auto& cd : s_chordData) {
    for (int stave = STAVE_TREBLE; stave <= STAVE_BASS; ++stave) {
      int& upper = cd.rests[find_part(stave, 0)];
      int& lower = cd.rests[find_part(stave, 1)];
      const int* in_tuplet = cd.rest_tuplet;
      if (upper >= 0 && upper == lower && in_tuplet[find_part(stave, 0)] == in_tuplet[find_part(stave, 1)]) {
        cd.rest_shared[stave] = true;
        lower = -1;
      }
    }
  }
}

void sheetMeasure::build_stem_groups(int len) {
  // where each part plays next, so a stem never claims more time than its part leaves it
  vector<std::array<int, part_count>> next(chords.size());
  std::array<int, part_count> after;
  after.fill(len);
  for (int ch = static_cast<int>(chords.size()) - 1; ch >= 0; --ch) {
    next[ch] = after;
    for (const sheetNote* n : chords[ch].second) {
      if (n->stave != STAVE_NONE) {
        after[find_part(n->stave, n->voice)] = chords[ch].first;
      }
    }
  }

  for (unsigned int ch = 0; ch < chords.size(); ++ch) {
    const auto& c = chords[ch].second;
    for (int i = 0; i < static_cast<int>(c.size()); ++i) {
      const sheetNote* n = c[i];
      if (!n->visible || n->out_of_bounds || n->stave == STAVE_NONE) {
        continue;
      }

      stem_group& g = s_chordData[ch].groups[find_part(n->stave, n->voice)];
      const int sheet_y = n->sheet_y;
      if (g.empty()) {
        g.first = i;
        g.lo = sheet_y;
        g.hi = sheet_y;
      }
      g.last = i;
      g.hi = max(g.hi, sheet_y);
      // whole notes sit beside the stem rather than on it
      const bool stemmed = n->display_type >= NOTE_HALF;
      if (stemmed) {
        g.stem_lo = min(g.stem_lo, sheet_y);
        g.stem_hi = max(g.stem_hi, sheet_y);
      }
      // the stem shows the longest value on it that ends before its part plays again, so it meets the rests after
      // it, or the shortest when every value runs on
      const int room = next[ch][find_part(n->stave, n->voice)] - chords[ch].first;
      const int units = note_len(n);
      auto better = [&]() {
        if (stemmed != (g.type >= NOTE_HALF)) {
          return stemmed;
        }
        if ((units <= room) != (g.units <= room)) {
          return units <= room;
        }
        return units <= room ? units > g.units : units < g.units;
      };
      if (i == g.first || better()) {
        g.type = n->display_type;
        g.units = units;
        g.tuplet = n->tuplet;
        g.dots = n->dots;
      }
      g.staccato = n->staccato && (i == g.first || g.staccato);
      g.accent = g.accent || n->accent;
    }

    // notes on a stem have its value
    for (sheetNote* n : c) {
      if (!n->visible || n->out_of_bounds || n->stave == STAVE_NONE || n->display_type < NOTE_HALF) {
        continue;
      }
      const stem_group& g = s_chordData[ch].groups[find_part(n->stave, n->voice)];
      if (g.type >= NOTE_HALF) {
        n->display_type = g.type;
        n->dots = g.dots;
        n->units = g.units;
        n->tuplet = g.tuplet;
      }
    }

    for (auto& g : s_chordData[ch].groups) {
      if (!g.empty()) {
        g.flag_type = getFlagType(g.type);
      }
    }
  }
}

vector<int> sheetMeasure::find_beam_groups(int part, int len) const {
  // where beams break, at the beats of the measure or further apart where a part plays nothing shorter than
  // eighths
  const timeSig& ts = measure->currentTime;
  const int eighth = note_units[NOTE_8];
  const int unit = note_units[NOTE_WHOLE] / max(1, ts.getBottom());
  const int beat = find_beat(ts);

  vector<int> groups = {0};
  auto add_steps = [&](int step) {
    for (int pos = step; pos < len; pos += step) {
      groups.push_back(pos);
    }
  };
  const bool common = beat == note_units[NOTE_QUARTER] && len == note_units[NOTE_WHOLE];
  const bool halves = ts.getBottom() == 2;

  if (ts.getTop() % 3 == 0 && ts.getBottom() >= 8) {
    // dotted beats, the only one of them in 3/8
    add_steps(ts.getTop() > 3 ? beat : 3 * beat);
    return groups;
  }
  if (ts.getBottom() >= 8 && ts.getTop() > 4) {
    // twos and one three, which goes where the notes of the part suit it best
    const int top = ts.getTop();
    if (top % 2 == 0) {
      add_steps(max(2 * unit, eighth));
      return groups;
    }
    float best = 0;
    for (int three = top / 2 - 1; three >= 0; --three) {
      vector<int> trial = {0};
      for (int k = 0, pos = 0; k < top / 2 - 1; ++k) {
        pos += (k == three ? 3 : 2) * unit;
        trial.push_back(pos);
      }
      float score = 0;
      for (unsigned int ch = 0; ch < chords.size(); ++ch) {
        const stem_group& g = s_chordData[ch].groups[part];
        if (g.empty()) {
          continue;
        }
        const int pos = chords[ch].first;
        for (int start : trial) {
          score += pos == start ? 1.0f : pos < start && pos + g.units > start ? -1.0f : 0.0f;
        }
      }
      if (groups.size() == 1 || score > best + 0.001f) {
        groups = trial;
        best = score;
      }
    }
    return groups;
  }
  if (ts.getBottom() > 8) {
    add_steps(note_units[NOTE_QUARTER]);
    return groups;
  }

  // eighths share a beam over half of a common or cut bar, or all of a shorter one
  const int quarter = note_units[NOTE_QUARTER];
  const int wide = common || halves ? 2 * quarter : (ts.getBottom() == 4 && ts.getTop() <= 3 ? len : quarter);
  for (int start = 0; start < len; start += wide) {
    bool plain = true;
    for (unsigned int ch = 0; ch < chords.size(); ++ch) {
      const int pos = chords[ch].first;
      const stem_group& g = s_chordData[ch].groups[part];
      if (pos < start || pos >= start + wide || g.empty()) {
        continue;
      }
      plain = plain && (g.flag_type == FLAGTYPE_8 ? g.units == eighth && pos % eighth == 0
                                                  : g.flag_type < FLAGTYPE_8 || g.flag_type > FLAGTYPE_64);
    }
    for (int pos = start; pos < min(start + wide, len); pos += plain ? wide : quarter) {
      if (pos > 0) {
        groups.push_back(pos);
      }
    }
  }
  return groups;
}

void sheetMeasure::build_beams(int len) {
  beams.clear();

  const timeSig& ts = measure->currentTime;
  const int quarter = note_units[NOTE_QUARTER];

  for (int part = 0; part < part_count; ++part) {
    const int stave = part_stave(part);
    if (std::ranges::all_of(s_chordData, [&](const sheetChordData& cd) { return cd.groups[part].empty(); })) {
      continue;
    }
    const vector<int> groups = find_beam_groups(part, len);

    // a tuplet longer than a beat has a beam of its own, and one within a beat shares the beam of the beat
    auto find_window = [&](const stem_group& g, int pos) {
      if (g.tuplet >= 0 && measure->tuplets[g.tuplet].len > find_beat(ts)) {
        return -1 - g.tuplet;
      }
      return static_cast<int>(std::ranges::upper_bound(groups, pos) - groups.begin());
    };

    // beams only cross a beat where an eighth or longer sounds through it into another, within half of a 4/4
    // or 2/2 bar or within a 2/4 or 3/4 bar
    const bool simple = ts.getBottom() <= 4 && find_beat(ts) % (3 * unit_64th) != 0;
    const int through_span =
        !simple ? 0 : (len == 4 * quarter ? 2 * quarter : (len <= 3 * quarter ? len : 0));

    vector<int> run;
    int run_end = 0;
    int run_window = 0;
    int run_pos = 0;
    int run_units = 0;
    int run_tuplet = -1;
    int run_octaves = 0;

    auto flush = [&]() {
      if (run.size() > 1) {
        for (int ch : run) {
          s_chordData[ch].groups[part].beam = beams.size();
        }
        beams.push_back({stave, part_voice(part), FLAG_UP, run, two_voice[stave], false, 0});
      }
      run.clear();
    };

    for (unsigned int ch = 0; ch < chords.size(); ++ch) {
      const stem_group& g = s_chordData[ch].groups[part];
      if (g.empty()) {
        continue;
      }
      if (g.flag_type < FLAGTYPE_8 || g.flag_type > FLAGTYPE_64) {
        flush();
        continue;
      }

      const int pos = chords[ch].first;
      const int window = find_window(g, pos);

      // a rest, the end of a group, or the end of an octave line breaks the beam
      const bool plain = g.tuplet < 0 && run_tuplet < 0;
      const bool through = plain && through_span > 0 && run_end > pos - pos % quarter &&
                           run_pos / through_span == pos / through_span &&
                           min(run_units, g.units) >= note_units[NOTE_8];
      const bool gap = pos >= run_end + (plain ? note_units[NOTE_32] : unit_64th);
      const int octaves = chords[ch].second[g.first]->octaves;
      if (!run.empty() && ((window != run_window && !through) || gap || octaves != run_octaves)) {
        flush();
      }
      run.push_back(ch);
      run_window = window;
      run_end = pos + g.units;
      run_pos = pos;
      run_units = g.units;
      run_tuplet = g.tuplet;
      run_octaves = octaves;
    }
    flush();
  }
}

void sheetMeasure::set_stem_dirs() {
  // in two voices the upper one points up and the lower one down, otherwise the pitch rule decides
  auto voice_dir = [](int voice) { return voice == 0 ? FLAG_UP : FLAG_DOWN; };

  for (auto& b : beams) {
    if (b.fixed) {
      b.dir = voice_dir(b.voice);
    }
    else {
      int lo = INT_MAX;
      int hi = INT_MIN;
      for (int ch : b.chords) {
        const stem_group& g = s_chordData[ch].groups[b.part()];
        lo = min(lo, g.lo);
        hi = max(hi, g.hi);
      }
      b.dir = find_stem_dir(lo, hi, b.stave);
    }
    for (int ch : b.chords) {
      s_chordData[ch].groups[b.part()].dir = b.dir;
      s_chordData[ch].groups[b.part()].fixed = b.fixed;
    }
  }

  for (auto& cd : s_chordData) {
    for (int part = 0; part < part_count; ++part) {
      stem_group& g = cd.groups[part];
      const int stave = part_stave(part);
      if (g.empty() || g.beam >= 0) {
        continue;
      }
      if (two_voice[stave]) {
        g.fixed = true;
        g.dir = voice_dir(part_voice(part));
      }
      else {
        // a whole note beside the stem still counts, so the stem points away from it
        g.dir = find_stem_dir(g.lo, g.hi, stave);
      }
    }
  }
}

void sheetMeasure::find_tuplet_marks() {
  tuplet_marks.clear();
  const int tuplet_count = measure->tuplets.size();
  for (int part = 0; tuplet_count > 0 && part < part_count; ++part) {
    for (int t = 0; t < tuplet_count; ++t) {
      tuplet_mark mark = {part, measure->tuplets[t].actual, -1, -1, -1, true};
      int members = 0;
      int ups = 0;
      bool one_beam = true;
      for (unsigned int ch = 0; ch < chords.size(); ++ch) {
        const stem_group& g = s_chordData[ch].groups[part];
        const bool holds = !g.empty() && g.tuplet == t;
        const bool rests = s_chordData[ch].rests[part] >= 0 && s_chordData[ch].rest_tuplet[part] == t;
        if (!holds && !rests) {
          continue;
        }
        if (mark.first < 0) {
          mark.first = ch;
          mark.beam = g.beam;
        }
        mark.last = ch;
        one_beam = one_beam && holds && g.beam >= 0 && g.beam == mark.beam;
        ups += !holds ? 0 : g.dir == FLAG_DOWN ? -1 : 1;
        ++members;
      }
      if (members == 0) {
        continue;
      }
      one_beam = one_beam && static_cast<int>(beams[mark.beam].chords.size()) == members;
      if (!one_beam) {
        mark.beam = -1;
      }
      // eighths and sixteenths together in the time of a quarter are still a triplet
      if (mark.number == 6 && members < 5) {
        mark.number = 3;
      }
      const bool top_stave = part_stave(part) == STAVE_TREBLE;
      mark.up = one_beam                      ? beams[mark.beam].dir == FLAG_UP
                : two_voice[part_stave(part)] ? part_voice(part) == 0
                                              : ups > 0 || (ups == 0 && top_stave);
      // marks of one voice over the same notes become one
      const auto same = std::ranges::find_if(tuplet_marks, [&](const tuplet_mark& m) {
        return m.part == part && m.number == mark.number && m.beam < 0 && mark.beam < 0 &&
               m.last > mark.first && m.first < mark.last;
      });
      if (same != tuplet_marks.end()) {
        same->first = std::min(same->first, mark.first);
        same->last = std::max(same->last, mark.last);
        continue;
      }
      tuplet_marks.push_back(mark);
    }
  }

  // only one of two marks at once goes between the staves
  for (tuplet_mark& a : tuplet_marks) {
    for (tuplet_mark& b : tuplet_marks) {
      if (part_stave(a.part) != STAVE_TREBLE || part_stave(b.part) != STAVE_BASS || a.up || !b.up ||
          a.first > b.last || b.first > a.last) {
        continue;
      }
      if (b.beam < 0 && !two_voice[STAVE_BASS]) {
        b.up = false;
      }
      else if (a.beam < 0 && !two_voice[STAVE_TREBLE]) {
        a.up = true;
      }
    }
  }
}

void sheetMeasure::place_heads() {
  for (unsigned int ch = 0; ch < chords.size(); ++ch) {
    auto& c = chords[ch].second;
    for (int part = 0; part < part_count; ++part) {
      stem_group& g = s_chordData[ch].groups[part];
      if (g.empty()) {
        continue;
      }
      const bool split = two_voice[part_stave(part)];

      int count = 0;
      for (int i = g.first; i <= g.last; ++i) {
        count += in_part(c[i], part);
      }

      // walk away from the stem end so the second of each interval of a second flips over
      const bool down = g.dir == FLAG_DOWN;
      const int step = down ? -1 : 1;
      const int stop = down ? g.first - 1 : g.last + 1;
      int prev_y = 0;
      bool prev_normal = false;
      int k = 0;
      for (int i = down ? g.last : g.first; i != stop; i += step) {
        sheetNote* n = c[i];
        if (!in_part(n, part)) {
          continue;
        }

        const int y = n->sheet_y;
        const bool flip = prev_normal && abs(y - prev_y) <= 1;
        n->left = down ? flip : !flip;
        g.flipped |= flip;
        prev_normal = !flip;
        prev_y = y;

        const int from_bottom = down ? count - 1 - k : k;
        if (split) {
          // each voice ties away from the other, around the heads only where no stem is in the way
          n->tie_up = part_voice(part) == 0;
          n->tie_outside = !g.has_stem() && (n->tie_up ? from_bottom == count - 1 : from_bottom == 0);
        }
        else {
          // outer notes tie away from the chord, a lone or middle note ties away from the stem
          n->tie_up = 2 * from_bottom == count - 1 ? down : 2 * from_bottom > count - 1;
          // lone notes and the outer notes of a chord tie around the heads, inner ones between them
          n->tie_outside =
              count == 1 || (from_bottom == count - 1 && n->tie_up) || (from_bottom == 0 && !n->tie_up);
        }
        ++k;
      }
    }
  }
}

int sheetMeasure::getFlagType(const int noteType) {
  switch (noteType) {
    case NOTE_LARGE:
    case NOTE_WHOLE_DOT:
    case NOTE_WHOLE:
      return FLAGTYPE_NONE;
    case NOTE_HALF_DOT:
    case NOTE_HALF:
    case NOTE_QUARTER_DOT:
    case NOTE_QUARTER:
      return FLAGTYPE_STEM;
    case NOTE_8_DOT:
    case NOTE_8:
      return FLAGTYPE_8;
    case NOTE_16_DOT:
    case NOTE_16:
      return FLAGTYPE_16;
    case NOTE_32:
      return FLAGTYPE_32;
    case NOTE_64:
      return FLAGTYPE_64;
    default:
      logQ("invalid note type:", noteType);
      break;
  }

  return FLAGTYPE_NONE;
}
