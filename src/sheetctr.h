#pragma once

#include <stdint.h>

#include <algorithm>
#include <array>
#include <limits>
#include <optional>
#include <vector>

#include "box.h"
#include "color.h"
#include "dynamics.h"
#include "log.h"
#include "measure.h"
#include "note.h"
#include "rhythm.h"
#include "sheetcomp.h"
#include "timekey.h"

using std::make_pair;
using std::pair;
using std::vector;

class ink_map;
class midi;

class sheetController {
 public:
  void reset() {
    sheetPageSeparator.clear();
    live_pages.clear();
    displayMeasure.clear();
    live_inputs.clear();
    popped.clear();
    dynamics.clear();
    accented.clear();
    playhead_stops.clear();
    drop_page();
  }
  // has the page drawn again, for when its layer or layout changes
  void drop_page() { drawn_page = {}; }
  // whether anything written is within a pixel of a point of the window
  bool is_on_ink(const point& at) const;

  int getGlyphWidth(int codepoint, int size = fSize);
  unsigned int getDisplayMeasureCount() const { return displayMeasure.size(); }

  void link_ties(midi& stream);
  // puts notes in their measures and ties them across barlines, leaving everything before the first ones
  // given
  void link_measures(midi& stream, int first_measure, int first_note);
  bool is_early(const midi& stream, int measure, const note& n) const;
  void disectMeasure(measureController& measure);
  // takes off the last live measure, to be laid out again
  void pop_live_measure();
  // lays out the live measures not laid out yet, and finds whether the sheet changed
  bool lay_out_live(midi& stream);
  void findSheetPages();

  // files are laid out from the first measure on, a few measures per frame
  void lay_out_some(midi& stream, double max_s);
  bool is_laid_out(const midi& stream) const;

  void drawSheet();
  // the shortest value written, in 64ths
  int find_grid() const;

  friend class midi;
  friend class sheetMeasure;

 private:
  struct beam_line {
    float x0;
    float y0;  // outer edge of the primary beam at x0
    float slope;
  };

  struct reach {
    float top = std::numeric_limits<float>::max();
    float bottom = std::numeric_limits<float>::lowest();

    void add(float from, float to) {
      top = std::min(top, from);
      bottom = std::max(bottom, to);
    }
  };

  // anything above the treble stave that a measure number must clear
  struct label_obstacle {
    float x0;
    float x1;
    float top;
    float bottom;
    bool octave_line;
  };

  struct measure_label {
    int number;
    float x;
    float barline;
    bool first;
  };

  struct drawn_tie {
    float x0;
    float x1;
    float y;
    bool up;
  };

  struct open_tie {
    int note;
    float x;
    float y;
    bool up;
    bool outside;
    float flip_y;   // where the tie would start on the other side of the note
    int head_note;  // the note whose head the tie starts from
    float top;      // how far the tie may reach, short of an octave line at the sheet's edge
    float bottom;
  };

  struct note_onset {
    int note;
    int begin;
    int lead = -1;              // the note whose time it takes, in a chord played loosely or rolled
    int arpeggio = -1;          // the rolled chord it belongs to
    bool keeps_length = false;  // lasts as long as played, even with the time of another note
  };

  // notes changing quickly between two keys, written as the lower one
  struct trill {
    vector<int> notes;
    int main;
    int upper;
    int end;   // in ticks
    int next;  // the note it ends on, or -1
  };

  // a stretch of a note to write in one measure
  struct written_note {
    int note;
    int hand;
    int begin;
    int end;
    int arpeggio;
    bool tie_in;
    bool tie_out;
    int ring_end = 0;
    int trill = -1;
  };

  struct head_box {
    float x0;
    float x1;
    float y0;
    float y1;
    int note;
  };

  struct live_page {
    int first;  // the first measure it is for
    int shown;  // and the first one on it, which can be from the page before
  };

  // an 8va, 15ma, or 8vb line over consecutive measures of one stave
  struct octave_span {
    int stave;
    int octaves;
    float x0;
    float x1;
    float edge;     // furthest reach of the notes under the line
    float reach;    // furthest reach of the notes near its end, which the hook stops short of
    bool open_end;  // carries on past the page
  };

  // what the layout of a live measure came from
  struct layout_input {
    uint64_t played = 0;  // tells apart what decides which notes are written
    uint64_t looks = 0;   // and what else decides how they look
    vector<sheetNote> written;
    vector<tuplet> tuplets;
  };
  struct popped_measure {
    int index;
    double location;
    layout_input input;
    sheetMeasure layout;
    deque<sheetNote> notes;  // which the layout points into
  };

  // a dynamic mark on the page
  struct page_mark {
    float x;    // middle of its chord
    int level;  // as in dynamic_mark
    int slope;
    bool is_continued = false;  // whether its hairpin starts on an earlier page
  };

  uint64_t find_played_input(const midi& stream, int index) const;
  uint64_t find_looks_input(const midi& stream, int index) const;
  void lay_out_notes(measureController& measure);

  // lays out measures up to the end of the page with a measure
  void lay_out_page(midi& stream, int measure);
  // adds measures laid out since the last call to the pages of a file
  void extend_pages();
  void find_live_pages();
  // how wide the measures before one are
  float find_live_width(int measure);

  // draws all of the sheet aside from the playhead
  void draw_layer();
  void drawSheetPage();
  void draw_playhead();

  // what the sheet layer shows
  struct page_view {
    pair<int, int> measures = {0, 0};
    int width = 0;
    colorRGB paper;
    colorRGB ink;

    bool operator==(const page_view& other) const = default;
  };
  page_view drawn_page;

  vector<int> sheetPageSeparator;
  int paged_measures = 0;
  float last_page_width = 0;
  vector<live_page> live_pages;
  bool is_performance = false;  // played freely around the beat, not written on it
  bool two_tracks = false;      // without drums
  bool two_hands = false;       // each of two tracks holds what one hand plays
  int upper_track = 1;          // the right hand's
  vector<char> hands;           // of each note, when tracks don't tell
  vector<dynamic_mark> dynamics;
  vector<char> accented;  // whether each note is
  vector<sheetMeasure> displayMeasure;
  vector<layout_input> live_inputs;  // of each measure in live play
  deque<popped_measure> popped;      // a vector would copy the notes as it grows

  // per-frame scratch space, kept to avoid reallocating every frame
  vector<int> chord_x;
  vector<float> chord_top;
  vector<float> chord_bottom;
  vector<std::array<reach, part_count>> part_reach;  // of each part's notes and stems, without its ties
  vector<beam_line> beam_lines;
  vector<open_tie> open_ties;
  vector<drawn_tie> drawn_ties;
  vector<head_box> head_boxes;
  vector<head_box> accent_boxes;  // of the measure being drawn
  vector<label_obstacle> label_obstacles;
  vector<measure_label> measure_labels;
  vector<octave_span> octave_spans;
  vector<page_mark> page_marks;
  vector<float> barlines;
  float staff_end = 0;
  bool open_end = false;  // the staves run on past the last barline of the page

  struct playhead_stop {
    double time;
    float x;
  };
  vector<playhead_stop> playhead_stops;
  // eased in live play, negative without an earlier position
  float live_playhead = -1;

  // only keeps stops after the last one
  void add_playhead_stop(double time, float x);
  float find_playhead_x();

  double to_64ths(const midi& stream, int ticks) const;
  int count_64ths(const midi& stream, int ticks) const;
  int find_measure_count(const midi& stream, const measureController& measure) const;
  bool is_quantized() const;
  void find_performance(const midi& stream);
  bool is_played() const;
  void find_tracks(const midi& stream);
  bool shares_register(const midi& stream) const;
  void split_hands(const midi& stream);
  void find_clefs(midi& stream);
  bool is_by_hand() const;  // each hand has a stave
  double find_64th_time(const midi& stream, const measureController& measure) const;
  double find_overhang(const midi& stream, const measureController& measure) const;
  int find_hand(const note& n) const;
  void cut_held_notes(midi& stream, const vector<int>& tied, int first_note) const;
  void place_onsets(measureController& measure, vector<note_onset>& onsets) const;
  int fit_end(const measureController& measure, const vector<note_onset>& onsets, int hand, int begin,
              int end, double real_end) const;
  int round_end(const measureController& measure, const vector<note_onset>& onsets, int hand, int begin,
                int end, double real_end) const;
  void write_note(measureController& measure, const written_note& w) const;
  int find_note_begin(const midi& stream, const measureController& measure, const note& n) const;
  int find_note_end(const midi& stream, const note& n) const;
  static int find_natural_y(int key);  // staff position of a key, counting a black one with the key under it
  static int find_clef_shift(int stave, int clef);
  static bool is_usual_clef(int stave, int clef);
  int find_line(const measureController& measure, const sheetNote* n, int stave) const;
  int find_ledger_count(int sheet_y, int stave) const;
  int find_ledger_cost(int sheet_y, int stave) const;
  int find_octave_y(int sheet_y, int stave, int octave) const;
  void find_octaves(sheetMeasure& dm, int stave, int prev, vector<int>& state) const;
  bool is_under_line(const sheetMeasure& dm, int first, int last, int part) const;
  float find_stem_edge(const sheetMeasure& dm, int first, int last, int part, bool top) const;
  int find_first_octaves(const sheetMeasure& dm, int stave) const;
  int find_value_count(double count) const;
  int find_raw_value_count(double count) const;
  void find_rolls(vector<note_onset>& onsets) const;
  bool is_grace_length(int idx) const;
  bool is_grace_time(const note& n, double time) const;
  bool is_grace_step(int idx, int next) const;
  int find_next_struck(int idx) const;
  int find_prev_struck(int idx) const;
  int count_quick_before(int idx) const;
  int find_grace_main(int idx) const;
  vector<int> follow_trill(const vector<int>& order, int first, int second, double longest) const;
  vector<trill> find_trills(const measureController& measure) const;
  void build_display_notes(measureController& measure);
  void assign_staves_by_pitch(sheetMeasure& dm) const;
  void assign_staves_by_hand(sheetMeasure& dm) const;
  sheetMeasure layout_measure(measureController& measure, const std::array<bool, 2>& one_voice, int (&crowded)[2]);
  void place_rests(sheetMeasure& dm);
  float find_other_voice_bound(const sheetMeasure& dm, int first, int last, int part, int dir);
  bool clears_other_voice(const sheetMeasure& dm, int first, int last, int part, int dir, int lo, int hi, float len);
  void keep_in_sheet(sheetMeasure& dm);
  void separate_staves(sheetMeasure& dm, int (&crowded)[2]);
  void avoid_ties(sheetMeasure& dm);
  float find_sheet_top() const;
  float find_sheet_bottom() const;
  int place_accidentals(vector<sheetNote*>& marked);
  int step_past_accidentals(vector<sheetNote*> (&marked)[2], const int (&marks_left)[2]);
  bool shares_head(const sheetMeasure& dm, int ch, int stave) const;
  void find_chord_widths(sheetMeasure& dm);
  void find_spacing(sheetMeasure& dm);
  int find_measure_fixed(int measureNum, bool includeSig);
  float find_content_width(const sheetMeasure& dm, float scale);

  void draw_measure(const sheetMeasure& dm, int measure_x, int measure_end);
  void add_obstacle(float x0, float x1, float top, float bottom, bool octave_line = false);
  float find_label_y(float x, float width, float ink_top, float ink_bottom, float y) const;
  void place_measure_labels();
  void draw_rest(int type, int stave, float x, int shift = 0);
  int find_rest_y(int type, int stave, int shift = 0);
  float find_rest_extent(int type, bool below);
  void draw_oob_markers(const sheetMeasure& dm, int ch);
  int get_rest_symbol(const int noteType);
  int find_acc_height(const int symbol);
  int find_acc_depth(const int symbol);
  void draw_group_shapes(const sheetMeasure& dm, int ch, int part, int measure_x);
  std::optional<float> find_staccato_y(const sheetMeasure& dm, int ch, int part);
  void draw_staccato(const sheetMeasure& dm, int ch, int part);
  void draw_accents(const sheetMeasure& dm, int ch);
  reach find_reach(const sheetMeasure& dm, int ch, int part);  // of its notes, stems, and rests
  void draw_group_glyphs(const sheetMeasure& dm, int ch, int part);
  int find_head_x(const stem_group& g, const sheetNote* n, int anchor);
  int find_flag_y(const stem_group& g, int stave, float top, float bottom);
  int find_dot_x(const sheetMeasure& dm, int ch, int part, const sheetNote* n);
  int find_dot_row(const sheetMeasure& dm, int part, int sheet_y) const;
  int find_dots_width(int dots);
  void draw_tuplet_mark(const sheetMeasure& dm, const tuplet_mark& mark);
  void draw_ledger_lines(const sheetMeasure& dm, int ch, int part, int anchor);
  void draw_beam(const sheetMeasure& dm, int b);
  void draw_tie(float x0, float x1, float y, bool up, float flip_y, int start_note, int end_note, float top,
                float bottom);
  float find_tie_edge(const sheetNote* n, bool top) const;
  float find_tie_arc(float t, float shoulder) const;
  std::array<float, 2> find_line_shifts(float top, float bottom) const;
  bool tie_hits_heads(float x0, float x1, float y, bool up, float height, float shoulder, float thickness,
                      int start_note, int end_note) const;
  beam_line find_beam_line(const sheetMeasure& dm, const beam_group& beam);
  float find_stem_x(int anchor, int dir) const;
  int stem_anchor(const sheetMeasure& dm, const beam_group& beam, int ch) const;
  void draw_flags(float x, float tip, int count, bool down, float scale = 1.0f);
  int find_grace_width(const sheetNote* g);
  void draw_graces(const sheetMeasure& dm, int ch, bool glyphs);
  void draw_arpeggios(const sheetMeasure& dm, int ch);
  void draw_trills(const sheetMeasure& dm, int ch);
  void add_octave_span(const sheetMeasure& dm, int stave, int& open, int measure_end);
  void draw_octave_line(const octave_span& span);

  void read_dynamics(const midi& stream);
  // brings the velocities of accented notes to the level around them, and returns whether there are any
  bool read_accents(const midi& stream, const vector<int>& order, vector<int>& velocities);
  void place_dynamics(sheetMeasure& dm) const;
  void add_page_marks(const sheetMeasure& dm);
  // fits marks and hairpins between what the page has, from its first to its last measure
  void draw_dynamics(int first_measure, int last_measure, float begin, float end);
  // draws some page marks at one height, clear of what is left of taken, and returns where they end
  float draw_dynamic_line(const ink_map& ink, int from, int to, float taken, float end, bool ends_on_page);

  void drawTimeSignature(const timeSig& time, int x);
  void drawKeySignature(const keySig& key, int x, const std::array<int, 2>& clefs);
  // draws the signatures at the start of a measure when visible, and finds their width
  int draw_signatures(const measureController& measure, int x, bool page_start, bool visible);
  bool starts_clef(const sheetMeasure& dm, int stave, int ch) const;
  void draw_clefs(const std::array<int, 2>& clefs);
  void draw_small_clef(int clef, int stave, int x);
  // the measure after this one when a stave changes clef between them
  const measureController* find_clef_change(int measure) const;
  std::array<int, 2> find_end_clefs(const sheetMeasure& dm) const;

  int getKeyWidth(const keySig& key);
  int getTimeWidth(const timeSig& time);
  int getSymbolWidth(const int symbol);
  int getSymbolWidth(const int flagType, const int dir);
  static int getSymbolType(const int noteType);
  int getAccType(const int accType);

  void findKeyData(const keySig& key, int& symbol, int& prevAcc, int& prevType);
  int findTimePartWidth(const int part);
  int findStaveY(int sheetY, int stave) const;
  float findMeasureWidth(int measureNum, bool includeSig = false, float scale = natural_scale);
  pair<int, int> findSheetPageLimit(int measureNum) const;

  static constexpr pair<int, int> getStaveRenderLimit() {
    return make_pair(staveFlagLimitMap[0][0], staveFlagLimitMap[1][0]);
  }
  static constexpr int key_glyph_rise = 80;  // from the top line of a stave to the top of a sign on it
  static constexpr int sharpHash[7] = {1, 4, 0, 3, 6, 2, 5};
  static constexpr int sharpSpacing[7] = {0, 1, 0, 2, 4, 4, 5};
  static constexpr int sharpY[7] = {-1, -1, -2, -2, 0, -1, -1};

  static constexpr int flatHash[7] = {5, 2, 6, 3, 7, 4, 8};
  static constexpr int flatSpacing[7] = {0, 0, 0, 1, 1, 2, 2};
  static constexpr int flatY[7] = {0, -1, 0, -2, 0, -1, 0};

  // padding for thin "1" doesnt' work on second "1" (i.e. 11, 21, etc)
  // or singular "1"
  static constexpr int time_one_pad = 2;  // a one stands closer to the digit after it
  static constexpr int timeWidths[10] = {16, 14, 15, 15, 18, 15, 16, 15, 16, 16};

  static constexpr int sharpWidths[8] = {0, 10, 21, 30, 42, 54, 64, 75};
  static constexpr int flatWidths[8] = {0, 8, 18, 28, 39, 49, 60, 70};
  static constexpr int fSize = 157;
  static constexpr int accConstSpacing = 10;
  static constexpr int accMax = 7;

  static constexpr int oobWidth = 16;

  static constexpr int stemWidth = 2;
  static constexpr int dotSpacing = 5;
  static constexpr int dot_gap = 3;  // between the dots of a note with more than one
  static constexpr int accSpacing = 4;
  static constexpr int sigSpacing = 4;
  static constexpr int endSpacing = 4;

  // engraving metrics, measured from leland at fSize (one staff space is ~9.75px)
  static constexpr int glyph_baseline = 78;  // font ascent, so glyph origins land on y
  static constexpr float head_width_exact = 12.68f;
  static constexpr float stem_attach = 1.6f;  // stems start slightly past the notehead center
  static constexpr int stem_len = 34;
  static constexpr int stem_min_len = 24;  // how short a voice's stem may get to keep clear of the other stave
  static constexpr int stem_edge_len = 18;              // and to keep clear of an octave line
  static constexpr int flag_extra[4] = {0, 4, 11, 17};  // extra stem for 8th to 64th flags
  static constexpr float flag_step = 6.5f;               // between stacked flags
  static constexpr float flag_scale_single = 0.75f;      // flag tails end about a space above the note to clear dots
  static constexpr float flag_scale_stacked = 0.62f;
  static constexpr int beam_stem_len = 30;  // nearest notehead to the outer beam edge
  static constexpr int beam_min_len = 16;   // how short a beamed stem may get to keep clear of the other stave
  static constexpr float beam_thickness = 4.0f;
  static constexpr float beam_step = 6.5f;
  static constexpr float beam_max_slope = 0.25f;
  static constexpr float beam_max_rise = 10.0f;
  static constexpr float beamlet_width = 10.0f;
  static constexpr int ledger_ext = 3;
  static constexpr int acc_gap = 1;  // between columns of accidentals
  static constexpr float head_half = 6.0f;
  static constexpr float clef_x = 40.0f;  // treble clef as placed by drawSheet
  static constexpr float clef_width = 25.0f;
  static constexpr float clef_height = 43.0f;  // above the g line
  static constexpr float marker_width = 9.0f;
  static constexpr float marker_height = 6.0f;
  static constexpr float marker_gap = 3.0f;
  static constexpr float sheet_margin = 2.0f;  // stems turning around must stay this far inside the sheet
  static constexpr float label_pad = 2.0f;
  static constexpr int label_size = 14;
  static constexpr float label_slide = 12.0f;       // furthest a measure number moves right of its spot
  static constexpr float label_slide_back = 12.0f;  // extra room over the signatures on a page's first measure
  static constexpr int tie_offset = 4;
  static constexpr int tie_outside_offset = 7;  // clear of the notehead when tying around it
  static constexpr float tie_min_height = 3.0f;
  static constexpr float tie_max_height = 12.0f;
  static constexpr float tie_min_len = 8.0f;
  static constexpr float tie_merge_gap = 24.0f;      // ties into the same head starting this close are drawn once
  static constexpr float tie_head_clearance = 2.0f;  // room a tie keeps from noteheads it passes
  static constexpr float tie_end_width = 0.5f;
  static constexpr float tie_line_clearance = 2.0f;  // room between the middle of a tie and a stave line
  static constexpr float tie_line_give = 0.4f;       // most of its height a tie gains or loses for that
  static constexpr int tie_tolerance = 2;  // overhang in 64ths that is clipped instead of tied
  static constexpr double legato_overlap = 0.08 * UNIT_TPS;  // and in played music
  static constexpr double held_ratio = 1.4;  // least length of a held note against the time to the next
  static constexpr double value_tolerance = 0.125;  // relative error allowed when snapping to one value
  static constexpr float natural_scale = 26.0f;  // width of a quarter note when nothing is stretched
  static constexpr float max_scale = natural_scale * 1.75f;  // stretch limit, so short pages stay ragged
  static constexpr float lead_pad = 10.0f;  // after the barline, before the first chord
  static constexpr int trail_pad = 6;  // after the last chord, before the barline
  static constexpr int chord_gap = 3;  // between the extents of neighbouring chords
  static constexpr int min_unit = 4 * unit_64th;      // shortest gap that sets a measure's spacing
  static constexpr int live_unit = 8 * unit_64th;     // fixed spacing reference for live measures
  static constexpr float stave_clearance = 6.0f;      // closest a treble and bass stem may come between staves
  static constexpr float rest_clearance = 3.0f;  // between a voice's rest and the other voice's noteheads
  static constexpr float block_rest_clearance =
      7.0f;  // and a whole or half rest, which can be taken for part of one
  static constexpr float staccato_room = 8.0f;   // more for a staccato dot
  static constexpr int rest_shift_max = 6;       // furthest a rest moves past the other voice, in spaces
  static constexpr int rest_edge_room = 10;      // least distance from a rest to the edge of the sheet
  static constexpr int voice_cross_gap = 4;      // extra room between the stems of crossing voices
  static constexpr int small_clef_width = 19;
  static constexpr int stray_ledgers = 3;  // ledger lines into the gap that send a note to the other stave
  static constexpr int far_stray_ledgers = 5;    // or when the other hand is an octave or more away
  static constexpr int absorb_top = 1;           // highest sheetY a low treble part may have to move to the bass
  static constexpr int absorb_gap = 8;           // least distance to the treble notes over it, past an octave
  static constexpr int absorb_near = 4;          // and to those just before or after it
  static constexpr double strike_spread =
      0.018 * UNIT_TPS;  // how far notes are usually played from their place
  static constexpr double early_max_time =
      0.03 * UNIT_TPS;                                   // most time a note is played ahead of its barline
  static constexpr double early_max_count = 3;           // and most 64ths
  static constexpr double roll_step = 0.07 * UNIT_TPS;   // most time between notes struck as one chord
  static constexpr double played_roll_step = 0.085 * UNIT_TPS;  // or when played
  static constexpr double roll_span = 0.4 * UNIT_TPS;    // most time from first to last
  static constexpr double roll_hold = 0.1 * UNIT_TPS;    // least time they ring together after the last
  static constexpr double roll_min_spread = 0.06 * UNIT_TPS;  // least spread heard as a roll
  static constexpr double roll_min_step = 0.012 * UNIT_TPS;   // closer notes are struck together
  static constexpr double chord_spread =
      0.045 * UNIT_TPS;  // most spread of a chord that is only played loosely
  static constexpr double chord_spread_wide = 0.065 * UNIT_TPS;  // or of one with many notes
  static constexpr double chord_step = 0.03 * UNIT_TPS;          // and most between those
  static constexpr double played_spread_wide = 0.09 * UNIT_TPS;  // or of one played with four notes or more
  static constexpr double chord_spread_far = 0.08 * UNIT_TPS;  // or of one landing within a 32nd
  static constexpr double hand_spread = 0.1 * UNIT_TPS;        // or between both hands
  static constexpr double grace_max_units = 1.75;     // longest grace note, in 64ths
  static constexpr double grace_max_played = 2.4;     // and longest played, up to the next
  static constexpr double grace_max_time = 0.09 * UNIT_TPS;   // and in time
  static constexpr double grace_min_lead = 0.004 * UNIT_TPS;  // closer notes are struck together
  static constexpr double grace_join = 0.04 * UNIT_TPS;       // most silence between a grace note and the next
  static constexpr double grace_max_lead = 0.25 * UNIT_TPS;   // most time from a grace note to the next
  static constexpr int grace_max_count = 3;    // longer runs of short notes are written out
  static constexpr int grace_main_ratio = 3;   // the note led into lasts at least this many times as long
  static constexpr double trill_min_time = 0.03 * UNIT_TPS;   // usually between two notes of a trill
  static constexpr double trill_max_time = 0.115 * UNIT_TPS;  // and at most
  static constexpr double trill_max_units = 2.8;              // and in 64ths
  static constexpr int trill_min_count = 5;
  static constexpr int grace_size = 102;       // font size of grace notes, about two thirds of the rest
  static constexpr int grace_gap = 2;          // after each grace note
  static constexpr int grace_acc_gap = 1;      // between a grace note and its accidental
  static constexpr int grace_lead = 3;         // between the grace notes and their chord
  static constexpr float grace_stem_len = 21.0f;
  static constexpr float grace_beam_thickness = 2.6f;
  static constexpr float grace_beam_step = 4.2f;
  static constexpr float grace_beam_slope = 0.2f;
  static constexpr float glyph_unit = head_width_exact / 325.0f;  // pixels per font unit
  static constexpr float arpeggio_gap = 3.0f;  // between the wavy line and the accidentals or noteheads
  static constexpr float arpeggio_width = 164 * glyph_unit;    // of leland's wiggle segment, turned upright
  static constexpr float arpeggio_segment = 220 * glyph_unit;  // its length
  static constexpr float arpeggio_ext = 3.0f;  // past the outer noteheads
  static constexpr int octave_free_ledgers = 2;       // ledger lines that read as well as none
  static constexpr int octave_easy_ledgers = 4;       // and those still easy to read
  static constexpr int octave_oob_cost = 8;           // ledger lines a note too far off the stave to draw counts as
  static constexpr int octave_most = 2;               // furthest a line moves notes
  static constexpr float octave_start_cost[2] = {
      12.0f, 16.0f};                                  // ledger lines a line of each stave must save to start
  static constexpr float octave_stop_cost = 3.0f;     // and to stop, so lines run on over short gaps
  static constexpr float octave_held_cost = 10.0f;    // and to do either while a tied note stays as it was
  static constexpr float octave_hidden_cost = 64.0f;  // for a note too far off to draw
  static constexpr float octave_note_cost[octave_most + 1] = {
      0, 0.3f, 4.1f};  // for each note moved so far, so notes near the stave stay put
  static constexpr int octave_line_reach = 3;         // steps a line needs at the edge of the sheet
  static constexpr float octave_edge_cost = 16.0f;    // for a note that leaves its line less
  static constexpr float octave_far_cost = 20.0f;     // for each note moved too far past the other side
  static constexpr int octave_far_side = 2;           // most ledger lines a note may need past the other side
  static constexpr int octave_size = 118;        // font size of the 8va and 8vb text
  static constexpr float octave_text_height = 11.7f;
  static constexpr int octave_line_y = 16;       // sheetY of the text's middle above the treble, mirrored below the bass
  static constexpr float octave_pad = 4.0f;      // between the line and the notes under it
  static constexpr float octave_hook = 7.0f;
  static constexpr float octave_hook_window = 24.0f;  // chords this near the end of a line limit its hook
  static constexpr float octave_room = octave_text_height + octave_pad;  // kept free at the sheet's edge under a line
  static constexpr float octave_tie_room = octave_text_height / 2 + 3.0f;  // by ties, which only meet its dashes
  static constexpr float trill_pad = 4.0f;  // between a note and its trill sign
  static constexpr int trill_acc_gap = 2;
  static constexpr float accent_pad = 3.0f;       // between a note and its accent
  static constexpr float accent_tie_room = 5.0f;  // more where a tie starts or ends under one
  static constexpr int tuplet_size = 118;                                  // font size of tuplet numbers
  static constexpr float tuplet_text_height = 10.6f;
  static constexpr float tuplet_pad = 3.0f;  // between a tuplet's notes and its number or bracket
  static constexpr float tuplet_gap = 2.5f;  // either side of the number in a bracket
  static constexpr float tuplet_hook = 5.0f;
  static constexpr float tuplet_max_slope = 0.12f;
  static constexpr int dynamic_size = 130;     // font size of dynamic marks
  static constexpr float dynamic_pad = 2.0f;   // room around them
  static constexpr int dynamic_slide = 26;     // furthest one moves sideways from its chord
  static constexpr float dynamic_slide_cost = 0.6f;   // for each pixel of that
  static constexpr float dynamic_drop_cost = 0.4f;    // for each pixel up or down
  static constexpr float dynamic_under_cost = 30.0f;  // for marks under both staves
  static constexpr float dynamic_ink_cost = 3.0f;     // for each pixel drawn over
  static constexpr float hairpin_ink_cost = 0.5f;
  static constexpr float hairpin_gap = 4.0f;   // between a hairpin and the marks at its ends
  static constexpr float hairpin_half = 5.0f;  // half its height at the open end
  static constexpr float hairpin_cut = 0.4f;   // share of that where a page break cuts its narrow end
  static constexpr float hairpin_rise = 4.0f;  // middle of a hairpin and small letters over their baseline
  static constexpr float hairpin_min_len = 8.0f;
  static constexpr float octave_dash = 4.0f;
  static constexpr float octave_dash_gap = 3.0f;

  static constexpr bool debug_layout = false;

  // order: 0, 4, 8, 16, 32, 64
  // limit is the sheetY that causes clipping when facing up
  // first value is the overall limit (above/below will not be rendered)
  static constexpr int staveFlagLimitMap[2][6] = {
      {21, 18, 18, 18, 17, 15},
      {-21, -18, -18, -18, -15, -15},
  };
};
