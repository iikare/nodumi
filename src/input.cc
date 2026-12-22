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

// a measure is final once this much time has passed after it
constexpr double settle_time = 0.15 * UNIT_TPS;

// a key pressed twice this close together is one note sent on two channels
constexpr double double_time = 0.005 * UNIT_TPS;
constexpr double min_duration = 0.002 * UNIT_TPS;

}  // namespace

midiInput::midiInput() : midiIn(nullptr), msgQueue(0), numPort(0), curPort(-1), noteCount(0), numOn(0) {
  midiIn = make_unique<RtMidiIn>(RtMidi::UNSPECIFIED, client_name);
  if (midiIn == nullptr) {
    logW(LL_WARN, "unable to initialize MIDI input");
  }
  classifier = make_unique<inputClassifier>();

  for (auto& t : noteStream.getTracks()) {
    t.setNoteVector(&noteStream.notes);
  }

  reset_keys();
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
  }

  // ports are numbered as listed in the menu, which leaves out this app's own output
  getPorts();
  if (port < 0 || port >= static_cast<int>(port_map.size())) {
    logW(LL_WARN, "unable to open port number", port);
    return;
  }

  port_name = midiIn->getPortName(port_map[port]);
  midiIn->openPort(port_map[port], port_name);
  midiIn->ignoreTypes(false, false, false);

  curPort = port;
  midiIn->getMessage(&msgQueue);

  if (!pauseEvent) {
    logW(LL_INFO, "[IN] opened port", port);
  }
}

void midiInput::resetInput(bool keepPort) {
  ctr.livePlayOffset = 0;
  if (!keepPort) {
    midiIn->closePort();
  }
  msgQueue.clear();
  event_time = 0;
  frame_begin = 0;
  open_measure = 0;
  open_note = 0;
  measure_keys.clear();
  noteCount = 0;
  numOn = 0;

  reset_keys();

  noteStream.clear();
  noteStream.notes.clear();
  noteStream.measureMap.clear();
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

void midiInput::reset_keys() {
  match.clear();
  for (int key = KEYSIG_C; key < KEYSIG_NONE; ++key) {
    // seven accidentals are always fewer in the key that sounds the same
    if (!any_of(key, KEYSIG_CSHARP, KEYSIG_CFLAT)) {
      match.push_back(make_pair(0, keySig(key, false, 0)));
    }
  }
}

void midiInput::resetStream() {
  noteStream.setTPQ(LIVE_TPQ);
  noteStream.buildTickSet();
  noteStream.sheetData.reset();
  add_measure(0);
}

void midiInput::pauseInput() {
  midiIn->closePort();
  release_all();
}

void midiInput::resumeInput() {
  if (midiIn->isPortOpen() || curPort == -1) {
    return;
  }
  // devices can change places in the list
  const string name = port_name;
  getPorts();
  for (int port = 0; port < static_cast<int>(port_map.size()); port++) {
    if (midiIn->getPortName(port_map[port]) == name) {
      openPort(port, true);
      return;
    }
  }
  logW(LL_WARN, "input port is gone:", name);
}

vector<string> midiInput::getPorts() {
  vector<string> ports;
  port_map.clear();
  numPort = midiIn->getPortCount();
  for (int i = 0; i < numPort; i++) {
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
    else {
      release_key(msgQueue[1]);
    }
  }
  else if (msgQueue.size() > 2 && status == 0xB0 &&
           (msgQueue[1] == all_sound_off || msgQueue[1] >= all_notes_off)) {
    release_all();
  }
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
  }

  note n;
  n.x = event_time;
  n.y = key;
  n.velocity = velocity;
  n.isOn = true;
  n.measure = noteStream.measureMap.size() - 1;
  n.number = noteCount;
  n.duration = min_duration;
  n.tick = find_tick(n.x);
  n.tickDuration = 1;
  n.findSize(noteStream.getTickSet());

  // each note counts for the keys it belongs to until enough others have followed
  constexpr int keysig_match_limit = 32;
  const auto count_key = [](int pitch, pair<int, keySig>& m, int sign) {
    const int step = (pitch + TONIC_COUNT - m.second.getIndex()) % TONIC_COUNT;
    m.first += any_of(step, 0, 2, 4, 5, 7, 9, 11) ? sign : -sign;
  };
  for (auto& m : match) {
    count_key(key, m, 1);
    if (noteCount >= keysig_match_limit) {
      count_key(noteStream.notes[noteCount - keysig_match_limit].y, m, -1);
    }
  }

  // the partition finder requires the note to be present
  noteStream.notes.push_back(n);
  ++numOn;

  if (use_classifier()) {
    // the classifier runs at the end of the frame, once every note of a chord has arrived
    unassigned.push_back(noteCount);
  }
  else {
    add_to_track(noteCount, ctr.option.get(OPTION::TRACK_DIVISION_LIVE) ? findTrack(n, noteStream) : 0);
  }

  // update last index only AFTER track splitter
  ++noteCount;
  noteStream.setNoteCount(noteCount);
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
  --numOn;
  notes_changed = true;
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
  if (unassigned.empty() && undecided.empty()) {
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
  if (queries.empty()) {
    return;
  }

  const vector<int> hands =
      use_classifier() ? classifier->classify_live(noteStream.notes, queries) : vector<int>();
  if (hands.size() != queries.size()) {
    // without the classifier, new notes fall back to findTrack and earlier ones keep their first guess
    for (int idx : unassigned) {
      add_to_track(idx, ctr.option.get(OPTION::TRACK_DIVISION_LIVE)
                            ? findTrack(noteStream.notes[idx], noteStream)
                            : 0);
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
}

double midiInput::find_tick(double x) const {
  const auto& measures = noteStream.measureMap;
  int m = measures.size() - 1;
  while (m > 0 && measures[m].getLocation() > x) {
    --m;
  }
  return measures[m].getTick() +
         (x - measures[m].getLocation()) / measures[m].duration * measures[m].getTickLen();
}

void midiInput::add_measure(double location) {
  constexpr int beats = 4;
  auto& measures = noteStream.measureMap;
  const unsigned int index = measures.size();
  const double length = beats * 60.0 / DEFAULT_TEMPO * UNIT_TPS;
  const int tick = index == 0 ? 0 : measures.back().getTick() + measures.back().getTickLen();

  // a measure keeps its key when it is set out again
  if (index >= measure_keys.size()) {
    measure_keys.push_back(find_next_key());
  }
  keySig* last_key = index > 0 ? &measures.back().currentKey : nullptr;
  keySig key(measure_keys[index], false, tick);
  measureController m(index + 1, location, tick, beats * LIVE_TPQ, timeSig(beats, 4, tick), key);
  m.duration = length;
  measures.push_back(m);
  if (index == 0) {
    measures.back().timeSignatures.push_back(measures.back().currentTime);
  }
  if (last_key == nullptr || !(*last_key == key)) {
    key.setPrev(last_key);
    measures.back().keySignatures.push_back(key);
  }
}

void midiInput::set_out_measures() {
  auto& measures = noteStream.measureMap;
  auto& sheet = noteStream.sheetData;
  while (sheet.getDisplayMeasureCount() > static_cast<unsigned int>(open_measure)) {
    sheet.popMeasure();
  }
  while (measures.size() > static_cast<unsigned int>(open_measure) + 1) {
    measures.pop_back();
  }

  // measures reach up to the present, and one further when a note is early for it
  const double now = ctr.livePlayOffset;
  while (now >= measures.back().getLocation() + measures.back().duration) {
    add_measure(measures.back().getLocation() + measures.back().duration);
  }
  for (int i = open_note; i < noteCount; ++i) {
    note& n = noteStream.notes[i];
    n.tick = std::lround(find_tick(n.x));
  }
  if (noteCount > open_note && sheet.is_early(noteStream, measures.size() - 1, noteStream.notes.back())) {
    add_measure(measures.back().getLocation() + measures.back().duration);
  }
  const auto find_size = [&](int i) {
    note& n = noteStream.notes[i];
    n.tickDuration = std::max(1l, std::lround(find_tick(n.x + n.duration)) - n.tick);
    n.findSize(noteStream.getTickSet());
  };
  for (int i = open_note; i < noteCount; ++i) {
    find_size(i);
  }
  for (int i : measures[open_measure].tie_in_notes) {
    find_size(i);
  }

  sheet.link_measures(noteStream, open_measure, open_note);
  spell_notes(noteStream.notes, open_note, measures);
  for (unsigned int m = open_measure; m < measures.size(); ++m) {
    sheet.disectMeasure(measures[m]);
  }

  while (open_measure + 1 < static_cast<int>(measures.size()) &&
         now >= measures[open_measure].getLocation() + measures[open_measure].duration + settle_time) {
    open_note += measures[open_measure].notes.size();
    ++open_measure;
  }
}

int midiInput::findNoteIndex(int key) {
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
    do {
      midiIn->getMessage(&msgQueue);
    } while (!msgQueue.empty());
    return;
  }

  frame_begin = ctr.livePlayOffset;
  ctr.livePlayOffset += ctr.window.get_frame_time() * UNIT_TPS;
  if (midiIn->isPortOpen()) {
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
  updatePosition();
  assign_hands();
  set_out_measures();

  if (notes_changed) {
    for (auto& t : noteStream.getTracks()) {
      t.buildChordMap();
    }
    noteStream.buildLineMap();
    notes_changed = false;
  }
  if (ctr.renderSheet) {
    noteStream.sheetData.findSheetPages();
  }
}

int midiInput::findKeySig() const {
  const auto best = std::ranges::max_element(match, {}, &pair<int, keySig>::first);
  return noteCount ? best->second.getKey() : KEYSIG_C;
}

int midiInput::find_next_key() const {
  // the key only changes when another fits clearly better
  constexpr int least_notes = 12;
  constexpr int least_lead = 8;
  const int current = measure_keys.empty() ? KEYSIG_C : measure_keys.back();
  const auto best = std::ranges::max_element(match, {}, &pair<int, keySig>::first);
  const auto now = std::ranges::find_if(match, [&](const auto& m) { return m.second.getKey() == current; });
  return noteCount >= least_notes && best->first - now->first >= least_lead ? best->second.getKey() : current;
}
