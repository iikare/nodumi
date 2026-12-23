#include "beat.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>

namespace {
constexpr double fastest = 0.24;
constexpr double slowest = 1.7;
constexpr int max_guesses = 100;
constexpr double max_behind = 10;  // cost over the best guess
constexpr double settle_time = 0.15;
constexpr int off_grid = -2;
constexpr double farthest_beat = 0.15;  // that a guess can have a beat from one kept

double square(double x) { return x * x; }

int find_next(int pos, int step) {
  // the next multiple of a step
  return pos + step - (pos % step + step) % step;
}

bool is_even(int gap) {
  // a power of two times a beat or a third of one
  constexpr std::array<int, 3> parts = {3, 4, 8};
  return std::ranges::any_of(parts, [&](int part) {
    return gap % part == 0 && std::has_single_bit(static_cast<unsigned int>(gap / part));
  });
}

constexpr size_t least_lag_notes = 30;
constexpr int lag_parts = 256;         // of a beat
constexpr int most_lag = 25;           // parts
constexpr double most_written = 0.25;  // share of notes exactly in their place in a performance

int find_part(double beat) {
  return static_cast<int>(std::lround((beat - std::floor(beat)) * lag_parts)) % lag_parts;
}

// how well a note fits each part of a beat
std::array<double, lag_parts> find_part_fits() {
  constexpr double spread = 0.0375;  // beats notes fall around their place
  constexpr double chance = 0.01;
  constexpr std::array<std::pair<double, double>, 6> places = {
      {{0, 0.35}, {0.5, 0.25}, {0.25, 0.1}, {0.75, 0.1}, {1 / 3.0, 0.07}, {2 / 3.0, 0.07}}};
  std::array<double, lag_parts> fit = {};
  for (int i = 0; i < lag_parts; ++i) {
    double sum = chance;
    for (const auto& [place, weight] : places) {
      const double off = std::remainder(static_cast<double>(i) / lag_parts - place, 1.0) / spread;
      sum += weight * std::exp(-off * off / 2);
    }
    fit[i] = std::log(sum);
  }
  return fit;
}

// notes struck together count once
void drop_repeats(vector<double>& beats) {
  std::ranges::sort(beats);
  const auto same = std::ranges::unique(beats);
  beats.erase(same.begin(), same.end());
}

// share of notes written on the beat or halfway to the next
double find_written(const std::array<int, lag_parts>& played, int lag, size_t count) {
  constexpr double exact = 0.01;  // beats from its place a written note may be
  int written = 0;
  for (int i = 0; i < lag_parts; ++i) {
    const double off = std::remainder(static_cast<double>(i - lag) / lag_parts, 0.5);
    written += std::abs(off) < exact ? played[i] : 0;
  }
  return static_cast<double>(written) / count;
}
}  // namespace

double find_mark_time(const vector<beat_mark>& marks, double beat) {
  const auto next = std::ranges::lower_bound(marks, beat, {}, &beat_mark::beat);
  if (next == marks.begin() || next == marks.end()) {
    return next == marks.begin() ? marks.front().time : marks.back().time;
  }
  const beat_mark& last = *(next - 1);
  return last.time + (beat - last.beat) / (next->beat - last.beat) * (next->time - last.time);
}

double find_mark_beat(const vector<beat_mark>& marks, double time) {
  const auto next = std::ranges::lower_bound(marks, time, {}, &beat_mark::time);
  if (next == marks.begin() || next == marks.end()) {
    return next == marks.begin() ? marks.front().beat : marks.back().beat;
  }
  const beat_mark& last = *(next - 1);
  return last.beat + (time - last.time) / (next->time - last.time) * (next->beat - last.beat);
}

double find_lag(vector<double> beats, double usual) {
  constexpr int thirty_second = lag_parts / 8;
  constexpr int least_change = 3;  // parts
  constexpr double least_gain = 0.05;
  constexpr double least_far_gain = 0.25;
  constexpr double least_written = 0.05;

  drop_repeats(beats);
  if (beats.size() < least_lag_notes) {
    return usual;
  }
  const std::array<double, lag_parts> fit = find_part_fits();
  std::array<int, lag_parts> played = {};
  for (double beat : beats) {
    ++played[find_part(beat)];
  }
  const auto find_fit = [&](int lag) {
    double sum = 0;
    for (int i = 0; i < lag_parts; ++i) {
      sum += played[i] * fit[(i - lag + 2 * lag_parts) % lag_parts];
    }
    return sum / beats.size();
  };

  const int from = static_cast<int>(std::lround(usual * lag_parts));
  const auto find_best = [&](int reach) {
    int best = from;
    for (int lag = from - reach; lag <= from + reach; ++lag) {
      best = find_fit(lag) > find_fit(best) ? lag : best;
    }
    return best;
  };
  const double written = find_written(played, from, beats.size());

  // notes as good as never on the beat may be further from it
  const int furthest = find_best(lag_parts / 4);
  const int best = find_best(thirty_second);
  if (written < least_written && find_fit(furthest) - find_fit(find_best(most_lag)) > least_far_gain) {
    return static_cast<double>(furthest) / lag_parts;
  }
  if (std::abs(best - from) <= least_change || std::abs(best - from) > most_lag || written > most_written ||
      find_fit(best) - find_fit(from) <= least_gain) {
    return usual;
  }
  return static_cast<double>(best) / lag_parts;
}

lag_path follow_lag(vector<double> beats) {
  constexpr int step = 4;  // parts
  constexpr int lag_count = lag_parts / step;
  constexpr int middle = lag_count / 2;
  constexpr double change = 6;     // parts the lag usually changes by in a beat
  constexpr double start = 20;     // and those it usually starts at
  constexpr double most_wait = 8;  // beats without notes that let it change further
  constexpr double least_gain = 0.1;

  drop_repeats(beats);
  if (beats.size() < least_lag_notes) {
    return {};
  }
  const std::array<double, lag_parts> fit = find_part_fits();
  std::array<int, lag_parts> played = {};
  for (double beat : beats) {
    ++played[find_part(beat)];
  }
  double steady = std::numeric_limits<double>::lowest();
  for (int lag = -most_lag; lag <= most_lag; ++lag) {
    double sum = 0;
    for (int i = 0; i < lag_parts; ++i) {
      sum += played[i] * fit[(i - lag + lag_parts) % lag_parts];
    }
    steady = std::max(steady, sum);
  }
  if (find_written(played, 0, beats.size()) > most_written) {
    return {};
  }

  // the most likely lag at each beat with notes, given those before
  std::array<double, lag_count> cost = {};
  for (int i = 0; i < lag_count; ++i) {
    cost[i] = square((i - middle) * step / start) / 2;
  }
  vector<lag_mark> marks;
  vector<std::array<uint8_t, lag_count>> from;
  for (size_t first = 0; first < beats.size();) {
    const double beat = std::floor(beats[first]);
    size_t last = first;
    while (last < beats.size() && beats[last] < beat + 1) {
      ++last;
    }
    std::array<uint8_t, lag_count>& origin = from.emplace_back();
    if (!marks.empty()) {
      const double scale = square(step / change) / 2 / std::min(most_wait, beat + 0.5 - marks.back().beat);
      std::array<double, lag_count> next = {};
      for (int i = 0; i < lag_count; ++i) {
        next[i] = std::numeric_limits<double>::max();
        for (int j = 0; j < lag_count; ++j) {
          const double total = cost[j] + square(i - j) * scale;
          if (total < next[i]) {
            next[i] = total;
            origin[i] = j;
          }
        }
      }
      cost = next;
    }
    for (size_t k = first; k < last; ++k) {
      const int part = find_part(beats[k]);
      for (int i = 0; i < lag_count; ++i) {
        cost[i] -= fit[(part - (i - middle) * step + lag_parts) % lag_parts];
      }
    }
    marks.push_back({beat + 0.5, 0});
    first = last;
  }

  int best = std::ranges::min_element(cost) - cost.begin();
  const double fit_sum = -cost[best];
  if (fit_sum - steady <= least_gain * beats.size()) {
    return {};
  }
  for (size_t i = marks.size(); i-- > 0;) {
    marks[i].lag = static_cast<double>((best - middle) * step) / lag_parts;
    best = from[i][best];
  }
  vector<double> lags;
  for (const lag_mark& mark : marks) {
    lags.push_back(mark.lag);
  }
  std::ranges::sort(lags);
  const size_t edge = lags.size() / 20;
  return {marks, fit_sum / beats.size(), lags[lags.size() - 1 - edge] - lags[edge]};
}

double lag_path::find_lag(double beat) const {
  const auto next = std::ranges::lower_bound(marks, beat, {}, &lag_mark::beat);
  if (next == marks.begin() || next == marks.end()) {
    return marks.empty() ? 0 : next == marks.begin() ? marks.front().lag : marks.back().lag;
  }
  const lag_mark& last = *(next - 1);
  return last.lag + (beat - last.beat) / (next->beat - last.beat) * (next->lag - last.lag);
}

vector<beat_mark> follow_recording(const vector<std::pair<double, int>>& notes, double end) {
  // each part is decided once enough has followed it
  constexpr int part = 16;
  constexpr int sixteenth = 4;  // 64ths, and shorter notes speak for a faster beat
  beat_tracker tracker;
  tracker.set_grid(sixteenth);
  vector<beat_mark> marks;
  double begin = 0;
  const auto add_marks = [&](double until) {
    for (const beat_mark& m : tracker.get_marks()) {
      if (m.beat < until && (marks.empty() || begin + m.beat > marks.back().beat)) {
        marks.push_back({begin + m.beat, m.time});
      }
    }
  };
  constexpr size_t check_step = 32;
  for (size_t i = 0; i < notes.size(); ++i) {
    const auto& [time, key] = notes[i];
    tracker.add_note(time, key);
    if (i % check_step == 0) {
      tracker.update();
    }
    while (i % check_step == 0 && tracker.find_position(time) > 2 * part) {
      add_marks(part);
      tracker.keep_beats(part);
      begin += part;
    }
  }
  if (!notes.empty()) {
    tracker.update();
    const double last = tracker.find_position(end);
    add_marks(last);
    if (end > marks.back().time) {
      marks.push_back({begin + last, end});
    }
  }
  return marks;
}

void beat_tracker::start(double time, double period) {
  begin = time;
  kept = false;
  last_note = 0;
  stale = false;
  chord_time = 0;
  chord_size = 0;
  chord_low = false;
  recent.fill({});
  recent_count = 0;
  mean_pitch = 0;
  chords.clear();
  threes = 0;
  last_period = period;
  before.clear();
  after.clear();
  steps.clear();
  steps_before = 0;
  marks.clear();
  marks_stale = false;
}

int beat_tracker::find_level(int pos) {
  // beat, half, quarter, third, eighth, or sixth of a beat
  constexpr std::array<signed char, beat_parts> levels = {0, -1, -1, 4, 5, -1, 2, -1, 3, 4, -1, -1,
                                                          1, -1, -1, 4, 3, -1, 2, -1, 5, 4, -1, -1};
  const int part = pos % beat_parts;
  return levels[part < 0 ? part + beat_parts : part];
}

double beat_tracker::find_off_cost(int from, int to) const {
  // of everything passed between two positions
  constexpr int quarter = beat_parts / 4;
  constexpr std::array<int, 4> levels = {0, 2, 1, 2};
  double cost = 0;
  int pos = find_next(from, quarter);
  for (int i = (pos / quarter) & 3; pos < to && cost < opt.max_off; pos += quarter, i = (i + 1) & 3) {
    cost += opt.off[levels[i]];
  }
  return std::min(cost, opt.max_off);
}

double beat_tracker::find_tempo_cost(double period) const {
  return opt.tempo * square(std::log2(period / opt.usual) / opt.spread) / 2;
}

double beat_tracker::find_loose_share(const guess& g) const {
  // of the usual variance
  return std::clamp(opt.steady_gain * g.looseness, opt.steadiest, 1.0);
}

double beat_tracker::find_looseness() const {
  return after.empty() ? 1 : std::sqrt(find_loose_share(after.front()));
}

double beat_tracker::find_threes() const {
  constexpr int least = 6;
  constexpr int least_pairs = 3;
  constexpr double uneven = 0.3;  // share of the usual time between chords
  constexpr int near = 2;         // semitones
  const int count = chords.size();
  if (count < least) {
    return 0;
  }

  // only among chords evenly spaced up to the last one
  const double usual = (chords[count - 1].time - chords[count - least].time) / (least - 1);
  int first = count - 1;
  while (first > 0 && std::abs(chords[first].time - chords[first - 1].time - usual) <= uneven * usual) {
    --first;
  }
  if (first > count - least) {
    return 0;
  }

  const auto find_dir = [&](int i) {
    return (chords[i].low > chords[i - 1].low) - (chords[i].low < chords[i - 1].low);
  };
  const auto find_likeness = [&](int lag) {
    double sum = 0;
    int pairs = 0;
    for (int i = count - 1; i - lag > first; --i) {
      const chord& a = chords[i];
      const chord& b = chords[i - lag];
      sum += 0.3 * (std::abs(a.low - b.low) <= near) + 0.2 * ((a.size > 1) == (b.size > 1)) +
             0.5 * (find_dir(i) == find_dir(i - lag));
      ++pairs;
    }
    return pairs >= least_pairs ? sum / pairs : -1;
  };
  const double three = find_likeness(3);
  const double two = std::max({find_likeness(2), find_likeness(4), find_likeness(8)});
  return three < 0 || two < 0 ? 0 : std::clamp(2 * (three - two), -1.0, 1.0);
}

bool beat_tracker::is_led_into() const {
  constexpr int widest = 4;  // semitones
  const size_t count = std::min(recent_count, recent.size());
  for (size_t i = 0; i < count; ++i) {
    for (size_t j = 0; j < count; ++j) {
      const bool leads = recent[i].time < chord_time && chord_time - recent[i].time <= opt.apart;
      if (leads && recent[j].time >= chord_time && std::abs(recent[i].pitch - recent[j].pitch) <= widest) {
        return true;
      }
    }
  }
  return false;
}

bool beat_tracker::is_finer(int pos) const {
  constexpr std::array<int, 6> lengths = {16, 8, 4, 8, 2, 4};  // 64ths, without the tuplet
  return lengths[find_level(pos)] < grid;
}

double beat_tracker::find_place_cost(int from, int pos, int gap, int thirds) const {
  // chords and low notes are likelier on a beat, and triplets have more than one note off it
  constexpr int triplet = 3;
  constexpr int longest = 2 * beat_parts / 3;
  const int level = find_level(pos);
  if (level == 0) {
    return opt.on[0];
  }
  constexpr int most = 4;
  const double accent = opt.accent_note * (std::min(chord_size, most) - 1) + (chord_low ? opt.accent_low : 0);
  const bool again = level == triplet && pos - from <= longest && from % (beat_parts / 6) == 0 &&
                     from % (beat_parts / 2) != 0;
  double cost = again ? opt.on_triplet : opt.on[level];
  constexpr int third = beat_parts / 3;
  if (level == triplet && from % third == 0) {
    const bool more = gap == third;
    const bool on_beat = from % beat_parts == 0;
    if (more && (pos - from == third || (on_beat && pos - from <= longest))) {
      const double least = opt.on_more[!on_beat ? 1 : pos - from == third ? 0 : 2];
      cost += std::min(1.0, thirds / opt.most_thirds) * (least - cost);
    }
    cost -= (more ? opt.repeat : opt.repeat_start) * threes;
  }
  return cost + (level == 1 ? accent / 2 : accent);
}

bool beat_tracker::is_trilled(double time, int pitch) const {
  constexpr int trill_step = 2;  // semitones
  constexpr int tremolo_step = 12;
  constexpr int trill_count = 3;
  const size_t count = std::min(recent_count, recent.size());
  const auto find = [&](size_t back) -> const recent_note& {
    return recent[(recent_count - 1 - back) % recent.size()];
  };
  for (size_t first = 0; first < count && time - find(first).time <= opt.trill; ++first) {
    const int other = find(first).pitch;
    const int step = std::abs(other - pitch);
    if (step == 0 || step > tremolo_step || find(first).time >= time) {
      continue;
    }
    // how long the two keys have been changing
    int run = 2;
    double last = find(first).time;
    for (size_t back = first + 1; back < count && last - find(back).time <= opt.trill; ++back) {
      if (find(back).pitch == (run % 2 == 0 ? pitch : other) && find(back).time < last) {
        last = find(back).time;
        ++run;
      }
    }
    if (run >= (step <= trill_step ? trill_count : opt.tremolo_count)) {
      return true;
    }
  }
  return false;
}

void beat_tracker::add_note(double time, int pitch) {
  constexpr double longest_chord = 2.5;
  constexpr double longest_roll = 8;
  constexpr double longest_roll_step = 1.5;
  constexpr int least_roll_step = 3;  // semitones, past those of a scale
  constexpr double low_step = 9;
  constexpr double follow = 0.1;
  // only the first notes of a trill tell of the beat
  const bool trilled = is_trilled(time, pitch);
  recent[recent_count++ % recent.size()] = {time, pitch};
  if (trilled) {
    return;
  }
  const bool is_rolled = chord_size > 0 && rolls && pitch > chord_top;
  const double longest = (is_rolled ? longest_roll : longest_chord) * opt.chord;
  const double longest_step = is_rolled && pitch - chord_top >= least_roll_step ? longest_roll_step : 1;
  if (chord_size > 0 && time - last_note <= longest_step * opt.chord && time - chord_time <= longest) {
    // struck with the notes before it
    ++chord_size;
    rolls = is_rolled;
    chord_top = std::max(chord_top, pitch);
    chords.back().low = std::min(chords.back().low, pitch);
    ++chords.back().size;
  }
  else {
    take_in();
    before = after;
    steps_before = steps.size();
    chord_time = time;
    chord_size = 1;
    chord_low = false;
    chord_top = pitch;
    rolls = true;
    if (chords.size() >= most_chords) {
      chords.erase(chords.begin());
    }
    chords.push_back({time, pitch, 1});
  }
  mean_pitch = mean_pitch > 0 ? mean_pitch + follow * (pitch - mean_pitch) : pitch;
  chord_low = chord_low || pitch < mean_pitch - low_step;
  last_note = time;
  stale = true;
}

void beat_tracker::take_in() {
  if (stale) {
    add_chord();
    stale = false;
    marks_stale = true;
  }
}

void beat_tracker::update() {
  take_in();
  if (marks_stale) {
    marks = find_marks(find_path(after.front()));
    marks_stale = false;
  }
}

double beat_tracker::find_longer_wait() const {
  double longest = 0;
  for (size_t i = 1; i + 1 < chords.size(); ++i) {
    longest = std::max(longest, chords[i].time - chords[i - 1].time);
  }
  return longest > 0 ? std::clamp((wait / longest - 1) / 0.3, 0.0, 1.0) : 0;
}

void beat_tracker::add_chord() {
  threes = find_threes();
  wait = chords.size() > 1 ? chord_time - chords[chords.size() - 2].time : 0;
  longer_wait = find_longer_wait();
  const guess shown = after.empty() ? guess{} : after.front();
  after.clear();
  best_cost = std::numeric_limits<double>::max() / 2;
  steps.resize(steps_before);
  if (before.empty()) {
    add_first();
    prune();
    return;
  }
  for (const guess& g : before) {
    if (g.period > 0) {
      find_steps(g);
    }
    else {
      find_first_steps(g);
    }
  }
  if (after.empty()) {
    // too long since the last chord to tell the tempo
    guess g = before.front();
    g.pos = find_late_beat(g);
    g.time = chord_time;
    add_guess(g, g.path);
  }
  prune();
  keep_reading(shown);
}

void beat_tracker::add_first() {
  // a song can also start inside a beat
  constexpr std::pair<int, double> starts[] = {{0, 0.0}, {12, 3.0}, {18, 7.5}, {6, 7.5}, {8, 9.0}, {16, 9.0}};
  for (const auto& [pos, cost] : starts) {
    guess g{pos, 0, chord_time, 0, square(opt.jitter), 0, 0, cost, 0, 1, 0, 0, -1, -1, 0};
    add_guess(g, -1);
    if (last_period > 0) {
      // the tempo from before a rest likely goes on
      g.period = last_period;
      g.period_var = square(2 * opt.drift * last_period);
      g.cost = cost - 3;
      add_guess(g, -1);
    }
  }
}

void beat_tracker::add_guess(const guess& g, int from) {
  // those that already can't win are left out
  if (g.cost > best_cost + max_behind) {
    return;
  }
  best_cost = std::min(best_cost, g.cost);
  after.push_back(g);
  after.back().from = from;
}

void beat_tracker::find_first_steps(const guess& g) {
  // the second chord sets the tempo
  constexpr int longest = 8 * beat_parts;
  const double passed = chord_time - g.time;
  const double var = square(opt.jitter);
  for (int len = 1; len <= longest; ++len) {
    const int pos = g.pos + len;
    const int level = find_level(pos);
    const double beats = len / static_cast<double>(beat_parts);
    const double period = passed / beats;
    if (level < 0 || period < fastest || period > slowest) {
      continue;
    }
    guess n = g;
    n.pos = pos;
    n.gap = len;
    n.time = chord_time;
    n.period = period;
    n.time_var = var;
    n.shared_var = var / beats;
    n.period_var = 2 * var / square(beats);
    n.cost += (is_finer(pos) ? opt.finer : 0) + find_place_cost(g.pos, pos, 0, 0) +
              find_off_cost(g.pos, pos) + find_tempo_cost(period) * std::min(passed, 2.0) +
              (is_even(len) ? 0 : opt.uneven_start);
    add_guess(n, g.path);
  }
}

int beat_tracker::find_late_beat(const guess& g) const {
  const int next = find_next(g.pos, beat_parts);
  if (!kept || next > 0) {
    return next;
  }
  // beats without notes are already kept
  const double period = g.period > 0 ? g.period : find_period();
  const double passed = g.pos / static_cast<double>(beat_parts) + (chord_time - g.time) / period;
  return std::max(1, static_cast<int>(std::lround(passed))) * beat_parts;
}

void beat_tracker::find_steps(const guess& g) {
  constexpr double most_loose = 4;
  const double passed = chord_time - g.time;
  const double usual_noise = square(opt.jitter);
  const double loose = find_loose_share(g);
  const double noise = usual_noise * loose;
  const double usual_drift = square(opt.drift * g.period) * loose;
  const double tempo_cost = find_tempo_cost(g.period) * std::min(chord_time - steps[g.path].time, 2.0);

  // kept off the grid, as in a rolled chord or an ornament
  guess skipped = g;
  // one soon after another can be of a chord struck loosely
  const double apart = is_led_into() || chords.size() < 2 ? opt.apart : wait;
  const double share = std::clamp((apart - opt.chord) / (opt.apart - opt.chord), 0.0, 1.0);
  skipped.cost += share * (opt.skip + opt.skip_note * (chord_size - 1)) + tempo_cost;
  add_guess(skipped, off_grid);

  constexpr double farthest = 3.5;  // deviations from when a position is expected
  const double far_beats = passed / g.period;
  const double far_var = g.time_var + 2 * far_beats * g.shared_var + square(far_beats) * g.period_var +
                         usual_drift * std::max(far_beats, 0.0) + noise;
  const double window = farthest * std::sqrt(far_var) / g.period;
  const int first =
      std::max(g.pos + 1, g.pos + static_cast<int>(std::floor((far_beats - window) * beat_parts)));
  const int last = g.pos + static_cast<int>(std::ceil((far_beats + window) * beat_parts));
  for (int pos = first; pos <= last; ++pos) {
    const int level = find_level(pos);
    if (level < 0) {
      continue;
    }
    const int gap = pos - g.pos;
    const double least = g.cost + (is_finer(pos) ? opt.finer : 0) +
                         find_place_cost(g.pos, pos, g.gap, g.thirds) + find_off_cost(g.pos, pos) +
                         tempo_cost + (gap == g.gap && !is_even(gap) ? opt.uneven : 0);
    if (least > best_cost + max_behind) {
      continue;
    }
    // the time and tempo expected there, corrected by when the chord came
    const double beats = (pos - g.pos) / static_cast<double>(beat_parts);
    const double drift = usual_drift * beats;
    const double time_var =
        g.time_var + 2 * beats * g.shared_var + square(beats) * g.period_var + drift * beats / 3;
    const double shared_var = g.shared_var + beats * g.period_var + drift / 2;
    const double period_var = g.period_var + drift;
    const double expected = g.time + beats * g.period;
    const double error = chord_time - expected;
    const double var = time_var + noise;
    if (square(error) > square(farthest) * var) {
      continue;
    }
    const double time_gain = time_var / var;
    const double period_gain = shared_var / var;
    guess n = g;
    n.pos = pos;
    n.gap = gap;
    n.time = expected + time_gain * error;
    n.period = g.period + period_gain * error;
    if (n.period < fastest || n.period > slowest) {
      continue;
    }
    n.time_var = time_var * (1 - time_gain);
    n.shared_var = shared_var * (1 - time_gain);
    n.period_var = period_var - period_gain * shared_var;
    n.cost = least + square(error) / (2 * var) + std::log(var / usual_noise) / 2;
    const int on_third = level == 3 ? 1 : 0;
    n.thirds = pos % (beat_parts / 3) == 0 ? n.thirds + on_third : 0;
    if (threes > 0) {
      n.cost -= opt.repeat * threes * std::min<double>(n.new_thirds, opt.most_repeats);
      n.new_thirds = 0;
    }
    else {
      n.new_thirds += on_third;
    }
    n.looseness += opt.steady_rate * (std::min(loose * square(error) / var, most_loose) - n.looseness);
    add_guess(n, g.path);
  }

  // time can stand still before a beat
  const int beat = find_late_beat(g);
  const double due = g.time + (beat - g.pos) / static_cast<double>(beat_parts) * g.period;
  const bool counted_on = beat > g.pos + beat_parts;
  if (chord_time > due || counted_on) {
    guess n = g;
    n.pos = beat;
    n.time = chord_time;
    n.time_var = noise;
    n.shared_var = 0;
    n.period_var = square(2 * opt.drift * g.period);
    // a player stops for longer than a beat
    const double stops = longer_wait * std::clamp((wait / g.period - 1) / 0.5, 0.0, 1.0);
    n.cost += std::lerp(opt.pause, opt.stop, stops) + opt.on[0] + tempo_cost;
    n.pause = g.period;
    add_guess(n, g.path);
  }
}

void beat_tracker::prune() {
  if (after.empty()) {
    return;
  }
  // of guesses that agree on the position and about on the tempo, only the best can still win
  constexpr double tempo_step = 0.04;
  std::erase_if(after, [&](const guess& g) { return g.cost > best_cost + max_behind; });
  for (guess& g : after) {
    const int tempo = g.period > 0 ? static_cast<int>(std::lround(std::log(g.period) / tempo_step)) : -1000;
    g.key = (static_cast<long long>(g.pos) << 32) + tempo;
  }
  // guesses are large, so only their ranks are sorted
  ranks.clear();
  for (size_t i = 0; i < after.size(); ++i) {
    ranks.push_back({after[i].key, after[i].cost, static_cast<int>(i)});
  }
  std::ranges::sort(
      ranks, [](const rank& a, const rank& b) { return a.key != b.key ? a.key < b.key : a.cost < b.cost; });
  const auto same = std::ranges::unique(ranks, {}, &rank::key);
  ranks.erase(same.begin(), same.end());
  const size_t count = std::min<size_t>(ranks.size(), max_guesses);
  std::ranges::partial_sort(ranks, ranks.begin() + count, {}, &rank::cost);
  pruned.clear();
  for (size_t i = 0; i < count; ++i) {
    pruned.push_back(after[ranks[i].idx]);
  }
  std::swap(after, pruned);
  for (guess& g : after) {
    g.cost -= best_cost;
    if (g.from != off_grid) {
      steps.push_back({g.from, g.pos, chord_time, g.pause});
      g.path = steps.size() - 1;
      g.pause = 0;
    }
  }
}

void beat_tracker::keep_reading(const guess& shown) {
  constexpr double same_beat = 0.2;
  constexpr double same_tempo = 0.1;
  if (shown.period <= 0 || longer_wait > 0) {
    return;
  }
  const auto find_now = [&](const guess& g) {
    return g.pos / static_cast<double>(beat_parts) + (chord_time - g.time) / g.period;
  };
  const auto goes_on = [&](const guess& g) {
    return g.period > 0 && std::abs(std::log(g.period / shown.period)) < same_tempo &&
           std::abs(find_now(g) - find_now(shown)) < same_beat;
  };
  const auto same = std::ranges::find_if(after, goes_on);
  if (same != after.end() && same->cost < opt.change) {
    std::rotate(after.begin(), same, same + 1);
  }
}

vector<beat_tracker::step> beat_tracker::find_path(const guess& g) const {
  vector<step> path;
  for (int i = g.path; i >= 0; i = steps[i].from) {
    path.push_back(steps[i]);
  }
  std::ranges::reverse(path);
  return path;
}

vector<beat_mark> beat_tracker::find_marks(const vector<step>& path) const {
  // from the last beat kept, or from the first chord
  vector<beat_mark> found;
  if (kept) {
    found.push_back({0, begin});
  }
  found.reserve(2 * path.size() + 1);
  for (const step& s : path) {
    const double beat = s.pos / static_cast<double>(beat_parts);
    if (kept && beat <= 0) {
      continue;
    }
    if (s.pause > 0 && !found.empty()) {
      // time goes on as before up to where it stands still
      constexpr double shortest = 0.001;
      const double due = found.back().time + (beat - found.back().beat - shortest) * s.pause;
      if (due < s.time - shortest) {
        found.push_back({beat - shortest, due});
      }
    }
    found.push_back({beat, s.time});
  }
  return found;
}

double beat_tracker::find_time(const guess& g, const vector<beat_mark>& from, double beat) const {
  const double period = g.period > 0 ? g.period : find_period();
  if (beat <= from.front().beat) {
    return from.front().time - (from.front().beat - beat) * period;
  }
  if (beat > from.back().beat) {
    const double expected = g.time + (beat - g.pos / static_cast<double>(beat_parts)) * period;
    return std::max(from.back().time + (beat - from.back().beat) * fastest / 2, expected);
  }
  return find_mark_time(from, beat);
}

double beat_tracker::find_beat(const guess& g, const vector<beat_mark>& from, double time) const {
  const double period = g.period > 0 ? g.period : find_period();
  if (time <= from.front().time) {
    return from.front().beat - (from.front().time - time) / period;
  }
  if (time > from.back().time) {
    return std::max(from.back().beat, g.pos / static_cast<double>(beat_parts) + (time - g.time) / period);
  }
  return find_mark_beat(from, time);
}

vector<double> beat_tracker::find_beats(double until, int least) const {
  vector<double> beats;
  const auto is_short = [&]() {
    return static_cast<int>(beats.size()) < std::max(least, 1) || beats.back() <= until;
  };
  if (after.empty()) {
    const double period = find_period();
    for (double time = begin; is_short(); time += period) {
      beats.push_back(time);
    }
    return beats;
  }
  const guess& best = after.front();
  while (is_short()) {
    beats.push_back(find_time(best, marks, beats.size()));
  }
  return beats;
}

double beat_tracker::find_position(double time) const {
  if (after.empty()) {
    return (time - begin) / find_period();
  }
  return find_beat(after.front(), marks, time);
}

bool beat_tracker::has_rival(double time) {
  // those at the tempo of the best guess can't win anymore
  constexpr double same_tempo = 0.1;
  const double period = find_period();
  const auto is_off = [&](const guess& g) {
    const double at = find_beat(g, find_marks(find_path(g)), time);
    return std::abs(at - std::round(at)) > farthest_beat;
  };
  const double shown_cost = after.front().cost;
  if (std::ranges::any_of(after, [&](const guess& g) { return g.cost < shown_cost && is_off(g); })) {
    return true;
  }
  const auto is_shifted = [&](const guess& g) {
    return std::abs(std::log(g.period / period)) < same_tempo && is_off(g);
  };
  std::erase_if(after, is_shifted);
  if (!std::ranges::all_of(before, is_shifted)) {
    std::erase_if(before, is_shifted);
  }
  return std::ranges::any_of(after, [&](const guess& g) { return g.cost <= opt.rival && is_off(g); });
}

bool beat_tracker::is_settled(int beat, double now) {
  // a chord on it or later has come, or one is long overdue
  if (after.empty()) {
    return now > begin + beat * find_period() + settle_time;
  }
  const guess& best = after.front();
  const auto next = std::ranges::lower_bound(marks, beat, {}, &beat_mark::beat);
  const double time = find_time(best, marks, beat);
  const double due =
      next != marks.end() ? next->time + settle_time : time + std::max(find_period(), 2 * settle_time);
  return now > due && (marks.back().beat > beat + opt.rival_beats || !has_rival(time));
}

void beat_tracker::keep_beats(int beat) {
  if (after.empty()) {
    begin += beat * find_period();
    return;
  }
  const double time = find_time(after.front(), marks, beat);

  // a guess counts on from the beat it has there, if any
  vector<step> kept_steps;
  const auto keep = [&](vector<guess>& guesses) {
    vector<guess> left;
    for (const guess& g : guesses) {
      const vector<step> path = find_path(g);
      const double at = find_beat(g, find_marks(path), time);
      if (std::abs(at - std::round(at)) > farthest_beat && !left.empty()) {
        continue;
      }
      const int shift = static_cast<int>(std::lround(at)) * beat_parts;
      guess n = g;
      n.pos -= shift;
      n.path = -1;
      n.cost += shift != beat * beat_parts ? opt.recount : 0;
      for (size_t i = 0; i < path.size(); ++i) {
        if (path[i].pos >= shift || i + 1 == path.size()) {
          kept_steps.push_back({n.path, path[i].pos - shift, path[i].time, path[i].pause});
          n.path = kept_steps.size() - 1;
        }
      }
      left.push_back(n);
    }
    guesses = std::move(left);
  };
  keep(before);
  const size_t count = kept_steps.size();
  keep(after);
  steps = std::move(kept_steps);
  steps_before = count;
  begin = time;
  kept = true;
  marks = find_marks(find_path(after.front()));
}

double beat_tracker::find_period() const {
  if (!after.empty() && after.front().period > 0) {
    return after.front().period;
  }
  return last_period > 0 ? last_period : opt.usual;
}
