#pragma once

#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "beat.h"
#include "classifier.h"
#include "keys.h"
#include "log.h"
#include "meter.h"
#include "midi.h"
#include "midi_client.h"
#include "note.h"
#include "track_split.h"

using std::make_unique;
using std::string;
using std::unique_ptr;
using std::vector;

class midiInput {
 public:
  midiInput();

  void initClassifier();

  void openPort(int port, bool pauseEvent = false);
  void resetInput(bool keepPort = false);
  void update();
  void pauseInput();
  // opens the last port again
  void resumeInput();
  void terminate();
  bool lstm_enabled() { return classifier->enabled(); }
  // hands of every note of a prerecorded file, empty when the classifier can't be used
  vector<int> classify_file(const vector<note>& notes);

  int findKeySig() const;
  int find_tempo() const;

  int getNoteCount() { return noteCount; }
  vector<string> getPorts();
  // place of the chosen port in getPorts(), or -1
  int find_port();

  static constexpr const char* client_name = "nodumi input";

  midi noteStream;

 private:
  // reads one waiting message, and finds when it arrived within the frame
  bool read_message();
  void handle_message();
  void press_key(int key, int velocity);
  void release_key(int key);
  bool is_late_release(int key) const;
  void release_all();
  void set_pedal(int depth);
  void end_ring(int key);
  void updatePosition();
  int findNoteIndex(int key) const;

  // the measures around the present are set out again each frame until they can't change anymore
  bool is_set_out_due() const;
  void set_out_measures();
  // closes the open measures that won't change anymore
  void keep_measures();
  void add_measure(const vector<double>& beats, int meter);
  void add_measures(double until);
  void follow_tempo();
  void end_rest();
  int find_next_key();
  int find_open_tick() const;
  void find_live_bars();
  void start_bars(bool goes_on = false);
  // whether the notes so far are clear enough about bars, and a first key, to keep a measure
  bool are_bars_clear() const;
  bool use_classifier();
  void assign_hands();
  void add_to_track(int idx, int hand);
  void move_to_track(int idx, int hand);

  void resetStream();

  unique_ptr<RtMidiIn> midiIn;
  vector<unsigned char> msgQueue;
  int curPort;
  int noteCount;
  int numOn;
  int struck_held = -1;    // the last note struck while its key was held
  bool pedal_down = false;
  int pedal_depth = 0;
  vector<int> ringing;     // released notes that the pedal holds
  double event_time = 0;   // when the last message arrived
  double frame_begin = 0;  // time at the start of the frame
  int open_measure = 0;    // the first measure that can still change
  int open_note = 0;       // and its first note
  vector<int> open_ties;   // and those held into that measure
  vector<int> measure_keys;
  static constexpr int measure_beats = 4;
  beat_tracker tracker;
  vector<bar> live_bars;  // found so far, in beats from a tick and a note on
  int bar_tick = 0;
  int bar_note = 0;
  int bar_meter = measure_beats;  // beats in the measures before them
  bool bar_in_two = false;        // whether three beats are written as six eighths
  bool bar_goes_on = false;       // whether they follow those without a silence
  double bar_lead = 0;            // over any other bars
  bool resting = false;  // whether the last measure lasts until the next note
  bool notes_changed = false;
  static constexpr double never = std::numeric_limits<double>::max();
  double set_out_time = never;  // when open measures were last set out
  bool sheet_changed = false;   // since its pages were last found
  string port_name;
  vector<int> port_map;  // menu position to midi port, leaving out this app's own output

  key_tracker keys;
  int key_note = 0;  // the first not yet counted

  vector<int> unassigned;  // notes of this frame that still need a hand
  vector<int> undecided;   // notes with a first guess, decided again once the classifier can look ahead
  bool key_released = false;  // since hands were last found

  unique_ptr<inputClassifier> classifier;
  bool classifier_warmup = false;
  bool midi_model_tried = false;
};
