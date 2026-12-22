#pragma once

#include <array>
#include <vector>

using std::vector;

struct beat_options {
  // cost of an onset on each level of the beat, from the beat itself to its 32nds
  std::array<double, 6> on = {0.23, 0.73, 1.7, 2.6, 2.8, 4.0};
  // cost of passing a beat, its half, and its quarters without an onset
  std::array<double, 3> off = {1.4, 0.65, 0.15};
  double max_off = 2.25;
  double skip = 6.7;         // an onset kept off the grid
  double skip_note = 1.5;    // and each further note struck with it
  double accent_note = 0.7;  // for each further note of a chord off the beat
  double accent_low = 1.2;   // and for a low note there
  double pause = 6;          // time standing still before a beat
  double jitter = 0.018;     // seconds
  double drift = 0.065;      // change of tempo in a beat
  double usual = 0.63;       // seconds in a usual beat
  double spread = 0.3;       // octaves of tempo around it
  double tempo = 0.8;        // cost per second of a tempo that far off
  double chord = 0.045;      // seconds between notes struck together
};

// follows the beat of live notes, keeping many guesses of the tempo and of where in the beat each note fell
class beat_tracker {
 public:
  explicit beat_tracker(const beat_options& options = {}) : opt(options) {}

  // times are in seconds, and only ever go up
  void start(double time, double period = 0);
  void add_note(double time, int pitch);

  // when each beat since the last one kept came or is expected, up to the first after a time and at least a
  // count
  vector<double> find_beats(double until, int least = 0) const;
  // beats between the last one kept and a time
  double find_position(double time) const;
  // whether a beat won't move anymore
  bool is_settled(int beat, double now) const;
  // counts on from a beat
  void keep_beats(int beat);
  // seconds in a beat
  double find_period() const;
  // whether the beat comes from notes
  bool is_following() const { return !after.empty(); }

 private:
  static constexpr int beat_parts = 24;

  struct step {
    int from;
    int pos;
    double time;
  };
  struct guess {
    int pos;        // of the last onset on the grid, in parts of a beat
    double time;    // and when it should have come
    double period;  // seconds in a beat, 0 when nothing is known of it
    double time_var;
    double shared_var;
    double period_var;
    double cost;
    int path;
  };

  struct mark {
    double beat;
    double time;
  };

  static int find_level(int pos);
  double find_off_cost(int from, int to) const;
  double find_tempo_cost(double period) const;
  double find_place_cost(int level) const;
  void add_chord();
  void add_first();
  void find_first_steps(const guess& g);
  void find_steps(const guess& g);
  void add_guess(const guess& g, int from);
  void prune();
  vector<step> find_path(const guess& g) const;
  // where in time the beats of a guess are
  vector<mark> find_marks(const guess& g) const;
  double find_time(const guess& g, const vector<mark>& from, double beat) const;
  double find_beat(const guess& g, const vector<mark>& from, double time) const;

  beat_options opt;
  double begin = 0;      // time of the first beat counted
  bool kept = false;     // and whether it is settled
  double last_note = 0;  // time of the last note
  double chord_time = 0;
  int chord_size = 0;
  bool chord_low = false;  // has a note well below those before it
  double mean_pitch = 0;
  double last_period = 0;

  // guesses before the last chord and after it
  vector<guess> before;
  vector<guess> after;
  vector<step> steps;
  size_t steps_before = 0;
  vector<mark> marks;  // of the best guess
};
