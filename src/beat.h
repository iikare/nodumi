#pragma once

#include <array>
#include <limits>
#include <utility>
#include <vector>

using std::vector;

struct beat_options {
  // cost of an onset on each level of the beat, from the beat itself to its 32nds
  std::array<double, 6> on = {0.23, 0.73, 1.7, 2.8, 2.8, 4.0};
  double on_triplet = 1;  // of one on a third of a beat soon after another
  // of one after beats in thirds, on the first third, the second, and the second alone
  std::array<double, 3> on_more = {1, 0.35, 0};
  double most_thirds = 3;   // onsets on a third in a row until it costs only that
  double repeat = 0.5;      // less for each when notes repeat every three
  double repeat_start = 1;  // and for the first beat in thirds
  double most_repeats = 6;  // onsets from before notes clearly repeat that count too
  double rival = 3;         // cost over the best guess of one that keeps beats from settling
  double rival_beats = 10;  // and for how many beats at most
  // cost of passing a beat, its half, and its quarters without an onset
  std::array<double, 3> off = {1.4, 0.65, 0.15};
  double max_off = 2.25;
  double uneven = 0.5;        // for notes evenly spaced by lengths like a beat and a half
  double uneven_start = 3;    // and for the first two that far apart
  double recount = 1;         // for other beats than those kept
  double change = 2;          // cost over the best guess that the one shown can have
  double skip = 6.7;          // an onset kept off the grid
  double apart = 0.1;         // seconds after the one before from which that counts in full
  double skip_note = 1.5;     // and each further note struck with it
  double accent_note = 0.55;  // for each further note of a chord off the beat
  double accent_low = 1.2;    // and for a low note there
  double pause = 8;           // time standing still before a beat
  double stop = 4.5;          // and after a longer wait than any between the last notes
  double jitter = 0.018;      // seconds
  double drift = 0.065;       // change of tempo in a beat
  double steadiest = 0.12;    // least share of both for steady playing
  double steady_gain = 2;     // share of both over how far notes fall from their place
  double steady_rate = 0.07;
  double usual = 0.63;       // seconds in a usual beat
  double spread = 0.3;       // octaves of tempo around it
  double tempo = 0.8;        // cost per second of a tempo that far off
  double chord = 0.045;      // seconds between notes struck together
  double trill = 0.115;      // and most between those of a trill
  double finer = 1;          // for an onset finer than the grid
  double tremolo_count = 5;  // notes before a tremolo is heard as one
};

// a time that a place in the beat is at, with straight lines between those next to each other
struct beat_mark {
  double beat;
  double time;
};

double find_mark_time(const vector<beat_mark>& marks, double beat);
double find_mark_beat(const vector<beat_mark>& marks, double time);

// how far notes at these beats are played behind the beat as a whole, or the usual lag unless clearly another
double find_lag(vector<double> beats, double usual = 0);

// how far behind the beat notes are played at a place
struct lag_mark {
  double beat;
  double lag;
};

// the lag along the way of notes that drift against the beat
struct lag_path {
  vector<lag_mark> marks;  // none if the notes keep to the beat
  double fit = 0;          // how well a note fits its place without the lag, 0 at best
  double range = 0;        // beats between the usual extremes of the lag

  double find_lag(double beat) const;
};

lag_path follow_lag(vector<double> beats);

// follows the beat of a whole recording, given the times and keys of its notes in order
vector<beat_mark> follow_recording(const vector<std::pair<double, int>>& notes, double end);

// follows the beat of live notes, keeping many guesses of the tempo and of where in the beat each note fell
class beat_tracker {
 public:
  explicit beat_tracker(const beat_options& options = {}) : opt(options) {}

  // the shortest value to write, in 64ths
  void set_grid(int value) { grid = value; }
  // times are in seconds, and only ever go up
  void start(double time, double period = 0);
  void add_note(double time, int pitch);
  // takes in the notes added, before anything else is asked
  void update();

  // when each beat since the last one kept came or is expected, up to the first after a time and at least a
  // count
  vector<double> find_beats(double until, int least = 0) const;
  // beats between the last one kept and a time
  double find_position(double time) const;
  // whether a beat won't move anymore
  bool is_settled(int beat, double now);
  // whether a guess nearly as good as the best has no beat at a time, leaving out those only shifted from it
  bool has_rival(double time);
  // counts on from a beat
  void keep_beats(int beat);
  // seconds in a beat
  double find_period() const;
  // how far notes fall from their place, from a share of the usual up to all of it
  double find_looseness() const;
  const vector<beat_mark>& get_marks() const { return marks; }
  // whether the beat comes from notes
  bool is_following() const { return !after.empty(); }

 private:
  static constexpr int beat_parts = 24;

  struct step {
    int from;
    int pos;
    double time;
    double pause;  // seconds in a beat before time stood still ahead of it, otherwise 0
  };
  struct guess {
    int pos;        // of the last onset on the grid, in parts of a beat
    int gap;        // from the one before to it
    double time;    // and when it should have come
    double period;  // seconds in a beat, 0 when nothing is known of it
    double time_var;
    double shared_var;
    double period_var;
    double cost;
    double pause;
    double looseness;  // how far notes fall from their place, 1 if as usual
    int thirds;        // onsets on a third of a beat in a row
    int new_thirds;    // and since notes last clearly repeated
    int path;
    int from;  // the path it goes on from
    long long key;
  };
  struct rank {
    long long key;
    double cost;
    int idx;  // of its guess
  };

  static int find_level(int pos);
  bool is_finer(int pos) const;
  // whether a note right before the last chord is next to one of it, as a grace note is
  bool is_led_into() const;
  double find_off_cost(int from, int to) const;
  double find_tempo_cost(double period) const;
  double find_loose_share(const guess& g) const;
  double find_place_cost(int from, int pos, int gap, int thirds) const;
  // how much more the last notes repeat every three than every two or four, from -1 to 1
  double find_threes() const;
  // how much longer than any between the last notes the wait for the last chord was, from 0 to 1
  double find_longer_wait() const;
  // whether a note goes back to the key before the last, next to it
  bool is_trilled(double time, int pitch) const;
  void take_in();
  void add_chord();
  void add_first();
  void find_first_steps(const guess& g);
  void find_steps(const guess& g);
  // the beat that time can stand still before until the chord
  int find_late_beat(const guess& g) const;
  void add_guess(const guess& g, int from);
  void prune();
  // puts the best of the guesses that go on as another did first, unless clearly behind
  void keep_reading(const guess& shown);
  vector<step> find_path(const guess& g) const;
  // where in time the beats of a guess are
  vector<beat_mark> find_marks(const vector<step>& path) const;
  double find_time(const guess& g, const vector<beat_mark>& from, double beat) const;
  double find_beat(const guess& g, const vector<beat_mark>& from, double time) const;

  beat_options opt;
  double begin = 0;      // time of the first beat counted
  bool kept = false;     // and whether it is settled
  double last_note = 0;  // time of the last note
  bool stale = false;    // whether notes are still to be taken in
  double chord_time = 0;
  int chord_size = 0;
  bool chord_low = false;  // has a note well below those before it
  int chord_top = 0;
  bool rolls = false;  // whether each note is above the last
  double mean_pitch = 0;
  struct recent_note {
    double time = std::numeric_limits<double>::lowest();
    int pitch = 0;
  };
  std::array<recent_note, 24> recent;
  int grid = 1;
  size_t recent_count = 0;
  struct chord {
    double time;
    int low;
    int size;
  };
  static constexpr int most_chords = 17;
  vector<chord> chords;  // the last ones
  double threes = 0;
  double wait = 0;  // from the chord before the last to it
  double longer_wait = 0;
  double last_period = 0;

  double best_cost = 0;

  // guesses before the last chord and after it
  vector<guess> before;
  vector<guess> after;
  // kept between chords to reuse their memory
  vector<rank> ranks;
  vector<guess> pruned;
  vector<step> steps;
  size_t steps_before = 0;
  vector<beat_mark> marks;  // of the best guess
  bool marks_stale = false;
};
