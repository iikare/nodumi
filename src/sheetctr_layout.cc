#include <algorithm>
#include <array>
#include <cmath>

#include "define.h"
#include "enum.h"
#include "sheetctr.h"
#include "spelling.h"

sheetMeasure sheetController::layout_measure(measureController& measure, const std::array<bool, 2>& one_voice,
                                             int (&crowded)[2]) {
  const midi& stream = ctr.getStream();

  sheetMeasure dm;
  dm.setParent(measure);
  dm.one_voice[STAVE_TREBLE] = one_voice[STAVE_TREBLE];
  dm.one_voice[STAVE_BASS] = one_voice[STAVE_BASS];
  dm.by_track = !ctr.getLiveState() && two_tracks;
  dm.buildChordMap(measure.displayNotes);

  if (is_by_hand()) {
    assign_staves_by_hand(dm);
  }
  else {
    assign_staves_by_pitch(dm);
  }

  // the piece that a tied one goes on from, or the first when that is in another measure
  const auto find_earlier = [&](unsigned int ch, const sheetNote* n) -> const sheetNote* {
    const note& src = stream.notes[n->oriNote];
    for (int earlier = static_cast<int>(ch) - 1; earlier >= 0; --earlier) {
      for (const sheetNote* m : dm.chords[earlier].second) {
        if (m->oriNote == n->oriNote) {
          return m;
        }
      }
    }
    if (src.measure >= 0 && src.measure < static_cast<int>(stream.measureMap.size()) &&
        &stream.measureMap[src.measure] != &measure) {
      for (const sheetNote& m : stream.measureMap[src.measure].displayNotes) {
        if (m.oriNote == n->oriNote && !m.tie_in) {
          return &m;
        }
      }
    }
    return nullptr;
  };

  // a tie never switches staves, so a continued note stays where it started
  for (unsigned int ch = 0; ch < dm.chords.size(); ++ch) {
    for (sheetNote* n : dm.chords[ch].second) {
      if (!n->tie_in) {
        continue;
      }
      const sheetNote* prev = find_earlier(ch, n);
      if (prev && prev->stave != STAVE_NONE) {
        n->stave = prev->stave;
      }
    }
  }

  // notes on the same line share a stave, unless each hand has its own
  for (const auto& c : dm.chords) {
    for (unsigned int ct = is_by_hand() ? c.second.size() : 1; ct < c.second.size(); ++ct) {
      if (stream.notes[c.second[ct]->oriNote].sheetY == stream.notes[c.second[ct - 1]->oriNote].sheetY) {
        c.second[ct]->stave = c.second[ct - 1]->stave;
      }
    }
  }

  // a grace note goes with the note it leads into
  auto find_main = [&](const sheetNote* g) -> sheetNote* {
    for (const auto& c : dm.chords) {
      for (sheetNote* n : c.second) {
        if (c.first == g->displayBegin && n->oriNote == g->grace_of && !n->tie_in) {
          return n;
        }
      }
    }
    return nullptr;
  };
  for (sheetNote* g : dm.graces) {
    const sheetNote* main = find_main(g);
    g->stave = main ? main->stave : (stream.notes[g->oriNote].sheetY >= 0 ? STAVE_TREBLE : STAVE_BASS);
  }

  // a stave far from its lines moves an octave nearer under an 8va or 8vb line, and notes still too far away
  // get markers instead, though they keep their stave for rests
  const sheetMeasure* prev = displayMeasure.empty() ? nullptr : &displayMeasure.back();
  for (int idx : measure.tie_out_notes) {
    if (prev && prev->has_cut(idx)) {
      dm.cut_notes.push_back(idx);
    }
  }
  vector<int> octave[2];
  for (int stave = STAVE_TREBLE; stave <= STAVE_BASS; ++stave) {
    find_octaves(dm, stave, prev ? prev->octave_out[stave] : 0, octave[stave]);
  }
  auto place = [&](sheetNote* n, int ch) {
    const sheetNote* earlier = n->tie_in && ch >= 0 ? find_earlier(ch, n) : nullptr;
    n->octaves = earlier ? earlier->octaves : ch >= 0 ? octave[n->stave][ch] : 0;
    n->sheet_y = find_octave_y(find_line(measure, n, n->stave), n->stave, n->octaves);
    n->out_of_bounds = n->sheet_y > getStaveRenderLimit().first || n->sheet_y < getStaveRenderLimit().second;
  };
  for (unsigned int ch = 0; ch < dm.chords.size(); ++ch) {
    for (sheetNote* n : dm.chords[ch].second) {
      place(n, ch);
    }
  }
  for (sheetNote* g : dm.graces) {
    auto it = std::ranges::find(dm.chords, g->displayBegin, &pair<int, vector<sheetNote*>>::first);
    place(g, it == dm.chords.end() ? -1 : it - dm.chords.begin());
  }

  // accidentals in force on each line of each stave, starting with those of the key signature
  constexpr int acc_unknown = -1;
  constexpr int line_count = MAX_STAVE_IDX - MIN_STAVE_IDX + 1;
  std::array<std::array<int, line_count>, 2> in_force;
  for (int line = 0; line < line_count; ++line) {
    in_force[STAVE_TREBLE][line] = find_key_accidental(measure.currentKey, line + MIN_STAVE_IDX);
    in_force[STAVE_BASS][line] = in_force[STAVE_TREBLE][line];
  }
  const auto by_key = in_force;

  // a line altered in the measure before gets a courtesy accidental when it goes back
  constexpr int acc_unset = -2;
  std::array<std::array<int, line_count>, 2> earlier;
  earlier[STAVE_TREBLE].fill(acc_unset);
  earlier[STAVE_BASS].fill(acc_unset);
  if (prev) {
    for (const altered_line& a : prev->altered) {
      earlier[a.stave][a.line] = a.acc;
    }
  }

  // tied continuations keep the accidental shown on their first piece, and grace notes come before their
  // chord
  auto read_acc = [&](sheetNote* n) {
    const note& src = stream.notes[n->oriNote];
    const int line = src.sheetY - MIN_STAVE_IDX;
    int& acc = in_force[n->stave][line];
    int& before = earlier[n->stave][line];
    if (n->out_of_bounds) {
      return;
    }
    if (n->tie_in) {
      if (acc != src.accType) {
        before = src.accType;
        dm.altered.push_back({n->stave, line, src.accType});
      }
      return;
    }
    if (acc != src.accType || (before != acc_unset && before != src.accType)) {
      n->displayAcc = src.accType == ACC_NONE ? ACC_NATURAL : src.accType;
      acc = src.accType;
    }
    before = acc_unset;
  };
  auto grace = dm.graces.begin();
  for (const auto& c : dm.chords) {
    for (; grace != dm.graces.end() && (*grace)->displayBegin <= c.first; ++grace) {
      read_acc(*grace);
    }
    // two pitches on one line both show theirs, as does the next note there
    const auto find_pair = [&](unsigned int i) {
      return i + 1 < c.second.size() && c.second[i]->stave == c.second[i + 1]->stave &&
             stream.notes[c.second[i]->oriNote].sheetY == stream.notes[c.second[i + 1]->oriNote].sheetY &&
             stream.notes[c.second[i]->oriNote].y != stream.notes[c.second[i + 1]->oriNote].y;
    };
    for (unsigned int i = 0; i < c.second.size(); ++i) {
      const bool with_next = find_pair(i);
      const bool with_last = i > 0 && find_pair(i - 1);
      int& acc = in_force[c.second[i]->stave][stream.notes[c.second[i]->oriNote].sheetY - MIN_STAVE_IDX];
      if (with_next || with_last) {
        acc = acc_unknown;
      }
      read_acc(c.second[i]);
      if (with_last && !with_next) {
        acc = acc_unknown;
      }
    }
  }
  for (int stave = STAVE_TREBLE; stave <= STAVE_BASS; ++stave) {
    for (int line = 0; line < line_count; ++line) {
      if (in_force[stave][line] != by_key[stave][line]) {
        dm.altered.push_back({stave, line, in_force[stave][line]});
      }
    }
  }

  const int len = find_measure_count(stream, measure) * unit_64th;
  dm.find_voices(len);
  for (sheetNote* g : dm.graces) {
    const sheetNote* main = find_main(g);
    g->voice = main ? main->voice : 0;
  }

  // a duplicate within one voice is hidden behind the first, which is the continuing tie if there is one
  for (const auto& c : dm.chords) {
    for (unsigned int ct = 1; ct < c.second.size(); ++ct) {
      sheetNote* n = c.second[ct];
      for (unsigned int prev = 0; prev < ct; ++prev) {
        const sheetNote* m = c.second[prev];
        if (m->visible && m->voice == n->voice && m->stave == n->stave &&
            stream.notes[m->oriNote].y == stream.notes[n->oriNote].y) {
          n->visible = false;
          break;
        }
      }
    }
  }

  const bool open = ctr.getLiveState() && &measure == &stream.measureMap.back();
  dm.cut_ties(len);
  dm.close_gaps(len, open, is_played());
  dm.find_rests(len, open);

  dm.build_stem_groups(len);
  place_rests(dm);
  dm.build_beams(len);
  dm.set_stem_dirs();
  keep_in_sheet(dm);
  separate_staves(dm, crowded);
  avoid_ties(dm);
  dm.find_tuplet_marks();
  dm.place_heads();

  find_chord_widths(dm);
  find_spacing(dm);

  return dm;
}

void sheetController::place_rests(sheetMeasure& dm) {
  for (auto& cd : dm.s_chordData) {
    for (int part = 0; part < part_count; ++part) {
      const int stave = part_stave(part);
      const int type = cd.rests[part];
      if (type < 0) {
        continue;
      }
      if (!dm.two_voice[stave] || cd.rest_shared[stave]) {
        // a stave's only rest moves outwards past notes of the other stave
        const bool treble = stave == STAVE_TREBLE;
        const stem_group& near = cd.groups[find_part(find_other_stave(stave), treble ? 0 : 1)];
        const stem_group& far = cd.groups[find_part(find_other_stave(stave), treble ? 1 : 0)];
        const stem_group& other = near.empty() ? far : near;
        for (int step = 0; !other.empty() && step < rest_shift_max; ++step) {
          const float y = find_rest_y(type, stave, cd.rest_shift[part]);
          const bool clear =
              treble ? y + find_rest_extent(type, true) <= findStaveY(other.hi, STAVE_BASS) - head_half
                     : y - find_rest_extent(type, false) >= findStaveY(other.lo, STAVE_TREBLE) + head_half;
          if (clear) {
            break;
          }
          cd.rest_shift[part] += treble ? 2 : -2;
        }
        continue;
      }

      // a voice's rest moves towards its side of the stave and on past the other voice's notes,
      // whole and half rests staying on a line
      const bool upper = part_voice(part) == 0;
      const stem_group& other = cd.groups[find_part(stave, upper ? 1 : 0)];
      const bool is_block = type == NOTE_WHOLE || type == NOTE_HALF;
      int shift = upper ? (is_block ? 2 : 4) : -4;
      bool clear = other.empty();
      const float room = head_half + (is_block ? block_rest_clearance : rest_clearance) +
                         (other.staccato ? staccato_room : 0);
      for (int step = 0; !clear && step < rest_shift_max; ++step) {
        const float y = find_rest_y(type, stave, shift);
        clear = upper ? y + find_rest_extent(type, true) <= findStaveY(other.hi, stave) - room
                      : y - find_rest_extent(type, false) >= findStaveY(other.lo, stave) + room;
        if (!clear) {
          shift += upper ? 2 : -2;
        }
      }

      // a rest with no room, or only room far from its stave, is left out
      const float y = find_rest_y(type, stave, shift);
      for (int voice = 0; voice < 2; ++voice) {
        const int near = find_other_stave(stave);
        const stem_group& g = cd.groups[find_part(near, voice)];
        clear =
            clear && (g.empty() || y + find_rest_extent(type, true) <= findStaveY(g.hi, near) - head_half ||
                      y - find_rest_extent(type, false) >= findStaveY(g.lo, near) + head_half);
      }
      const bool in_gap = stave == STAVE_TREBLE
                              ? !upper && y + find_rest_extent(type, true) > findStaveY(-4, stave)
                              : upper && y - find_rest_extent(type, false) < findStaveY(4, stave);
      const bool at_edge = y - find_rest_extent(type, false) < find_sheet_top() + rest_edge_room ||
                           y + find_rest_extent(type, true) > find_sheet_bottom() - rest_edge_room;
      if (!clear || in_gap || at_edge) {
        cd.rests[part] = -1;
      }
      else {
        cd.rest_shift[part] = shift;
      }
    }
  }

  // a column that only held those rests goes too
  for (int ch = static_cast<int>(dm.chords.size()) - 1; ch >= 0; --ch) {
    const sheetChordData& cd = dm.s_chordData[ch];
    if (dm.chords[ch].second.empty() && std::ranges::all_of(cd.rests, [](int r) { return r < 0; })) {
      dm.chords.erase(dm.chords.begin() + ch);
      dm.s_chordData.erase(dm.s_chordData.begin() + ch);
    }
  }
}

int sheetController::place_accidentals(vector<sheetNote*>& marked) {
  int width = 0;
  for (unsigned int low = 0, high = marked.size(); low < high;) {
    const bool from_top = low + high == marked.size();
    const unsigned int at = from_top ? --high : low++;
    sheetNote* n = marked[at];
    const int symbol = getAccType(n->displayAcc);
    const int y = -n->sheet_y * ctr.barWidth / 2;
    n->acc_x = 0;
    for (bool moved = true; moved;) {
      moved = false;
      for (unsigned int i = 0; i < marked.size(); ++i) {
        // those not placed yet are the ones between
        if (i == at || (i >= low && i < high)) {
          continue;
        }
        const int other = getAccType(marked[i]->displayAcc);
        const int other_y = -marked[i]->sheet_y * ctr.barWidth / 2;
        const int other_end = marked[i]->acc_x + getSymbolWidth(other) + acc_gap;
        const bool apart = y - find_acc_height(symbol) >= other_y + find_acc_depth(other) ||
                           y + find_acc_depth(symbol) <= other_y - find_acc_height(other);
        if (!apart && n->acc_x < other_end &&
            n->acc_x + getSymbolWidth(symbol) + acc_gap > marked[i]->acc_x) {
          n->acc_x = other_end;
          moved = true;
        }
      }
    }
    width = std::max(width, n->acc_x + getSymbolWidth(symbol));
  }
  return width;
}

int sheetController::step_past_accidentals(vector<sheetNote*> (&marked)[2], const int (&marks_left)[2]) {
  // those of the bass stave move left together until they clear those of the treble stave between the staves
  int step = 0;
  for (bool moved = true; moved;) {
    moved = false;
    for (const sheetNote* a : marked[STAVE_TREBLE]) {
      for (const sheetNote* b : marked[STAVE_BASS]) {
        const int symbol_a = getAccType(a->displayAcc);
        const int symbol_b = getAccType(b->displayAcc);
        const int y_a = findStaveY(a->sheet_y, STAVE_TREBLE);
        const int y_b = findStaveY(b->sheet_y, STAVE_BASS);
        const int x_a = marks_left[STAVE_TREBLE] + a->acc_x;
        const int x_b = marks_left[STAVE_BASS] + b->acc_x + step;
        const int end_a = x_a + getSymbolWidth(symbol_a) + acc_gap;
        const bool apart = y_a + find_acc_depth(symbol_a) <= y_b - find_acc_height(symbol_b) ||
                           y_b + find_acc_depth(symbol_b) <= y_a - find_acc_height(symbol_a);
        if (!apart && x_b < end_a && x_b + getSymbolWidth(symbol_b) + acc_gap > x_a) {
          step += end_a - x_b;
          moved = true;
        }
      }
    }
  }
  for (sheetNote* b : marked[STAVE_BASS]) {
    b->acc_x += step;
  }
  return step;
}

bool sheetController::shares_head(const sheetMeasure& dm, int ch, int stave) const {
  // one pitch where the voices meet is a single notehead with two stems when both draw it alike
  const stem_group& upper = dm.s_chordData[ch].groups[find_part(stave, 0)];
  const stem_group& lower = dm.s_chordData[ch].groups[find_part(stave, 1)];
  if (upper.lo != lower.hi || upper.flipped || lower.flipped || !upper.has_stem() || !lower.has_stem() ||
      upper.dir != FLAG_UP || lower.dir != FLAG_DOWN) {
    return false;
  }
  const auto& c = dm.chords[ch].second;
  const auto find_meeting = [&](int part) {
    const auto it = std::ranges::find_if(
        c, [&](const sheetNote* n) { return in_part(n, part) && n->sheet_y == upper.lo; });
    return it != c.end() ? *it : nullptr;
  };
  const sheetNote* above = find_meeting(find_part(stave, 0));
  const sheetNote* below = find_meeting(find_part(stave, 1));
  const auto& notes = ctr.getStream().notes;
  return above != nullptr && below != nullptr && notes[above->oriNote].y == notes[below->oriNote].y &&
         above->dots == below->dots &&
         getSymbolType(above->display_type) == getSymbolType(below->display_type);
}

void sheetController::find_chord_widths(sheetMeasure& dm) {
  const int head = getSymbolWidth(SYM_HEAD_STD);

  for (unsigned int ch = 0; ch < dm.chords.size(); ++ch) {
    sheetChordData& cd = dm.s_chordData[ch];
    const auto& c = dm.chords[ch].second;

    int left = 0;
    int right = 0;

    // notes of the bass stave step right of those of the treble stave on the same height
    vector<sheetNote*> marked[2];
    int marks_left[2] = {0, 0};
    int cross_shift = 0;
    for (const sheetNote* n : c) {
      for (const sheetNote* m : c) {
        const bool drawn = n->visible && m->visible && !n->out_of_bounds && !m->out_of_bounds;
        if (drawn && n->stave == STAVE_TREBLE && m->stave == STAVE_BASS &&
            std::abs(findStaveY(n->sheet_y, STAVE_TREBLE) - findStaveY(m->sheet_y, STAVE_BASS)) <
                ctr.barWidth - 1) {
          cross_shift = head;
        }
      }
    }

    for (int stave = STAVE_TREBLE; stave <= STAVE_BASS; ++stave) {
      stem_group& upper = cd.groups[find_part(stave, 0)];
      stem_group& lower = cd.groups[find_part(stave, 1)];
      if (upper.empty() && lower.empty()) {
        continue;
      }

      for (int part = find_part(stave, 0); part <= find_part(stave, 1); ++part) {
        stem_group& g = cd.groups[part];
        g.head_width = 0;
        for (int i = g.first; !g.empty() && i <= g.last; ++i) {
          if (in_part(c[i], part)) {
            g.head_width = std::max(g.head_width, getSymbolWidth(getSymbolType(c[i]->display_type)));
          }
        }
      }

      // a lower voice reaching the upper one steps right, so their stems line up between the heads
      upper.shift = stave == STAVE_BASS ? cross_shift : 0;
      lower.shift = 0;
      if (!upper.empty() && !lower.empty() && upper.lo - lower.hi <= 1 && !shares_head(dm, ch, stave)) {
        const int upper_right =
            upper.flipped && upper.dir != FLAG_DOWN ? head + upper.head_width : upper.head_width;
        const int lower_left = lower.flipped && lower.dir == FLAG_DOWN ? -head : 0;
        lower.shift = upper_right - lower_left;
        // crossing voices would have their stems side by side over the same notes, so they move further apart
        if (upper.has_stem() && lower.has_stem() && upper.stem_lo < lower.stem_hi) {
          lower.shift += voice_cross_gap;
        }
      }
      lower.shift += upper.shift;

      // accidentals of both voices go leftwards from the outer notes inwards, each as close as the others
      // allow
      for (unsigned int i = 0; i < c.size(); ++i) {
        if (c[i]->visible && !c[i]->out_of_bounds && c[i]->stave == stave && c[i]->has_acc()) {
          marked[stave].push_back(c[i]);
        }
      }
      int acc_width = place_accidentals(marked[stave]);

      int stave_left = 0;
      for (const stem_group* g : {&upper, &lower}) {
        if (!g->empty() && g->flipped && g->dir == FLAG_DOWN) {
          stave_left = std::max(stave_left, head - g->shift);
        }
      }
      marks_left[stave] = stave_left;
      if (stave == STAVE_BASS && acc_width > 0) {
        acc_width += step_past_accidentals(marked, marks_left);
      }
      if (acc_width > 0) {
        left = std::max(left, stave_left + accSpacing + acc_width);
      }
      left = std::max(left, stave_left);

      for (int part = find_part(stave, 0); part <= find_part(stave, 1); ++part) {
        stem_group& g = cd.groups[part];
        if (g.empty()) {
          continue;
        }
        // measured from the voice's own anchor, so both voices share the accidental columns
        g.acc_x = stave_left + accSpacing + g.shift;

        int g_right = g.head_width;
        if (g.flipped && g.dir != FLAG_DOWN) {
          g_right = head + g.head_width;
        }

        // dots sit right after the noteheads, tucked under an up flag rather than past it
        if (g.dots > 0) {
          g.dot_x = g_right + dotSpacing;
          // the upper voice's dots also step past a lower voice moved in beside them
          if (part_voice(part) == 0 && lower.shift > upper.shift) {
            g.dot_x = std::max(g.dot_x, lower.shift - upper.shift + lower.head_width + dotSpacing);
          }
          g_right = g.dot_x + find_dots_width(g.dots);
        }

        if (g.has_flag()) {
          const int flag_w = getSymbolWidth(g.flag_type, g.dir);
          g_right = std::max(g_right, g.dir == FLAG_DOWN ? flag_w : head - stemWidth + flag_w);
        }

        right = std::max(right, g.shift + g_right);
      }
    }

    // a rolled chord's wavy line stands left of its noteheads and accidentals
    cd.arpeggio_x = 0;
    if (std::ranges::any_of(c, [](const sheetNote* n) { return n->arpeggio >= 0 && !n->out_of_bounds; })) {
      cd.arpeggio_x = std::lround(left + arpeggio_gap + arpeggio_width / 2);
      left = std::lround(left + arpeggio_gap + arpeggio_width);
    }

    // grace notes stand left of everything else, each stave's in a row
    cd.grace_x = 0;
    int grace_w[2] = {0, 0};
    for (const sheetNote* g : dm.graces) {
      if (g->displayBegin == dm.chords[ch].first && !g->out_of_bounds) {
        grace_w[g->stave] += find_grace_width(g);
      }
    }
    if (grace_w[STAVE_TREBLE] + grace_w[STAVE_BASS] > 0) {
      cd.grace_x = left + grace_lead + std::max(grace_w[STAVE_TREBLE], grace_w[STAVE_BASS]);
      left = cd.grace_x;
    }

    // a new clef stands left of all of them
    cd.clef_x = 0;
    if (starts_clef(dm, STAVE_TREBLE, ch) || starts_clef(dm, STAVE_BASS, ch)) {
      cd.clef_x = left + sigSpacing + small_clef_width;
      left = cd.clef_x;
    }

    // rests are centered on the notehead column
    for (int part = 0; part < part_count; ++part) {
      if (cd.rests[part] < 0) {
        continue;
      }
      const int rest_w = getSymbolWidth(get_rest_symbol(cd.rests[part]));
      const int rest_x = (head - rest_w) / 2;
      const int dot_w = is_dotted_type(cd.rests[part]) ? dotSpacing + getSymbolWidth(SYM_DOT) : 0;
      left = std::max(left, -rest_x);
      right = std::max(right, rest_x + rest_w + dot_w);
    }

    // room for the out-of-bounds marker, centered on the notehead column
    for (const auto* n : c) {
      if (n->out_of_bounds) {
        if (n->stave == STAVE_TREBLE) {
          cd.oob_high = true;
        }
        else {
          cd.oob_low = true;
        }
        left = std::max(left, oobWidth / 2 - head / 2);
        right = std::max(right, head / 2 + oobWidth / 2);
      }
    }

    cd.leftWidth = left;
    cd.rightWidth = right;
  }
}

void sheetController::find_spacing(sheetMeasure& dm) {
  const int len = find_measure_count(ctr.getStream(), *dm.measure) * unit_64th;
  const float quarter = note_units[NOTE_QUARTER];

  // space is linear in time within a measure, so equal durations always get equal room,
  // and the shortest gap sets the rate so busy measures get more of it
  int shortest = len;
  for (unsigned int ch = 0; ch < dm.chords.size(); ++ch) {
    const int next = ch + 1 < dm.chords.size() ? dm.chords[ch + 1].first : len;
    shortest = std::min(shortest, std::max(1, next - dm.chords[ch].first));
  }
  // live measures keep one rate so notes already placed stay put as more arrive
  const int reference = ctr.getLiveState() ? live_unit : std::max(shortest, min_unit);
  const float per_unit = std::sqrt(quarter / reference) / quarter;

  for (unsigned int ch = 0; ch < dm.chords.size(); ++ch) {
    sheetChordData& cd = dm.s_chordData[ch];
    const bool last = ch + 1 == dm.chords.size();
    const int next = last ? len : dm.chords[ch + 1].first;
    cd.ideal = std::max(1, next - dm.chords[ch].first) * per_unit;
    cd.min_space = cd.rightWidth + (last ? trail_pad : chord_gap + dm.s_chordData[ch + 1].leftWidth);
  }

  dm.rest_ideal = len * per_unit;
}

int sheetController::find_measure_fixed(int measureNum, bool includeSig) {
  sheetMeasure& dm = displayMeasure[measureNum];

  int width = sigSpacing * 2;  // default side spacing
  if (find_clef_change(measureNum) != nullptr) {
    width += small_clef_width + sigSpacing;
  }

  width += draw_signatures(*dm.measure, 0, includeSig, false);

  // double bar line on time/key changes
  if (!dm.measure->keySignatures.empty() || !dm.measure->timeSignatures.empty()) {
    width += sigSpacing;
  }

  // ending bar line
  if (measureNum + 1 == ctr.getMeasureCount()) {
    if (!ctr.getLiveState()) {
      width += sigSpacing + endSpacing;
    }
  }

  return width;
}
