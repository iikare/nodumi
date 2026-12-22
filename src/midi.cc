#include "midi.h"

#include <algorithm>
#include <limits>
#include <set>
#include <thread>
#include <utility>

#include "data.h"
#include "define.h"
#include "enum.h"
#include "misc.h"
#include "sheetctr.h"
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

void midi::buildLineMap() {
  lines.clear();

  // each track's lines are already in onset order
  for (const auto& track : tracks) {
    const auto middle = lines.insert(lines.end(), track.lines.begin(), track.lines.end());
    std::inplace_merge(lines.begin(), middle, lines.end(),
                       [](const lineData& a, const lineData& b) { return a.x_l < b.x_l; });
  }
}

void midi::buildTickSet() {
  if (!tpq) {
    logW(LL_CRIT, "MIDI lacks TPQ marker");
    return;
  }

  // logQ("real TPQ:", tpq);

  for (int pos = 0; pos < tickNoteTransformLen; ++pos) {
    // logQ(pos, "maps to TICK VALUE", tpq*tickNoteTransform[pos]);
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
  // messages at the same time keep the file's order
  std::stable_sort(message.begin(), message.end(),
                   [](const auto& a, const auto& b) { return a.first < b.first; });
}

int midi::findMeasure(double offset) const {
  // nothing is loaded, as after a file that failed to load
  if (offset <= 0 || measureMap.empty()) {
    // logQ("bad offset", offset);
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
  if (timeSignatureMap.size() != 0 && timeSignatureMap[timeSignatureMap.size() - 1].second == timeSignature) {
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
      // logQ("skipped duplicate keysig at position", position, "v.", keySignature.getTick());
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

int midi::findKeySig() {
  vector<pair<int, keySig>> match(KEYSIG_NONE - 2);

  for (int ch = 0; auto& m : match) {
    // exclude 7flat/sharp
    int k_t = KEYSIG_C + ch;
    if (any_of(k_t, KEYSIG_CSHARP, KEYSIG_CFLAT)) {
      ch++;
      k_t++;
    }

    m = make_pair(0, keySig(k_t, 0, 0));
    ch++;
  }

  for (auto& m : match) {
    for (const auto& n : notes) {
      int y_norm = n.y + 12 * 12;
      int ks_idx = (y_norm - m.second.getIndex()) % 12;

      bool on_key = any_of(ks_idx, 0, 2, 4, 5, 7, 9, 11);
      on_key ? m.first++ : m.first--;
    }
  }

  // for (const auto& m : match) { logQ(m.first, "-", m.second.getLabel()); }
  auto max_it = std::max_element(match.begin(), match.end(),
                                 [&](const auto& a, const auto& b) { return a.first < b.first; });
  return max_it->second.getKey();
  // return KEYSIG_C;
}

void midi::build_time_index() {
  note_times.build(notes, [](const note& n) { return n.x; }, [](const note& n) { return n.x + n.duration; });
  line_times.build(lines, [](const lineData& l) { return l.x_l; }, [](const lineData& l) { return l.x_r; });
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
  lines.clear();
  note_times.clear();
  line_times.clear();
  tempoMap.clear();
  tracks.clear();
  trackHeightMap.clear();
  measureMap.clear();
  numbered_measures.clear();
  number_checked = 0;
  timeSignatureMap.clear();
  keySignatureMap.clear();

  tickSet.clear();
  itemStartSet.clear();

  sheetData.reset();

  velocityBounds = make_pair(127, 0);

  noteCount = 0;
  trackCount = 0;
  single_track = false;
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
  lastTime = midifile.getFileDurationInSeconds() * UNIT_TPS;
  lastTick = midifile.getFileDurationInTicks();

  buildTickSet();

  vector<pair<double, int>> trackInfo;

  for (int i = 0; i < trackCount; i++) {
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
  single_track = trackCount == 1;
  tracks.resize(trackCount);

  // sort(trackInfo.begin(), trackInfo.end());
  notes.resize(noteCount);
  int idx = 0;

  for (unsigned int track = 0; track < trackInfo.size(); track++) {
    int i = trackInfo[track].second;
    for (int j = 0; j < midifile.getEventCount(i); j++) {
      if (midifile[i][j].isNoteOn()) {
        notes[idx].number = idx;
        notes[idx].tick = midifile[i][j].tick;
        notes[idx].tickDuration = midifile[i][j].getTickDuration();
        notes[idx].track = track;
        notes[idx].duration = midifile[i][j].getDurationInSeconds() * UNIT_TPS;
        notes[idx].x = midifile[i][j].seconds * UNIT_TPS;
        notes[idx].y = midifile[i][j].getKeyNumber();
        notes[idx].velocity = midifile[i][j][2];

        velocityBounds.first = min(notes[idx].velocity, velocityBounds.first);
        velocityBounds.second = max(notes[idx].velocity, velocityBounds.second);

        notes[idx].findSize(tickSet);
        tracks.at(notes[idx].track).insert(idx);
        idx++;
      }
    }
  }

  if (ctr.option.get(OPTION::TRACK_DIVISION_MIDI) && trackCount == 1) {
    logW(LL_INFO, "MIDI track division enabled - performing division");

    trackCount = 2;
    tracks.push_back(tracks[0]);
    for (auto& t : tracks) {
      t.reset();
    }

    // the classifier sees the whole file at once, findTrack is the fallback without it
    const vector<int> hands =
        ctr.option.get(OPTION::USE_LSTM) ? ctr.input.classify_file(notes) : vector<int>();
    for (int idx = 0; auto& n : notes) {
      n.track = hands.empty() ? findTrack(n, *this) : hands[idx];
      // logQ(n.track);
      // logQ(tracks.at(n.track).getNoteCount());
      tracks.at(n.track).insert(idx);
      idx++;
    }
  }

  midifile.joinTracks();
  midifile.sortTracks();

  thread message_thread = thread(&midi::buildMessageMap, this, std::ref(midifile));
  // buildMessageMap(midifile);

  for (int i = 0; i < midifile.getEventCount(0); i++) {
    if (midifile[0][i].isTempo()) {
      tempoMap.push_back(make_pair(midifile[0][i].seconds * UNIT_TPS, midifile[0][i].getTempoBPM()));
    }
    if (midifile[0][i].isTimeSignature()) {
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
      // logQ(LL_INFO, "key sig at event", i);
      keySig tmpKS =
          eventToKeySignature((int)midifile[0][i][3], (bool)midifile[0][i][4], midifile[0][i].tick);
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
      track_thread.emplace_back([&](trackController& f) { f.buildChordMap(); }, std::ref(tracks[i]));
      // logQ("#, S: {", i, tracks[i].getNoteCount(), "}");
    }
    else {
      // tracks[i].buildChordMap();
      st_track_idx.push_back(i);
    }
    // logQ("THREAD ID:", track_thread[i].get_id());
    // tracks[i].buildChordMap();
  }

  for (auto& i : st_track_idx) {
    tracks[i].buildChordMap();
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
  if (keySignatureMap.size() == 0) {
    int detect_ks_t = findKeySig();
    keySig detect_ks = keySig(detect_ks_t, 0, 0);

    logW(LL_INFO, "no key signatures detected, adding closest match -", detect_ks.getLabel());

    // keySignatureMap.push_back(make_pair(0,keySig(KEYSIG_C,0,0)));
    keySignatureMap.push_back(make_pair(0, detect_ks));
  }

  int cTick = 0;
  timeSig cTimeSig = timeSignatureMap[0].second;
  keySig cKeySig = keySignatureMap[0].second;
  idx = 0;
  int idxK = 0;

  int measureNum = 1;

  // barlines come in order, so each one's time is found from where the last one left off
  const MidiEventList& events = midifile[0];
  int event = 0;
  const auto find_seconds = [&](int tick) {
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

  // measureMap.reserve(4 * lastTick / (cTimeSig.getQPM() * tpq));
  measureMap.push_back(measureController(measureNum++, 0, 0, cTimeSig.getQPM() * tpq, cTimeSig, cKeySig));
  while (cTick < lastTick) {
    cTick += max(1, static_cast<int>(cTimeSig.getQPM() * tpq));

    while (idxK + 1 < static_cast<int>(keySignatureMap.size()) &&
           cTick >= keySignatureMap[idxK + 1].second.getTick()) {
      cKeySig = keySignatureMap[++idxK].second;
    }
    while (idx + 1 < static_cast<int>(timeSignatureMap.size()) &&
           cTick >= timeSignatureMap[idx + 1].second.getTick()) {
      cTimeSig = timeSignatureMap[++idx].second;
    }
    // logQ(measureNum, "to",cKeySig.getAcc());
    measureMap.push_back(measureController(measureNum++, find_seconds(cTick) * UNIT_TPS, cTick,
                                           cTimeSig.getQPM() * tpq, cTimeSig, cKeySig));
  }
  // the last one starts at the end, unless the file has no length
  if (measureMap.size() > 1) {
    measureMap.pop_back();
  }
  measureMap.shrink_to_fit();

  // auto itemStartCmp = [] (pair<int, int> a, pair<int, int> b) { return
  // a.first <= b.first; }; set<pair<int, int>, decltype(itemStartCmp)>
  // itemStartSet = {};
  for (int m = 0; auto& measure : measureMap) {
    // logQ(measure.getTick());
    itemStartSet.insert(make_pair(measure.getTick(), m++));
    // measure.clear();
  }

  for (auto& note : notes) {
    auto mIt = itemStartSet.upper_bound(make_pair(note.tick, 0));
    // measures have 0-based index, but 1-based for rendering
    int noteMeasure = (mIt != itemStartSet.begin() ? (--mIt)->second : 0);

    // logQ(note.tick, "has closest measure start", noteMeasure);
    note.measure = noteMeasure;
    measureMap[noteMeasure].addNote(note);
  }

  // carry notes held past a barline into the following measures
  sheetData.link_ties(*this);

  for (auto& ts : timeSignatureMap) {
    auto mIt = itemStartSet.upper_bound(make_pair(ts.second.getTick(), 0));
    // measures have 0-based index, but 1-based for rendering
    int tsMeasure = (mIt != itemStartSet.begin() ? (--mIt)->second : 0);

    // logQ("ts", ts.second.getTick(), "has closest measure start",
    // 1+tsMeasure); logQ("ts", ts.second.getTick(), "has value",
    // ts.second.getTop(), ts.second.getBottom());
    ts.second.setMeasure(tsMeasure);
    measureMap[tsMeasure].timeSignatures.push_back(ts.second);
  }

  for (auto& ks : keySignatureMap) {
    auto mIt = itemStartSet.upper_bound(make_pair(ks.second.getTick(), 0));
    // measures have 0-based index, but 1-based for rendering
    int ksMeasure = (mIt != itemStartSet.begin() ? (--mIt)->second : 0);

    // logQ("ks", ks.second.getAcc(),"@", ks.second.getTick(), "has closest measure start", 1+ksMeasure);
    ks.second.setMeasure(ksMeasure);
    measureMap[ksMeasure].keySignatures.push_back(ks.second);
  }

  // create sheet music position data
  for (/*int z = 0;*/ auto& measure : measureMap) {
    // logQ("measure",z+1,"at tick",measure.getTick());
    // if (measure.keySignatures.size() > 0) {
    // logQ("measure",z+1,"has INSIDE",measure.keySignatures[0].getAcc(),
    // measure.keySignatures[0].getTick());
    //}
    // logQ("measure",z+1,"has keysig",measure.currentKey.getAcc());
    // logQ("measure",z+1,"has timesig",measure.currentTime.getTop(),
    // measure.currentTime.getBottom());

    // z++;

    for (auto& note : measure.notes) {
      // map note position to key (only if on/off signature)
      notes[note].findKeyPos(measure.currentKey);
    }
    sheetData.disectMeasure(measure);
  }

  sheetData.findSheetPages();
  // for (int m = 0; auto& measure : measureMap) {
  // logQ(measure.notes.size(), "notes in measure", 1+m++);
  //}

  // build line vertex map
  buildLineMap();
  build_time_index();

  // lastTime = notes[getNoteCount() - 1].x + notes[getNoteCount() -
  // 1].duration; logII(LL_CRIT, (midifile.getFileDurationInTicks()) / (tpq * 4)
  // + 1); logII(LL_CRIT, measureMap.size());

  // logQ("total ks", keySignatureMap.size());

  message_thread.join();
}
