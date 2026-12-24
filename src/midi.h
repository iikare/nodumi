#pragma once

#include <algorithm>
#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <string>
#include <vector>

#include "../dpd/midifile/MidiFile.h"
#include "beat.h"
#include "color.h"
#include "line.h"
#include "log.h"
#include "measure.h"
#include "note.h"
#include "sheetctr.h"
#include "time_index.h"
#include "timekey.h"
#include "track.h"

using namespace smf;

using std::deque;
using std::pair;
using std::string;
using std::stringstream;
using std::vector;

// using std::function was disastrous
struct tickCmp {
  bool operator()(const pair<int, int>& a, const pair<int, int>& b) const { return a.first < b.first; }
};

struct itemStartCmp {
  bool operator()(const pair<int, int>& a, const pair<int, int>& b) const { return a.first < b.first; }
};

// false for anything but a readable midi file
bool read_midi(const string& bytes, MidiFile& result);

class midi {
 public:
  midi() {
    notes = {};
    message = {};
    lines = {};
    tempoMap = {};
    tracks = {};
    trackHeightMap = {};
    measureMap = {};
    timeSignatureMap = {};
    keySignatureMap = {};
    tickSet = {};
    itemStartSet = {};

    tracks.resize(2);

    velocityBounds = make_pair(127, 0);

    trackCount = 0;
    noteCount = 0;
    lastTime = 0;
    lastTick = 0;

    tpq = 48;
  }

  void clear();
  void load(MidiFile& midifile);

  // builds lines first if notes changed
  const vector<lineData>& getLines();
  // for a new, released, or moved note
  void drop_lines(int changed);
  int findMeasure(double offset) const;
  // index of the first measure at or after an offset
  unsigned int find_first_measure(double left) const;
  // indices of the measures whose numbers fit when they need some pixels between them
  const vector<unsigned int>& find_numbered_measures(double zoom, double spacing);

  // index ranges of the notes near a span of time, only for loaded files
  vector<pair<int, int>> find_notes(double left, double right) const { return note_times.find(left, right); }
  // first live note that can reach past an offset
  int find_first_live(double left);
  // first line that reaches past an offset, lines before it are all to its left
  unsigned int find_first_line(double left) const;

  int getMinTickLen() const { return tickNoteTransform[tickNoteTransformLen - 1] * tpq; }
  int getTrackCount() const { return trackCount; }
  int getNoteCount() const { return noteCount; }
  // whether division between hands applies to the file
  bool has_single_track() const { return single_track; }
  // whether measures follow the notes instead of the file
  bool is_recording() const { return !marks.empty(); }
  int getLastTick() const { return lastTick; }
  double getLastTime() const { return lastTime; }
  int getTPQ() const { return tpq; }
  int getTempo(double offset) const;
  // slowest and fastest, without rare ones in recordings
  pair<int, int> find_tempo_range() const;
  vector<trackController>& getTracks() { return tracks; }
  const set<pair<int, int>, tickCmp>& getTickSet() const { return tickSet; }

  void setNoteCount(int nc) { noteCount = nc; }
  void setTPQ(int new_tpq) { tpq = new_tpq; }

  vector<note> notes;
  vector<pair<double, vector<unsigned char>>> message;

  vector<lineData> lines;
  sheetController sheetData;
  deque<measureController> measureMap;

  vector<pair<int, double>> trackHeightMap;

  // min, max
  pair<int, int> velocityBounds;

  friend class midiInput;
  friend class trackController;

 private:
  vector<pair<double, int>> tempoMap;
  vector<trackController> tracks;
  vector<int> tickMap;
  vector<pair<double, timeSig>> timeSignatureMap;
  vector<pair<double, keySig>> keySignatureMap;

  set<pair<int, int>, tickCmp> tickSet;
  set<pair<int, int>, itemStartCmp> itemStartSet;

  void addTimeSignature(double position, const timeSig& timeSignature);

  void addKeySignature(double position, const keySig& keySignature);
  void linkKeySignatures();
  keySig eventToKeySignature(int keySigType, bool isMinor, int tick);
  void add_found_keys();

  // where in the file each note is struck, in beats
  vector<double> find_beats() const;
  // whether the notes ignore the beat of the file, as in a recording made without a click
  bool keeps_own_time(const lag_path& drift) const;
  void place_on_own_beat();
  // moves notes played ahead of or behind the beat of the file onto it
  void place_on_beat(const lag_path& drift);
  int to_own_tick(double seconds) const;

  void buildLineMap(double from = std::numeric_limits<double>::lowest());
  void build_time_index();
  void buildTickSet();
  void buildMessageMap(const MidiFile& mf);

  time_index note_times;
  time_index line_times;
  vector<double> live_ends;  // latest end up to each live note, before the first held one
  bool lines_stale = false;
  int first_stale = 0;  // note that can still change lines

  // kept between frames, and extended as live measures arrive
  vector<unsigned int> numbered_measures;
  size_t number_checked = 0;
  double number_zoom = 0;
  double number_spacing = 0;

  int trackCount;
  bool single_track = false;
  vector<beat_mark> marks;  // the beat found for a recording, in seconds
  int noteCount;

  double lastTime;
  int lastTick;
  int tpq;

  static constexpr double tickNoteTransform[13] = {
      8, 6, 4, 3, 2, 1.5, 1, 0.75, 0.5, 0.375, 0.25, 0.125, 0.0625,
  };
  static constexpr int tickNoteTransformLen = 13;
};
