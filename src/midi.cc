#include "midi.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <functional>
#include <limits>
#include <numbers>
#include <numeric>
#include <set>
#include <thread>
#include <utility>

#include "data.h"
#include "define.h"
#include "enum.h"
#include "keys.h"
#include "meter.h"
#include "misc.h"
#include "sheetctr.h"
#include "spelling.h"
#include "track.h"
#include "track_split.h"

using std::thread;

int midi::getTempo(double offset) const {
  if (tempoMap.size() == 0) {
    return 120;
  }
  // the last change at or before offset, which also settles several changes at the same time
  int tempo = tempoMap[0].second;
  for (const auto& t : tempoMap) {
    if (t.first > offset) {
      break;
    }
    tempo = t.second;
  }
  return tempo;
}

pair<int, int> midi::find_tempo_range() const {
  // tempos found for a recording can be far off for a moment
  const double rare = marks.empty() ? 0 : 0.02;
  vector<pair<int, double>> lengths;
  double total = 0;
  for (size_t i = 0; i < tempoMap.size(); ++i) {
    const auto& [start, tempo] = tempoMap[i];
    const double end = i + 1 < tempoMap.size() ? tempoMap[i + 1].first : getLastTime();
    if (end > start) {
      lengths.push_back({tempo, end - start});
      total += end - start;
    }
  }
  std::ranges::sort(lengths);

  pair<int, int> range = {getTempo(0), getTempo(0)};
  double below = 0;
  bool found = false;
  for (const auto& [tempo, length] : lengths) {
    if (!found && below + length > rare * total) {
      range.first = tempo;
      found = true;
    }
    if (below < (1 - rare) * total) {
      range.second = tempo;
    }
    below += length;
  }
  return range;
}

void midi::buildLineMap(double from) {
  while (!lines.empty() && lines.back().x_l >= from) {
    lines.pop_back();
  }
  const size_t kept = lines.size();

  // each track's lines are already in onset order
  for (const auto& track : tracks) {
    const auto first = std::ranges::lower_bound(track.lines, from, {}, &lineData::x_l);
    const auto middle = lines.insert(lines.end(), first, track.lines.end());
    std::inplace_merge(lines.begin() + kept, middle, lines.end(),
                       [](const lineData& a, const lineData& b) { return a.x_l < b.x_l; });
  }
}

const vector<lineData>& midi::getLines() {
  if (lines_stale) {
    const double from = notes[first_stale].x;
    double lines_from = from;
    for (auto& t : tracks) {
      lines_from = min(lines_from, t.build_lines(from));
    }
    buildLineMap(lines_from);
    lines_stale = false;
    // held notes change until released
    first_stale =
        std::find_if(notes.begin() + first_stale, notes.end(), [](const note& n) { return n.isOn; }) -
        notes.begin();
  }
  return lines;
}

void midi::drop_lines(int changed) {
  first_stale = min(first_stale, changed);
  lines_stale = true;
}

void midi::buildTickSet() {
  if (!tpq) {
    logW(LL_CRIT, "MIDI lacks TPQ marker");
    return;
  }

  for (int pos = 0; pos < tickNoteTransformLen; ++pos) {
    tickSet.insert(make_pair(tpq * tickNoteTransform[pos], pos));
  }
}

void midi::buildMessageMap(const MidiFile& mf) {
  message.reserve(mf.getEventCount(0));
  for (int i = 0; i < mf.getEventCount(0); i++) {
    const auto& event = mf[0][i];
    if (i && event.seconds < mf[0][i - 1].seconds) {
      logW(LL_WARN, "MIDI has nonlinear events");
    }
    if (event.isNote() || event.isController() || event.isPatchChange() || event.isPitchbend() ||
        event.isPressure() || event.isAftertouch()) {
      message.push_back(make_pair(event.seconds * UNIT_TPS, static_cast<vector<unsigned char>>(event)));
    }
  }
  const auto is_before = [](const auto& a, const auto& b) { return a.first < b.first; };
  if (!std::ranges::is_sorted(message, is_before)) {
    // messages at the same time keep the file's order
    std::ranges::stable_sort(message, is_before);
  }
}

int midi::findMeasure(double offset) const {
  // nothing is loaded, as after a file that failed to load
  if (offset <= 0 || measureMap.empty()) {
    return 0;
  }
  const auto next =
      std::upper_bound(measureMap.begin(), measureMap.end(), offset,
                       [](double value, const measureController& m) { return value < m.getLocation(); });
  return std::distance(measureMap.begin(), next);
}

unsigned int midi::find_first_measure(double left) const {
  const auto first =
      std::lower_bound(measureMap.begin(), measureMap.end(), left,
                       [](const measureController& m, double value) { return m.getLocation() < value; });
  return std::distance(measureMap.begin(), first);
}

const vector<unsigned int>& midi::find_numbered_measures(double zoom, double spacing) {
  if (zoom != number_zoom || spacing != number_spacing || measureMap.size() < number_checked) {
    numbered_measures.clear();
    number_checked = 0;
    number_zoom = zoom;
    number_spacing = spacing;
  }
  for (; number_checked < measureMap.size(); ++number_checked) {
    if (numbered_measures.empty() ||
        measureMap[numbered_measures.back()].getLocation() * zoom + spacing <
            measureMap[number_checked].getLocation() * zoom) {
      numbered_measures.push_back(number_checked);
    }
  }
  return numbered_measures;
}

void midi::addTimeSignature(double position, const timeSig& timeSignature) {
  // the last of several at one time counts
  if (!timeSignatureMap.empty() && timeSignatureMap.back().second.getTick() == timeSignature.getTick()) {
    timeSignatureMap.pop_back();
  }
  if (!timeSignatureMap.empty() && timeSignatureMap.back().second == timeSignature) {
    return;
  }
  timeSignatureMap.push_back(make_pair(position, timeSignature));
}

void midi::addKeySignature(double position, const keySig& keySignature) {
  if (keySignatureMap.size() != 0 && keySignatureMap[keySignatureMap.size() - 1].second == keySignature) {
    return;
  }
  for (const auto& k : keySignatureMap) {
    if (k.first == position) {
      return;
    }
  }
  keySignatureMap.push_back(make_pair(position, keySignature));
}

keySig midi::eventToKeySignature(int keySigType, bool isMinor, int tick) {
  int keyType = KEYSIG_NONE;

  switch (keySigType) {
    case 0:
      keyType = KEYSIG_C;
      break;
    case 1:
      keyType = KEYSIG_G;
      break;
    case 2:
      keyType = KEYSIG_D;
      break;
    case 3:
      keyType = KEYSIG_A;
      break;
    case 4:
      keyType = KEYSIG_E;
      break;
    case 5:
      keyType = KEYSIG_B;
      break;
    case 6:
      keyType = KEYSIG_FSHARP;
      break;
    case 7:
      keyType = KEYSIG_CSHARP;
      break;
    case 255:
      keyType = KEYSIG_F;
      break;
    case 254:
      keyType = KEYSIG_BFLAT;
      break;
    case 253:
      keyType = KEYSIG_EFLAT;
      break;
    case 252:
      keyType = KEYSIG_AFLAT;
      break;
    case 251:
      keyType = KEYSIG_DFLAT;
      break;
    case 250:
      keyType = KEYSIG_GFLAT;
      break;
    case 249:
      keyType = KEYSIG_CFLAT;
      break;
  }

  return keySig(keyType, isMinor, tick);
}

void midi::add_found_keys() {
  // notes just ahead of a barline count for the measure after it
  vector<pitch_counts> counts(measureMap.size());
  const int near_ticks = tpq / 8;
  for (const note& n : notes) {
    if (n.is_drum) {
      continue;
    }
    const auto after =
        std::ranges::upper_bound(measureMap, n.tick + near_ticks, {}, &measureController::getTick);
    ++counts[max<int>(0, after - measureMap.begin() - 1)][n.y % TONIC_COUNT];
  }
  const vector<int> keys = find_keys(counts);
  for (size_t m = 0; m < keys.size(); ++m) {
    if (m == 0 || keys[m] != keys[m - 1]) {
      const measureController& measure = measureMap[m];
      keySignatureMap.push_back(make_pair(measure.getLocation(), keySig(keys[m], false, measure.getTick())));
    }
  }
  linkKeySignatures();
}

void midi::build_time_index() {
  note_times.build(notes, [](const note& n) { return n.x; }, [](const note& n) { return n.x + n.duration; });
  line_times.build(lines, [](const lineData& l) { return l.x_l; }, [](const lineData& l) { return l.x_r; });
}

int midi::find_first_live(double left) {
  for (size_t i = live_ends.size(); i < notes.size() && !notes[i].isOn; ++i) {
    const double end = notes[i].x + notes[i].duration;
    live_ends.push_back(live_ends.empty() ? end : max(live_ends.back(), end));
  }
  return std::ranges::lower_bound(live_ends, left) - live_ends.begin();
}

unsigned int midi::find_first_line(double left) const {
  const auto found = line_times.find(left, std::numeric_limits<double>::max());
  return found.empty() ? lines.size() : found.front().first;
}

void midi::linkKeySignatures() {
  if (keySignatureMap.size() == 0) {
    return;
  }
  for (unsigned int i = 0; i < keySignatureMap.size(); i++) {
    if (i == 0) {
      continue;
    }
    keySignatureMap[i].second.setPrev(&keySignatureMap[i - 1].second);
  }
}

void midi::clear() {
  notes.clear();
  message.clear();
  pedal_spans.clear();
  pedal_depths.clear();
  lines.clear();
  lines_stale = false;
  first_stale = 0;
  note_times.clear();
  line_times.clear();
  live_ends.clear();
  tempoMap.clear();
  marks.clear();
  tracks.clear();
  trackHeightMap.clear();
  measureMap.clear();
  numbered_measures.clear();
  number_checked = 0;
  timeSignatureMap.clear();
  keySignatureMap.clear();
  text = {};

  tickSet.clear();

  sheetData.reset();

  velocityBounds = make_pair(127, 0);

  noteCount = 0;
  trackCount = 0;
  single_track = false;
  few_parts = false;
  tpq = 48;

  lastTime = 0;
  lastTick = 0;
}

bool read_midi(const string& bytes, MidiFile& result) {
  // the library can hang on anything else
  if (!bytes.starts_with("MThd")) {
    logW(LL_WARN, "invalid MIDI file");
    return false;
  }
  stringstream stream(bytes);
  if (!result.read(stream)) {
    logW(LL_WARN, "invalid MIDI file");
    return false;
  }
  return true;
}

static vector<int> find_note_ends(const MidiFile& midifile, int track) {
  // the event that ends each note, which can also be one that ends all notes of a channel
  constexpr int channels = 16;
  constexpr int all_sound_off = 120;
  constexpr int all_notes_off = 123;
  const auto& events = midifile[track];
  vector<int> ends(events.size(), -1);
  vector<int> held[channels];
  for (int i = 0; i < events.size(); ++i) {
    const auto& event = events[i];
    if (event.isNoteOn()) {
      held[event.getChannel()].push_back(i);
    }
    else if (event.isNoteOff()) {
      const auto ended = [&](int j) { return events[j].getLinkedEvent() == &event; };
      auto& notes = held[event.getChannel()];
      if (const auto it = std::ranges::find_if(notes, ended); it != notes.end()) {
        ends[*it] = i;
        notes.erase(it);
      }
    }
    else if (event.isController() &&
             (event.getControllerNumber() == all_sound_off || event.getControllerNumber() >= all_notes_off)) {
      for (int j : held[event.getChannel()]) {
        ends[j] = i;
      }
      held[event.getChannel()].clear();
    }
  }
  for (const auto& notes : held) {
    for (int j : notes) {
      ends[j] = events.size() - 1;
    }
  }
  return ends;
}

// the sustain pedal of each channel
constexpr int channel_count = 16;
using pedal_changes = std::array<vector<pedal_change>, channel_count>;

static pedal_changes read_pedals(const MidiFile& midifile) {
  pedal_changes pedals;
  for (int i = 0; i < midifile.getTrackCount(); ++i) {
    for (int j = 0; j < midifile[i].size(); ++j) {
      const auto& event = midifile[i][j];
      if (event.isController() && event.getControllerNumber() == PEDAL_CONTROLLER) {
        pedals[event.getChannel()].push_back({event.seconds * UNIT_TPS, event.getControllerValue()});
      }
    }
  }
  for (auto& p : pedals) {
    std::ranges::stable_sort(p, {}, &pedal_change::time);
  }
  return pedals;
}

static vector<pedal_span> join_pedals(const pedal_changes& pedals, double last_time) {
  vector<pedal_span> spans;
  for (const auto& p : pedals) {
    bool was_down = false;
    for (const auto& [time, depth] : p) {
      const bool down = depth >= PEDAL_DOWN;
      if (down && !was_down) {
        spans.push_back({time, last_time});
      }
      else if (!down && was_down) {
        spans.back().end = time;
      }
      was_down = down;
    }
  }
  std::ranges::stable_sort(spans, {}, &pedal_span::begin);

  vector<pedal_span> joined;
  for (const pedal_span& span : spans) {
    if (span.end <= span.begin) {
      continue;
    }
    if (!joined.empty() && span.begin < joined.back().end) {
      joined.back().end = std::max(joined.back().end, span.end);
    }
    else {
      joined.push_back(span);
    }
  }
  return joined;
}

static vector<pedal_change> join_depths(const pedal_changes& pedals, double last_time) {
  // the deepest pedal of all channels
  vector<pair<double, int>> order;
  for (int channel = 0; channel < channel_count; ++channel) {
    for (const pedal_change& change : pedals[channel]) {
      order.push_back(make_pair(change.time, channel));
    }
  }
  std::ranges::stable_sort(order, {}, &pair<double, int>::first);

  vector<pedal_change> joined;
  std::array<size_t, channel_count> next = {};
  std::array<int, channel_count> depths = {};
  for (const auto& [time, channel] : order) {
    depths[channel] = pedals[channel][next[channel]++].depth;
    add_pedal_change(joined, time, std::ranges::max(depths));
  }
  add_pedal_change(joined, last_time, 0);
  return joined;
}

static void find_rings(const pedal_changes& pedals, vector<note>& notes, const vector<int>& channels) {
  // the pedal of a channel holds its notes until it comes up or their key is struck again
  vector<int> order(notes.size());
  std::iota(order.begin(), order.end(), 0);
  std::ranges::stable_sort(order, std::greater<>(), [&](int idx) { return notes[idx].x; });
  constexpr double never = std::numeric_limits<double>::max();
  vector<std::array<double, 128>> struck(channel_count);
  for (auto& s : struck) {
    s.fill(never);
  }
  for (int idx : order) {
    note& n = notes[idx];
    const auto& p = pedals[channels[idx]];
    double& next = struck[channels[idx]][std::clamp(n.y, 0, 127)];
    const double end = n.x + n.duration;
    auto it = std::ranges::upper_bound(p, end, {}, &pedal_change::time);
    if (it != p.begin() && std::prev(it)->depth >= PEDAL_DOWN && next > end) {
      while (it != p.end() && it->depth >= PEDAL_DOWN) {
        ++it;
      }
      n.ring = std::min({it != p.end() ? it->time : never, next, end + LONGEST_RING}) - n.x;
    }
    next = n.x;
  }
}

static void find_drums(vector<note>& notes, const vector<int>& channels) {
  // the percussion channel can also hold a melody, which has no few keys struck over and over
  constexpr int drum_channel = 9;
  constexpr int main_keys = 3;
  constexpr double least_main = 0.4;
  std::array<int, 128> struck = {};
  int count = 0;
  for (const note& n : notes) {
    if (channels[n.number] == drum_channel) {
      ++struck[std::clamp(n.y, 0, 127)];
      ++count;
    }
  }
  std::ranges::partial_sort(struck, struck.begin() + main_keys, std::greater<>());
  const int most = std::accumulate(struck.begin(), struck.begin() + main_keys, 0);
  if (count == static_cast<int>(notes.size()) || most < least_main * count) {
    return;
  }
  for (note& n : notes) {
    n.is_drum = channels[n.number] == drum_channel;
  }
}

vector<double> midi::find_beats() const {
  vector<double> beats;
  for (const note& n : notes) {
    beats.push_back(static_cast<double>(n.tick) / tpq);
  }
  return beats;
}

static double find_simple_steps(vector<double> beats) {
  // share of the steps from one chord to the next that are as long as common note values
  constexpr std::array<double, 16> values = {1 / 8.0, 1 / 6.0, 1 / 4.0, 1 / 3.0, 3 / 8.0, 1 / 2.0,
                                             2 / 3.0, 3 / 4.0, 1,       4 / 3.0, 3 / 2.0, 2,
                                             3,       4,       6,       8};
  constexpr double most_error = 0.04;
  constexpr double chord_step = 0.09;
  std::ranges::sort(beats);
  double last = beats.front();
  int count = 0;
  int simple = 0;
  for (const double beat : beats) {
    const double step = beat - last;
    if (step <= chord_step) {
      continue;
    }
    last = beat;
    if (step <= values.back() * (1 + most_error)) {
      ++count;
      simple += std::ranges::any_of(
          values, [&](double value) { return std::abs(step - value) <= most_error * value; });
    }
  }
  return count > 0 ? static_cast<double>(simple) / count : 1;
}

bool midi::keeps_own_time(const lag_path& drift) const {
  // notes played to the beat of the file gather around its beats or halves, and others fall anywhere, though
  // steady notes can still happen to match some finer division
  constexpr int least_notes = 12;
  constexpr double least_gathered = 0.3;
  constexpr double least_on_beat = 0.1;
  constexpr double exact = 0.85;
  constexpr double written = 0.95;  // to a grid, rather than played
  constexpr double least_simple = 0.18;
  constexpr double most_unwritten = 0.4;    // gathered around beats when hardly any step is simple
  constexpr double least_drift_fit = -1.9;  // of notes that drift against the beat but follow it
  constexpr double most_drift = 0.2;
  if (noteCount < least_notes) {
    return false;
  }
  constexpr int most_samples = 4000;
  const int step = std::max(1, noteCount / most_samples);
  const int samples = (noteCount + step - 1) / step;
  const auto find_gathered = [&](int division) {
    std::complex<double> sum = 0;
    for (int i = 0; i < noteCount; i += step) {
      const double beat = static_cast<double>(notes[i].tick) * division / tpq;
      sum += std::polar(1.0, 2 * std::numbers::pi * std::fmod(beat, 1.0));
    }
    return std::abs(sum) / samples;
  };
  const double chance = 2 / std::sqrt(samples);
  const double beats = max(find_gathered(1), find_gathered(2));
  const double finer = std::max({find_gathered(3), find_gathered(4), find_gathered(6), find_gathered(8)});
  const bool on_beat = beats >= max(least_gathered, chance);
  // an even pace can match a finer division by chance, though in steps that are rarely written
  if (beats < most_unwritten && finer < written && find_simple_steps(find_beats()) < least_simple) {
    return true;
  }
  if (finer < exact && drift.fit < least_drift_fit && drift.range > most_drift) {
    return true;
  }
  return !on_beat && finer < exact && (finer < least_gathered || beats < max(least_on_beat, chance));
}

void midi::place_on_beat(const lag_path& drift) {
  // take out what all tracks share first
  if (!drift.marks.empty()) {
    const auto move = [&](int tick) {
      return static_cast<int>(std::lround(tick - drift.find_lag(static_cast<double>(tick) / tpq) * tpq));
    };
    for (note& n : notes) {
      const int last = move(n.tick + n.tickDuration);
      n.tick = max(0, move(n.tick));
      n.tickDuration = max(1, last - n.tick);
    }
  }

  vector<vector<double>> begins(trackCount);
  vector<vector<double>> ends(trackCount);
  for (const note& n : notes) {
    begins[n.track].push_back(static_cast<double>(n.tick) / tpq);
    ends[n.track].push_back(static_cast<double>(n.tick + n.tickDuration) / tpq);
  }
  const double lag = find_lag(find_beats());
  vector<pair<int, int>> moves;
  for (int track = 0; track < trackCount; ++track) {
    const double begin = find_lag(begins[track], lag);
    const double end = begin == 0 ? 0 : find_lag(ends[track], begin);
    moves.push_back(make_pair(std::lround(begin * tpq), std::lround(end * tpq)));
  }
  for (note& n : notes) {
    const auto& [begin, end] = moves[n.track];
    const int last = n.tick + n.tickDuration - end;
    n.tick = max(0, n.tick - begin);
    n.tickDuration = max(1, last - n.tick);
  }
}

void midi::place_on_own_beat() {
  vector<beat_note> played;
  for (const note& n : notes) {
    const double begin = find_mark_beat(marks, n.x / UNIT_TPS);
    played.push_back({begin, find_mark_beat(marks, (n.x + n.duration) / UNIT_TPS) - begin, n.y});
  }
  vector<bar> bars = find_bars(played);

  // a bar cut short in silence lasts until it is whole
  int added = 0;
  for (size_t i = 0, m = 0; i < bars.size(); ++i) {
    const int end = bars[i].begin + bars[i].beats;
    for (; m < marks.size() && marks[m].beat < end; ++m) {
      marks[m].beat += added;
    }
    bars[i].begin += added;
    bars[i].beats += bars[i].missing;
    added += bars[i].missing;
    for (size_t k = m; i + 1 == bars.size() && k < marks.size(); ++k) {
      marks[k].beat += added;
    }
  }

  // whole bars lead up to the first
  const int first_beats = bars.front().beats;
  const double first_beat = marks.front().beat;
  const double period =
      max(0.1, (find_mark_time(marks, first_beat + first_beats) - marks.front().time) / first_beats);
  const double before = marks.front().time / period - (first_beat - bars.front().begin);
  const int shift =
      max(0, static_cast<int>(std::ceil(before / first_beats - 0.01))) * first_beats - bars.front().begin;
  for (beat_mark& m : marks) {
    m.beat += shift;
  }
  const double start = marks.front().time - marks.front().beat * period;
  if (marks.front().time > 0 && marks.front().beat > 0) {
    marks.insert(marks.begin(), start > 0 ? beat_mark{0, start} : beat_mark{-start / period, 0});
  }

  for (note& n : notes) {
    const int end = to_own_tick((n.x + n.duration) / UNIT_TPS);
    n.tick = to_own_tick(n.x / UNIT_TPS);
    n.tickDuration = max(1, end - n.tick);
    n.findSize(tickSet);
  }
  lastTick = to_own_tick(lastTime / UNIT_TPS);

  bars.front().begin = -shift;
  for (const bar& b : bars) {
    const int beat = b.begin + shift;
    addTimeSignature(find_mark_time(marks, beat) * UNIT_TPS, {b.beats, 4, beat * tpq});
  }
}

int midi::to_own_tick(double seconds) const { return std::lround(find_mark_beat(marks, seconds) * tpq); }

void midi::load(MidiFile& midifile) {
  clear();

  midifile.linkNotePairs();
  midifile.doTimeAnalysis();

  trackCount = midifile.getTrackCount();
  tracks.resize(trackCount);
  for (auto& t : tracks) {
    t.setNoteVector(&notes);
  }

  tpq = midifile.getTicksPerQuarterNote() > 0 ? midifile.getTicksPerQuarterNote() : DEFAULT_TPQ;

  buildTickSet();

  vector<pair<double, int>> trackInfo;

  for (int i = 0; i < trackCount; i++) {
    if (midifile.getEventCount(i) > 0) {
      lastTime = max(lastTime, midifile[i].back().seconds * UNIT_TPS);
      lastTick = max(lastTick, midifile[i].back().tick);
    }
    bool once = true;
    for (int j = 0; j < midifile.getEventCount(i); j++) {
      if (midifile[i][j].isNoteOn()) {
        if (once) {
          once = false;
          trackInfo.push_back(make_pair(midifile[i][j].seconds * UNIT_TPS, i));
        }
        noteCount++;
      }
    }
  }

  if (noteCount == 0) {
    logW(LL_WARN, "zero length MIDI file");
    return;
  }

  // tracks without notes, such as tempo tracks, are not parts
  trackCount = trackInfo.size();
  vector<int> part_tracks;
  for (const auto& [start, track] : trackInfo) {
    part_tracks.push_back(track);
  }
  text = read_file_text(midifile, part_tracks);
  single_track = trackCount == 1;
  tracks.resize(trackCount);

  notes.resize(noteCount);
  vector<int> channels(noteCount);
  int idx = 0;

  for (unsigned int track = 0; track < trackInfo.size(); track++) {
    int i = trackInfo[track].second;
    const vector<int> ends = find_note_ends(midifile, i);
    for (int j = 0; j < midifile.getEventCount(i); j++) {
      if (midifile[i][j].isNoteOn()) {
        notes[idx].number = idx;
        notes[idx].tick = midifile[i][j].tick;
        notes[idx].tickDuration = midifile[i][ends[j]].tick - midifile[i][j].tick;
        notes[idx].track = track;
        notes[idx].duration = (midifile[i][ends[j]].seconds - midifile[i][j].seconds) * UNIT_TPS;
        notes[idx].x = midifile[i][j].seconds * UNIT_TPS;
        notes[idx].y = midifile[i][j].getKeyNumber();
        notes[idx].velocity = midifile[i][j][2];
        channels[idx] = midifile[i][j].getChannel();

        velocityBounds.first = min(notes[idx].velocity, velocityBounds.first);
        velocityBounds.second = max(notes[idx].velocity, velocityBounds.second);

        notes[idx].findSize(tickSet);
        tracks.at(notes[idx].track).insert(idx);
        idx++;
      }
    }
  }

  find_drums(notes, channels);
  constexpr int most_parts = 2;
  few_parts = trackCount <= most_parts && std::ranges::none_of(notes, &note::is_drum) &&
              std::set<int>(channels.begin(), channels.end()).size() <= most_parts &&
              std::ranges::all_of(text.parts, [](const part_text& p) { return p.instrument_count <= 1; });
  const pedal_changes pedals = read_pedals(midifile);
  find_rings(pedals, notes, channels);
  pedal_spans = join_pedals(pedals, lastTime);
  pedal_depths = join_depths(pedals, lastTime);

  // a recording that keeps its own time is measured by its own beat
  vector<pair<double, int>> played;
  thread beat_thread;
  const bool follow = ctr.option.get(OPTION::FOLLOW_TEMPO_MIDI);
  const lag_path drift = follow ? follow_lag(find_beats()) : lag_path();
  if (follow && !keeps_own_time(drift)) {
    place_on_beat(drift);
  }
  else if (follow) {
    for (const note& n : notes) {
      played.push_back(make_pair(n.x / UNIT_TPS, n.y));
    }
    beat_thread = thread([&]() {
      std::ranges::sort(played);
      marks = follow_recording(played, lastTime / UNIT_TPS);
    });
  }

  if (ctr.option.get(OPTION::TRACK_DIVISION_MIDI) && trackCount == 1) {
    logW(LL_INFO, "MIDI track division enabled - performing division");

    trackCount = 2;
    tracks.push_back(tracks[0]);
    for (auto& t : tracks) {
      t.reset();
    }

    vector<int> hands = ctr.option.get(OPTION::USE_LSTM) ? ctr.input.classify_file(notes) : vector<int>();
    if (hands.empty()) {
      hands = find_hand_tracks(notes);
    }
    for (int idx = 0; auto& n : notes) {
      n.track = hands[idx];
      tracks.at(n.track).insert(idx);
      idx++;
    }
  }

  if (beat_thread.joinable()) {
    beat_thread.join();
    place_on_own_beat();
  }
  const auto find_tick = [&](const MidiEvent& event) {
    return marks.empty() ? event.tick : to_own_tick(event.seconds);
  };

  midifile.joinTracks();
  midifile.sortTracks();

  thread message_thread = thread(&midi::buildMessageMap, this, std::ref(midifile));

  for (int i = 0; i < midifile.getEventCount(0); i++) {
    if (midifile[0][i].isTempo() && midifile[0][i].getTempoMicroseconds() > 0 && marks.empty()) {
      tempoMap.push_back(
          make_pair(midifile[0][i].seconds * UNIT_TPS, std::lround(midifile[0][i].getTempoBPM())));
    }
    if (midifile[0][i].isTimeSignature() && marks.empty()) {
      const int top = midifile[0][i][3];
      const int bottom_power = midifile[0][i][4];
      constexpr int max_bottom_power = 6;
      if (top == 0 || bottom_power > max_bottom_power) {
        logW(LL_WARN, "invalid time signature at tick", midifile[0][i].tick);
      }
      else {
        addTimeSignature(midifile[0][i].seconds * UNIT_TPS, {top, 1 << bottom_power, midifile[0][i].tick});
      }
    }
    if (midifile[0][i].isKeySignature()) {
      keySig tmpKS =
          eventToKeySignature((int)midifile[0][i][3], (bool)midifile[0][i][4], find_tick(midifile[0][i]));
      if (tmpKS.getKey() == KEYSIG_NONE) {
        logW(LL_WARN, "invalid key signature at tick", midifile[0][i].tick);
      }
      else {
        addKeySignature(midifile[0][i].seconds * UNIT_TPS, tmpKS);
      }
    }
  }

  // link keysigs with left-adjacents
  linkKeySignatures();

  for (unsigned int i = 0; i < tracks.size(); i++) {
    // build track height map
    trackHeightMap.push_back(make_pair(i, tracks[i].getAverageY()));
  }

  vector<thread> track_thread;
  vector<int> st_track_idx;

  for (unsigned int i = 0; i < tracks.size(); i++) {
    // build track chord map (and implicitly, line map as well)
    if (tracks[i].getNoteCount() > 1000) {
      track_thread.emplace_back([&](trackController& f) { f.build_lines(); }, std::ref(tracks[i]));
    }
    else {
      st_track_idx.push_back(i);
    }
  }

  for (auto& i : st_track_idx) {
    tracks[i].build_lines();
  }

  for (auto& t : track_thread) {
    t.join();
  }

  sort(trackHeightMap.begin(), trackHeightMap.end(),
       [](const pair<int, double>& left, const pair<int, double>& right) {
         return left.second < right.second;
       });

  // build measure map
  if (timeSignatureMap.size() == 0) {
    logW(LL_INFO, "no time signatures detected, adding default time signature");
    timeSignatureMap.push_back(make_pair(0, timeSig(4, 4, 0)));
  }
  int cTick = 0;
  timeSig cTimeSig = timeSignatureMap[0].second;
  keySig cKeySig = keySignatureMap.empty() ? keySig(KEYSIG_C, false, 0) : keySignatureMap[0].second;
  idx = 0;

  int measureNum = 1;

  // barlines come in order, so each one's time is found from where the last one left off
  const MidiEventList& events = midifile[0];
  int event = 0;
  const auto find_seconds = [&](int tick) {
    if (!marks.empty()) {
      return find_mark_time(marks, tick / static_cast<double>(tpq));
    }
    while (event + 1 < events.size() && events[event + 1].tick <= tick) {
      event++;
    }
    const MidiEvent& before = events[event];
    if (event + 1 >= events.size() || before.tick >= tick) {
      return before.seconds;
    }
    const MidiEvent& after = events[event + 1];
    return before.seconds +
           (tick - before.tick) * (after.seconds - before.seconds) / (after.tick - before.tick);
  };

  // changes this close to a barline belong to it, and others cut the measure short
  const int near_ticks = tpq / 16;
  const auto find_length = [&]() {
    const int full = max(1, static_cast<int>(cTimeSig.getQPM() * tpq));
    if (idx + 1 >= static_cast<int>(timeSignatureMap.size())) {
      return full;
    }
    const int left = timeSignatureMap[idx + 1].second.getTick() - cTick;
    return left > near_ticks && left < full - near_ticks ? left : full;
  };

  measureMap.push_back(measureController(measureNum++, 0, 0, find_length(), cTimeSig, cKeySig));
  timeSignatureMap[0].second.setMeasure(0);
  measureMap[0].timeSignatures.push_back(timeSignatureMap[0].second);
  while (cTick < lastTick) {
    cTick += measureMap.back().getTickLen();

    bool changed = false;
    while (idx + 1 < static_cast<int>(timeSignatureMap.size()) &&
           cTick + near_ticks >= timeSignatureMap[idx + 1].second.getTick()) {
      timeSignatureMap[++idx].second.setMeasure(measureNum - 1);
      cTimeSig = timeSignatureMap[idx].second;
      changed = true;
    }
    measureMap.push_back(measureController(measureNum++, find_seconds(cTick) * UNIT_TPS, cTick, find_length(),
                                           cTimeSig, cKeySig));
    if (changed) {
      measureMap.back().timeSignatures.push_back(cTimeSig);
    }
  }
  // the last one starts at the end, unless the file has no length
  if (measureMap.size() > 1) {
    measureMap.pop_back();
  }
  measureMap.shrink_to_fit();
  if (!marks.empty()) {
    for (size_t i = 0; i < measureMap.size(); ++i) {
      const measureController& measure = measureMap[i];
      const double end = i + 1 < measureMap.size() ? measureMap[i + 1].getLocation() : lastTime;
      const double minutes = std::max(1.0, end - measure.getLocation()) / (60 * UNIT_TPS);
      tempoMap.push_back(
          make_pair(measure.getLocation(), std::lround(measure.currentTime.getQPM() / minutes)));
    }
  }

  if (keySignatureMap.empty()) {
    add_found_keys();
    logW(LL_INFO, "no key signatures detected, adding closest match -", keySignatureMap[0].second.getLabel());
  }

  // a key starts with the barline nearest to it
  for (auto& ks : keySignatureMap) {
    const auto next =
        std::ranges::upper_bound(measureMap, ks.second.getTick(), {}, &measureController::getTick);
    // measures have 0-based index, but 1-based for rendering
    int ksMeasure = next != measureMap.begin() ? std::distance(measureMap.begin(), next) - 1 : 0;
    const measureController& measure = measureMap[ksMeasure];
    if (ksMeasure + 1 < static_cast<int>(measureMap.size()) &&
        2 * (ks.second.getTick() - measure.getTick()) > measure.getTickLen()) {
      ksMeasure++;
    }

    ks.second.setMeasure(ksMeasure);
    measureMap[ksMeasure].keySignatures.push_back(ks.second);
  }
  for (auto& measure : measureMap) {
    if (!measure.keySignatures.empty()) {
      cKeySig = measure.keySignatures.back();
    }
    measure.currentKey = cKeySig;
  }

  // notes held past a barline carry into the following measures
  sheetData.link_ties(*this);
  spell_notes(notes, 0, measureMap);

  // the sheet itself is laid out over the next frames
  sheetData.findSheetPages();

  // build line vertex map
  buildLineMap();
  build_time_index();

  message_thread.join();
}
