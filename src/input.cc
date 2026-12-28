#include "input.h"

#include <algorithm>
#include <cmath>

#include "controller.h"
#include "data.h"
#include "define.h"
#include "log.h"
#include "measure.h"
#include "spelling.h"

namespace {

// a live hand is guessed at once, then decided for good when the classifier can see this far past the onset
constexpr double decision_delay = 0.04;

// without the classifier, hands are found again for notes this recent whenever another one arrives
constexpr double revise_time = 0.3 * UNIT_TPS;

// a key pressed twice this close together with no release in between is one note sent on two channels
constexpr double double_time = 0.05 * UNIT_TPS;
// the release of a key struck while still held can come this long after
constexpr double late_release_time = 0.02 * UNIT_TPS;
constexpr double min_duration = 0.002 * UNIT_TPS;

}  // namespace

midiInput::midiInput() : midiIn(make_midi_in(client_name)), msgQueue(0), curPort(-1), noteCount(0), numOn(0) {
  classifier = make_unique<inputClassifier>();

  for (auto& t : noteStream.getTracks()) {
    t.setNoteVector(&noteStream.notes);
  }

  keys.start();
  key_note = 0;
  resetStream();
}

void midiInput::initClassifier() {
  if (!classifier_warmup && classifier->enabled()) {
    classifier_warmup = true;
    const auto& model = ctr.getModel("INPUT_CLASS_LIVE");
    classifier->load(CLASSIFIER::LIVE, model.first, model.second);
  }
}

vector<int> midiInput::classify_file(const vector<note>& notes) {
  // the file model is only loaded once a file needs it
  if (!midi_model_tried && classifier->enabled()) {
    midi_model_tried = true;
    const auto& model = ctr.getModel("INPUT_CLASS_FILE");
    classifier->load(CLASSIFIER::MIDI, model.first, model.second);
  }
  return classifier->classify_file(notes);
}

void midiInput::terminate() { classifier->terminate(); }

void midiInput::openPort(int port, bool pauseEvent) {
  if (!pauseEvent) {
    resetInput();
    curPort = -1;
  }

  // ports are numbered as listed in the menu, which leaves out this app's own output
  getPorts();
  if (port < 0 || port >= static_cast<int>(port_map.size())) {
    logW(LL_WARN, "unable to open port number", port);
    return;
  }

  port_name = midiIn->getPortName(port_map[port]);
  midiIn->openPort(port_map[port], port_name);
  if (!midiIn->isPortOpen()) {
    return;
  }
  midiIn->ignoreTypes(false, false, false);

  curPort = port;
  midiIn->getMessage(&msgQueue);

  if (!pauseEvent) {
    logW(LL_INFO, "[IN] opened port", port);
  }
}

void midiInput::resetInput(bool keepPort) {
  ctr.livePlayOffset = 0;
  if (!keepPort && midiIn != nullptr) {
    midiIn->closePort();
  }
  msgQueue.clear();
  event_time = 0;
  frame_begin = 0;
  open_measure = 0;
  open_note = 0;
  open_ties.clear();
  live_bars.clear();
  bar_tick = 0;
  bar_note = 0;
  bar_meter = measure_beats;
  bar_in_two = false;
  bar_goes_on = false;
  bar_lead = 0;
  measure_keys.clear();
  resting = false;
  noteCount = 0;
  numOn = 0;
  struck_held = -1;
  ringing.clear();

  keys.start();
  key_note = 0;

  noteStream.clear();
  noteStream.notes.clear();
  noteStream.measureMap.clear();
  if (pedal_down) {
    noteStream.pedal_spans.push_back({0, never});
  }
  add_pedal_change(noteStream.pedal_depths, 0, pedal_depth);
  unassigned.clear();
  undecided.clear();

  // clearing the stream drops its tracks, but live notes are always split between two hands
  noteStream.getTracks().resize(2);
  for (auto& t : noteStream.getTracks()) {
    t.reset();
    t.setNoteVector(&noteStream.notes);
  }

  resetStream();
}

void midiInput::resetStream() {
  noteStream.setTPQ(LIVE_TPQ);
  noteStream.buildTickSet();
  noteStream.sheetData.reset();
  tracker.start(0);
  add_measures(0);
}

void midiInput::pauseInput() {
  if (midiIn != nullptr) {
    midiIn->closePort();
  }
  release_all();
  set_pedal(0);
}

void midiInput::resumeInput() {
  if (curPort == -1 || midiIn->isPortOpen()) {
    return;
  }
  const int port = find_port();
  if (port == -1) {
    logW(LL_WARN, "input port is gone:", port_name);
    return;
  }
  openPort(port, true);
}

int midiInput::find_port() {
  if (curPort == -1) {
    return -1;
  }
  // devices can change places in the list
  getPorts();
  for (int port = 0; port < static_cast<int>(port_map.size()); port++) {
    if (midiIn->getPortName(port_map[port]) == port_name) {
      return port;
    }
  }
  return -1;
}

vector<string> midiInput::getPorts() {
  vector<string> ports;
  port_map.clear();
  const int count = midiIn != nullptr ? midiIn->getPortCount() : 0;
  for (int i = 0; i < count; i++) {
    // reading this app's own output would loop every message straight back in
    const string name = midiIn->getPortName(i);
    if (name.starts_with(midiOutput::client_name)) {
      continue;
    }
    port_map.push_back(i);
    ports.push_back(name);
  }

  return formatPortName(ports);
}

bool midiInput::read_message() {
  const double since_last = midiIn->getMessage(&msgQueue);
  if (msgQueue.empty()) {
    return false;
  }
  // it can seem to come a frame early, as the clock only starts with the frame after the first note
  const double frame = ctr.livePlayOffset - frame_begin;
  event_time = std::clamp(event_time + since_last * UNIT_TPS, frame_begin - frame, ctr.livePlayOffset);

  // echoing into the port being read from would feed every message straight back in
  if (ctr.output.get_port_name() != port_name) {
    ctr.output.sendMessage(&msgQueue);
  }
  return true;
}

void midiInput::handle_message() {
  constexpr int all_sound_off = 120;
  constexpr int all_notes_off = 123;
  const int status = msgQueue[0] & 0xF0;
  if (msgQueue.size() > 2 && any_of(status, 0x80, 0x90)) {
    // a press without velocity is a release
    if (status == 0x90 && msgQueue[2] != 0) {
      press_key(msgQueue[1], msgQueue[2]);
    }
    else if (!is_late_release(msgQueue[1])) {
      release_key(msgQueue[1]);
    }
  }
  else if (msgQueue.size() > 2 && status == 0xB0) {
    if (msgQueue[1] == PEDAL_CONTROLLER) {
      set_pedal(msgQueue[2]);
    }
    else if (msgQueue[1] == all_sound_off || msgQueue[1] >= all_notes_off) {
      release_all();
    }
  }
}

void midiInput::set_pedal(int depth) {
  const bool down = depth >= PEDAL_DOWN;
  if (!down) {
    for (int idx : ringing) {
      note& n = noteStream.notes[idx];
      n.ring = event_time - n.x;
    }
    ringing.clear();
  }

  // the clock starts with the first note
  const double time = noteCount == 0 ? 0 : event_time;
  auto& spans = noteStream.pedal_spans;
  if (down && !pedal_down) {
    spans.push_back({time, never});
  }
  else if (!down && pedal_down && !spans.empty()) {
    spans.back().end = time;
    if (spans.back().begin >= time) {
      spans.pop_back();
    }
  }
  add_pedal_change(noteStream.pedal_depths, time, depth);
  pedal_down = down;
  pedal_depth = depth;
}

void midiInput::end_ring(int key) {
  std::erase_if(ringing, [&](int idx) {
    note& n = noteStream.notes[idx];
    if (n.y == key) {
      n.ring = event_time - n.x;
    }
    return n.y == key;
  });
}

void midiInput::press_key(int key, int velocity) {
  // the first note starts the clock
  if (noteCount == 0) {
    ctr.livePlayOffset -= frame_begin;
    event_time = 0;
    frame_begin = 0;
  }

  // a key can't be pressed again without a release in between
  if (const int held = findNoteIndex(key); held >= 0) {
    if (event_time - noteStream.notes[held].x < double_time) {
      return;
    }
    release_key(key);
    struck_held = noteCount;
  }

  end_ring(key);

  end_rest();
  if (ctr.option.get(OPTION::FOLLOW_TEMPO_LIVE)) {
    tracker.add_note(event_time / UNIT_TPS, key);
  }

  note n;
  n.x = event_time;
  n.y = key;
  n.velocity = velocity;
  n.isOn = true;
  n.measure = noteStream.measureMap.size() - 1;
  n.number = noteCount;
  n.duration = min_duration;
  n.tickDuration = 1;
  n.findSize(noteStream.getTickSet());

  // the partition finder requires the note to be present
  noteStream.notes.push_back(n);
  ++numOn;

  // hands are found at the end of the frame
  unassigned.push_back(noteCount);

  // update last index only AFTER track splitter
  ++noteCount;
  noteStream.setNoteCount(noteCount);
  noteStream.drop_lines(n.number);
  notes_changed = true;
}

void midiInput::release_key(int key) {
  const int idx = findNoteIndex(key);
  if (idx < 0) {
    return;
  }
  note& n = noteStream.notes[idx];
  n.isOn = false;
  n.duration = std::max(min_duration, event_time - n.x);
  key_released = true;
  if (pedal_down) {
    ringing.push_back(idx);
  }
  --numOn;
  noteStream.drop_lines(idx);
  notes_changed = true;
}

bool midiInput::is_late_release(int key) const {
  const int idx = findNoteIndex(key);
  return idx >= 0 && idx == struck_held && event_time - noteStream.notes[idx].x < late_release_time;
}

void midiInput::release_all() {
  for (int i = noteCount - 1; i >= 0 && numOn > 0; --i) {
    if (noteStream.notes[i].isOn) {
      release_key(noteStream.notes[i].y);
    }
  }
}

bool midiInput::use_classifier() {
  return ctr.option.get(OPTION::TRACK_DIVISION_LIVE) && ctr.option.get(OPTION::USE_LSTM) &&
         classifier->ready(CLASSIFIER::LIVE);
}

void midiInput::assign_hands() {
  // keys still down from the chord before can look like part of the next one until released
  const bool revise = key_released && !use_classifier();
  key_released = false;
  if (unassigned.empty() && undecided.empty() && !revise) {
    return;
  }

  // first guesses for this frame's notes, and final decisions for notes old enough to look ahead
  vector<live_query> queries;
  vector<int> waiting;
  for (int idx : unassigned) {
    queries.push_back({idx, (ctr.livePlayOffset - noteStream.notes[idx].x) / UNIT_TPS});
  }
  for (int idx : undecided) {
    const double elapsed = (ctr.livePlayOffset - noteStream.notes[idx].x) / UNIT_TPS;
    if (elapsed >= decision_delay) {
      queries.push_back({idx, elapsed});
    }
    else {
      waiting.push_back(idx);
    }
  }
  if (queries.empty() && !revise) {
    return;
  }

  const vector<int> hands =
      use_classifier() ? classifier->classify_live(noteStream.notes, queries) : vector<int>();
  if (hands.size() != queries.size() || revise) {
    int first = noteCount;
    for (int idx : unassigned) {
      add_to_track(idx, 0);
      first = std::min(first, idx);
    }
    if (ctr.option.get(OPTION::TRACK_DIVISION_LIVE)) {
      while (first > open_note && ctr.livePlayOffset - noteStream.notes[first - 1].x < revise_time) {
        --first;
      }
      const vector<int> tracks = find_hand_tracks(noteStream.notes, first);
      for (int idx = first; idx < noteCount; ++idx) {
        move_to_track(idx, tracks[idx - first]);
      }
    }
    unassigned.clear();
    undecided.clear();
    return;
  }

  for (int q = 0; q < static_cast<int>(queries.size()); ++q) {
    const int idx = queries[q].index;
    if (q < static_cast<int>(unassigned.size())) {
      add_to_track(idx, hands[q]);
      if (queries[q].lookahead < decision_delay) {
        waiting.push_back(idx);
      }
    }
    else if (idx >= open_note) {
      // a closed measure is already final on the sheet, so its notes keep their first guess
      move_to_track(idx, hands[q]);
    }
  }
  unassigned.clear();
  undecided.swap(waiting);
}

void midiInput::add_to_track(int idx, int hand) {
  noteStream.notes[idx].track = hand;
  noteStream.getTracks()[hand].insert(idx);
}

void midiInput::move_to_track(int idx, int hand) {
  if (noteStream.notes[idx].track == hand) {
    return;
  }
  noteStream.getTracks()[noteStream.notes[idx].track].remove(idx);
  add_to_track(idx, hand);
  noteStream.drop_lines(idx);
  notes_changed = true;
}

void midiInput::updatePosition() {
  for (int i = noteCount - 1, held = 0; i >= 0 && held < numOn; --i) {
    note& n = noteStream.notes[i];
    if (n.isOn) {
      n.duration = std::max(min_duration, ctr.livePlayOffset - n.x);
      ++held;
    }
  }
  std::erase_if(ringing, [&](int idx) {
    note& n = noteStream.notes[idx];
    n.ring = ctr.livePlayOffset - n.x;
    return n.ring > n.duration + LONGEST_RING;
  });
}

int midiInput::find_open_tick() const {
  // where the first open measure begins
  if (open_measure == 0) {
    return 0;
  }
  const measureController& last = noteStream.measureMap[open_measure - 1];
  return last.getTick() + last.getTickLen();
}

void midiInput::add_measure(const vector<double>& beats, int meter) {
  auto& measures = noteStream.measureMap;
  const unsigned int index = measures.size();
  const int count = beats.size() - 1;
  const int tick = index == 0 ? 0 : measures.back().getTick() + measures.back().getTickLen();

  // a measure keeps its key when it is set out again
  if (index >= measure_keys.size()) {
    measure_keys.push_back(find_next_key());
    if (open_measure == 0) {
      std::ranges::fill(measure_keys, measure_keys.back());
    }
  }
  measureController* last = index > 0 ? &measures.back() : nullptr;
  keySig key(measure_keys[index], false, tick);
  const timeSig time = meter == 3 && bar_in_two ? timeSig(6, 8, tick) : timeSig(meter, 4, tick);
  measureController measure(index + 1, beats.front(), tick, count * LIVE_TPQ, time, key);
  measure.beats = beats;
  measure.looseness = tracker.find_looseness();
  if (last == nullptr || !(last->currentTime == time)) {
    measure.timeSignatures.push_back(time);
  }
  if (last == nullptr || !(last->currentKey == key)) {
    key.setPrev(last != nullptr ? &last->currentKey : nullptr);
    measure.keySignatures.push_back(key);
  }
  measures.push_back(measure);
}

void midiInput::find_live_bars() {
  // the notes since the last silence tell where bars begin, once they are clear enough about it
  if (!tracker.is_following() || !notes_changed) {
    return;
  }
  vector<beat_note> played;
  for (int i = bar_note; i < noteCount; ++i) {
    const note& n = noteStream.notes[i];
    played.push_back({(n.tick - bar_tick) / static_cast<double>(LIVE_TPQ),
                      n.tickDuration / static_cast<double>(LIVE_TPQ), n.y});
  }
  const bar_start start = {bar_tick == 0 ? 0 : bar_meter, bar_goes_on};
  live_bars = find_bars(played, start, live_bars.empty() ? bar{} : live_bars.back(), &bar_lead);
  bar_in_two = are_in_two(played, live_bars, bar_in_two);
}

bool midiInput::are_bars_clear() const {
  constexpr double clear_lead = 6;
  constexpr int longest_first = 64;  // beats to wait at the start of bars
  constexpr int longest = 8;
  const int most = find_open_tick() == bar_tick && !bar_goes_on ? longest_first : longest;
  const bool is_clear = bar_lead >= clear_lead && (open_measure > 0 || keys.is_known());
  return live_bars.empty() || is_clear || tracker.find_position(ctr.livePlayOffset / UNIT_TPS) > most;
}

void midiInput::start_bars(bool goes_on) {
  // counts on from the first open measure
  bar_meter = live_bars.empty() ? bar_meter : live_bars.back().beats;
  bar_tick = find_open_tick();
  bar_note = open_note;
  bar_goes_on = goes_on;
  live_bars.clear();
}

void midiInput::add_measures(double until) {
  // from the first open one to the one a time is in
  auto& measures = noteStream.measureMap;
  while (measures.size() > static_cast<unsigned int>(open_measure)) {
    measures.pop_back();
  }
  const double end = until / UNIT_TPS;
  for (int first = 0; first == 0 || measures.back().beats.back() <= until;) {
    const int tick = measures.empty() ? 0 : measures.back().getTick() + measures.back().getTickLen();
    const int count = live_bars.empty() ? bar_meter : find_bar_beats(live_bars, (tick - bar_tick) / LIVE_TPQ);
    vector<double> beats = tracker.find_beats(end, first + count + 1);
    beats = {beats.begin() + first, beats.begin() + first + count + 1};
    if (resting && end > beats.back()) {
      // the last measure lasts until the next note
      const double length = end - beats.front();
      for (int i = 1; i <= count; ++i) {
        beats[i] = beats.front() + i * length / count;
      }
    }
    for (double& beat : beats) {
      beat *= UNIT_TPS;
    }
    // an upbeat is a short measure
    const bool is_upbeat =
        !live_bars.empty() && tick == bar_tick && !bar_goes_on && live_bars.front().begin < 0;
    add_measure(beats, is_upbeat ? std::max(count, live_bars.front().beats) : count);
    first += count;
    if (resting) {
      break;
    }
  }
}

void midiInput::follow_tempo() {
  constexpr double fixed_period = 60.0 / DEFAULT_TEMPO;
  if (!ctr.option.get(OPTION::FOLLOW_TEMPO_LIVE) &&
      (tracker.is_following() || tracker.find_period() != fixed_period)) {
    tracker.start(tracker.find_beats(0).front(), fixed_period);
    start_bars();
    set_out_time = never;
  }
}

void midiInput::end_rest() {
  // the next note starts a measure
  if (resting) {
    auto& sheet = noteStream.sheetData;
    while (sheet.getDisplayMeasureCount() > static_cast<unsigned int>(open_measure)) {
      sheet.pop_live_measure();
    }
    add_measures(event_time);
    sheet_changed = sheet.lay_out_live(noteStream) || sheet_changed;
    ++open_measure;
    start_bars();
    tracker.start(event_time / UNIT_TPS, tracker.find_period());
    resting = false;
  }
}

bool midiInput::is_set_out_due() const {
  // a held note rarely changes the sheet from one frame to the next
  constexpr double step = 0.05 * UNIT_TPS;
  const auto& measures = noteStream.measureMap;
  const double now = ctr.livePlayOffset;
  return notes_changed || now < set_out_time || now >= set_out_time + step ||
         measures.size() != noteStream.sheetData.getDisplayMeasureCount() ||
         (!resting && measures.back().beats.back() <= now);
}

void midiInput::set_out_measures() {
  auto& measures = noteStream.measureMap;
  const double now = ctr.livePlayOffset;
  set_out_time = now;
  auto& sheet = noteStream.sheetData;
  while (sheet.getDisplayMeasureCount() > static_cast<unsigned int>(open_measure)) {
    sheet.pop_live_measure();
  }
  const int open_tick = find_open_tick();
  const auto find_tick = [&](double x) {
    return open_tick + static_cast<int>(std::lround(tracker.find_position(x / UNIT_TPS) * LIVE_TPQ));
  };
  const auto place_note = [&](note& n) {
    n.tickDuration = std::max(1, find_tick(n.x + n.duration) - n.tick);
    n.findSize(noteStream.getTickSet());
  };
  for (int i = open_note; i < noteCount; ++i) {
    noteStream.notes[i].tick = find_tick(noteStream.notes[i].x);
    place_note(noteStream.notes[i]);
  }
  for (int i : open_ties) {
    place_note(noteStream.notes[i]);
  }

  // measures reach up to the present, and one further when a note is early for it
  find_live_bars();
  add_measures(now);
  if (noteCount > open_note && sheet.is_early(noteStream, measures.size() - 1, noteStream.notes.back())) {
    add_measures(measures.back().beats.back());
  }

  measures[open_measure].tie_in_notes = open_ties;
  sheet.link_measures(noteStream, open_measure, open_note);
  spell_notes(noteStream.notes, open_note, measures);
  sheet_changed = sheet.lay_out_live(noteStream) || sheet_changed;
}

void midiInput::keep_measures() {
  auto& measures = noteStream.measureMap;
  const double now = ctr.livePlayOffset;
  const auto count_beats = [&]() { return static_cast<int>(measures[open_measure].beats.size()) - 1; };
  const auto keep_measure = [&]() {
    tracker.keep_beats(count_beats());
    open_note += measures[open_measure].notes.size();
    ++open_measure;
    open_ties = measures[open_measure].tie_in_notes;
  };
  const auto is_last = [&]() { return open_measure + 1 >= static_cast<int>(measures.size()); };
  while (!resting && !is_last() && are_bars_clear() && tracker.is_settled(count_beats(), now / UNIT_TPS)) {
    if (set_out_time != now) {
      set_out_measures();
      continue;
    }
    keep_measure();
  }

  // what was played long ago no longer matters
  constexpr int longest_bars = 256 * LIVE_TPQ;
  if (find_open_tick() - bar_tick > longest_bars && numOn == 0) {
    start_bars(true);
  }

  // a whole measure of silence goes on until the next note
  if (resting || !tracker.is_following() || numOn > 0 || is_last()) {
    return;
  }
  double silent = 0;
  for (int i = noteCount - 1; i >= 0 && i >= noteCount - 128; --i) {
    silent = std::max(silent, noteStream.notes[i].x + noteStream.notes[i].duration);
  }
  if (measures[measures.size() - 2].getLocation() > silent) {
    if (set_out_time != now) {
      set_out_measures();
    }
    while (open_measure + 2 < static_cast<int>(measures.size())) {
      keep_measure();
    }
    tracker.start(measures[open_measure].getLocation() / UNIT_TPS, tracker.find_period());
    resting = true;
  }
}

int midiInput::findNoteIndex(int key) const {
  // a release belongs to the latest press of that key that is still held
  for (int i = noteCount - 1; i >= 0; i--) {
    if (noteStream.notes[i].y == key && noteStream.notes[i].isOn) {
      return i;
    }
  }
  return -1;
}

void midiInput::update() {
  if (!ctr.getLiveState()) {
    // empty midi queue
    if (midiIn != nullptr) {
      do {
        midiIn->getMessage(&msgQueue);
      } while (!msgQueue.empty());
    }
    return;
  }

  frame_begin = ctr.livePlayOffset;
  ctr.livePlayOffset += ctr.window.get_frame_time() * UNIT_TPS;
  if (midiIn != nullptr && midiIn->isPortOpen()) {
    // a flood of input (or a loop back from the output) is spread over frames instead of stalling one
    constexpr int max_events_per_frame = 1024;
    for (int read = 0; read < max_events_per_frame && read_message(); ++read) {
      handle_message();
    }
  }
  if (noteCount == 0) {
    ctr.livePlayOffset = 0;
    event_time = 0;
  }
  tracker.set_grid(noteStream.sheetData.find_grid());
  tracker.update();
  follow_tempo();
  updatePosition();
  assign_hands();
  if (is_set_out_due()) {
    set_out_measures();
  }
  keep_measures();

  notes_changed = false;
  if (ctr.renderSheet && sheet_changed) {
    noteStream.sheetData.findSheetPages();
    sheet_changed = false;
  }
}

int midiInput::find_tempo() const { return std::lround(60 / tracker.find_period()); }

int midiInput::findKeySig() const { return keys.find_key(); }

int midiInput::find_next_key() {
  // of a measure about to be added, from those before it
  pitch_counts counts = {};
  for (; key_note < noteCount; ++key_note) {
    ++counts[noteStream.notes[key_note].y % TONIC_COUNT];
  }
  keys.add_measure(counts);
  return keys.find_key();
}
