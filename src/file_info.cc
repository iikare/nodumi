#include "file_info.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <utility>

#include "define.h"
#include "misc.h"
#include "wrap.h"

using std::array;
using std::pair;

namespace {

constexpr int font_size = 18;
constexpr int small_size = 14;
constexpr int row_height = 23;
constexpr int small_row_height = 20;
constexpr int column_gap = 32;
constexpr int margin = 12;
constexpr int scroll_bar_width = 4;
constexpr int scroll_bar_gap = 10;
// where the values of the first page start
constexpr int value_x = 150;
constexpr const char* no_value = "N/A";

string get_label(const string& id) { return ctr.text.getString(id); }

string name_key(int key, bool is_flat) {
  constexpr const char* sharps[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  constexpr const char* flats[] = {"C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"};
  return (is_flat ? flats : sharps)[key % TONIC_COUNT] + std::to_string(key / TONIC_COUNT - 1);
}

string join_range(int low, int high) {
  return low == high ? std::to_string(low) : std::format("{} – {}", low, high);
}

string format_seconds(double seconds) { return std::format("{:.2f} s", seconds); }

// each value once, in the order they appear
string list_values(const vector<string>& values) {
  vector<string> shown;
  string result;
  for (const string& value : values) {
    if (!value.empty() && std::ranges::find(shown, value) == shown.end()) {
      shown.push_back(value);
      result += (result.empty() ? "" : ", ") + value;
    }
  }
  return result;
}

// breaks a text into lines, after a space or slash where there is one
vector<string> wrap_text(const string& text, float width, int size) {
  vector<string> lines;
  string line;
  size_t line_break = 0;
  float line_width = 0;
  for (size_t i = 0; i < text.size();) {
    if (text[i] == '\n') {
      lines.push_back(line);
      line.clear();
      line_break = 0;
      line_width = 0;
      i++;
      continue;
    }
    // a character can take several bytes
    size_t next = i + 1;
    while (next < text.size() && (text[next] & 0xC0) == 0x80) {
      next++;
    }
    const string character = text.substr(i, next - i);
    i = next;
    const float character_width = measureTextEx(character, size).x;
    if (line_width + character_width > width && !line.empty() && character != " ") {
      const string rest = line_break > 0 ? line.substr(line_break) : "";
      lines.push_back(line.substr(0, line.size() - rest.size()));
      line = rest;
      line_break = 0;
      line_width = measureTextEx(line, size).x;
    }
    line += character;
    line_width += character_width;
    if (character == " " || character == "/" || character == "\\") {
      line_break = line.size();
    }
  }
  lines.push_back(line);
  return lines;
}

void draw_right(const string& text, int right, int y, int size, const colorRGB& col) {
  drawTextEx(text, std::lround(right - measureTextEx(text, size).x), y, col, 255, size);
}

void draw_centered(const string& text, int center, int y, int size, const colorRGB& col) {
  drawTextEx(text, std::lround(center - measureTextEx(text, size).x / 2), y, col, 255, size);
}

// left and right edges of a bar
pair<int, int> find_bar(const rect& area, int count, int gap, int bar) {
  const double step = static_cast<double>(area.width + gap) / count;
  return {std::lround(area.x + bar * step), std::lround(area.x + (bar + 1) * step) - gap};
}

string find_format() {
  const string& bytes = ctr.get_midi();
  constexpr unsigned int format_byte = 9;
  const int format = bytes.size() > format_byte ? bytes[format_byte] : 0;
  return ctr.getFileType() == FILE_MKI ? std::format("MKI (MIDI format {})", format)
                                       : std::format("MIDI (format {})", format);
}

string find_resolution() {
  const string& bytes = ctr.get_midi();
  constexpr unsigned int division_byte = 12;
  if (bytes.size() > division_byte + 1 && (bytes[division_byte] & 0x80) != 0) {
    // frames per second are stored as a negative number
    const int frames = -static_cast<signed char>(bytes[division_byte]);
    const int ticks = static_cast<unsigned char>(bytes[division_byte + 1]);
    return std::format("{} FPS, {} ticks per frame", frames, ticks);
  }
  return std::format("{} PPQ", ctr.getStream().getTPQ());
}

string format_size(Uint64 bytes) {
  return bytes < 1000      ? std::format("{} B", bytes)
         : bytes < 1000000 ? std::format("{:.1f} kB", bytes / 1e3)
                           : std::format("{:.1f} MB", bytes / 1e6);
}

string format_date(SDL_Time time) {
  SDL_DateTime date;
  if (!SDL_TimeToDateTime(time, &date, true)) {
    return no_value;
  }
  return std::format("{:04}-{:02}-{:02} {:02}:{:02}", date.year, date.month, date.day, date.hour,
                     date.minute);
}

}  // namespace

void file_info::bar_chart::add(int bar, int color) {
  if (bar >= 0 && bar < bars && color >= 0 && color < colors) {
    counts[bar * colors + color]++;
    totals[bar]++;
  }
}

void file_info::reset() {
  stale = true;
  first_rows = {};
}

bool file_info::is_flat() const { return data.count > 0 && !ctr.find_key_sig(0).isSharp(); }

double file_info::get_length() const {
  return std::max(1e-3, ctr.getLiveState() ? data.end : ctr.getLastTime() / UNIT_TPS);
}

string file_info::name_part(int index) const {
  const vector<part_text>& texts = ctr.getStream().text.parts;
  if (texts.size() < 2 && ctr.getTrackCount() == 2) {
    return get_label(index == 0 ? "FILE_LEFT_HAND" : "FILE_RIGHT_HAND");
  }
  if (index < static_cast<int>(texts.size()) && !texts[index].name.empty()) {
    return texts[index].name;
  }
  return std::format("{} {}", get_label("FILE_TRACK"), index + 1);
}

void file_info::count_notes() {
  // held live notes still change
  if (!stale && !ctr.getLiveState()) {
    return;
  }
  stale = false;
  color_state = {};
  data = {};
  data.count = ctr.getNoteCount();

  const auto add = [](part& p, const note& n) {
    p.lowest = p.count == 0 ? n.y : std::min(p.lowest, n.y);
    p.highest = p.count == 0 ? n.y : std::max(p.highest, n.y);
    p.count++;
    p.velocity_sum += n.velocity;
  };
  const vector<note>& notes = ctr.getNotes();
  for (int i = 0; i < data.count; i++) {
    const note& n = notes[i];
    const int track = std::max(0, n.track);
    data.parts.resize(std::max<size_t>(data.parts.size(), track + 1));
    add(data.parts[track], n);
    add(data.all, n);
    if (!n.is_drum) {
      add(data.pitched, n);
      data.key_sum += n.y;
    }
    const double length = n.duration / UNIT_TPS;
    data.softest = i == 0 ? n.velocity : std::min(data.softest, n.velocity);
    data.loudest = i == 0 ? n.velocity : std::max(data.loudest, n.velocity);
    data.shortest = i == 0 ? length : std::min(data.shortest, length);
    data.longest = i == 0 ? length : std::max(data.longest, length);
    data.length_sum += length;
    data.end = std::max(data.end, n.x / UNIT_TPS + length);
  }
  count_chords();
  count_pedal();
  list_facts();
  list_changes();
}

void file_info::count_chords() {
  const vector<note>& notes = ctr.getNotes();
  // ends come before starts at the same time
  vector<pair<double, int>> changes;
  for (int i = 0; i < data.count; i++) {
    changes.push_back({notes[i].x, 1});
    changes.push_back({notes[i].x + notes[i].duration, -1});
  }
  std::ranges::sort(changes);
  int sounding = 0;
  vector<double> starts;
  unsigned int first_in_second = 0;
  for (const auto& [time, change] : changes) {
    sounding += change;
    data.most_sounding = std::max(data.most_sounding, sounding);
    if (change > 0) {
      starts.push_back(time);
      while (starts[first_in_second] <= time - UNIT_TPS) {
        first_in_second++;
      }
      data.most_per_second = std::max<int>(data.most_per_second, starts.size() - first_in_second);
    }
  }
}

void file_info::count_pedal() {
  constexpr int controller_type = 0xB;
  constexpr int sustain = 64;
  array<bool, 16> pressed = {};
  for (const auto& [time, bytes] : ctr.getStream().message) {
    if (bytes.size() < 3 || bytes[0] >> 4 != controller_type || bytes[1] != sustain) {
      continue;
    }
    bool& was_pressed = pressed[bytes[0] & 0xF];
    const bool is_pressed = bytes[2] >= 64;
    data.pedal_presses += is_pressed && !was_pressed ? 1 : 0;
    was_pressed = is_pressed;
  }
}

void file_info::count_colors(const note_scene& scene) {
  const int colors = scene.colors_off.size();
  const array<int, 4> state = {scene.color_mode + 1, scene.find_tonic(MIN_NOTE_IDX),
                               ctr.option.get(OPTION::SCALE_VELOCITY), colors};
  if (state == color_state) {
    return;
  }
  color_state = state;
  velocities = bar_chart(velocity_bars, colors);
  lengths = bar_chart(length_bars, colors);
  keys = bar_chart(KEY_COUNT, colors);
  pitches = bar_chart(TONIC_COUNT, colors);
  tracks = bar_chart(data.parts.size(), colors);
  // a bar covers at least a second
  density = bar_chart(std::clamp(static_cast<int>(std::ceil(get_length())), 1, most_density_bars), colors);
  for (int i = 0; i < data.count; i++) {
    const note& n = scene.notes[i];
    const int color = scene.find_color(i);
    velocities.add(n.velocity * velocity_bars / 128, color);
    // each bar has notes up to twice as long as the last, where the fifth starts at half a second
    const double octave = std::floor(std::log2(std::max(1e-3, n.duration / UNIT_TPS)));
    lengths.add(std::clamp(static_cast<int>(octave) + 5, 0, length_bars - 1), color);
    if (!n.is_drum) {
      keys.add(n.y, color);
      pitches.add(n.y % TONIC_COUNT, color);
    }
    tracks.add(std::max(0, n.track), color);
    const int bar = n.x / UNIT_TPS / get_length() * density.bars;
    density.add(std::clamp(bar, 0, density.bars - 1), color);
  }
}

void file_info::list_facts() {
  const bool live = ctr.getLiveState();
  const midi& stream = ctr.getStream();
  constexpr int value_width = ctr.fileWidth - 2 * margin - value_x - scroll_bar_gap;
  const auto add = [&](const string& id, const string& value) {
    string label = get_label(id);
    for (const string& line : wrap_text(value, value_width, font_size)) {
      data.rows.push_back({label, line});
      label.clear();
    }
  };
  const auto add_texts = [&](bool titles) {
    constexpr int title_type = 3;
    for (const text_line& line : stream.text.lines) {
      if ((line.type == title_type) == titles) {
        const string time = line.seconds >= 1 ? toMinutes(std::floor(line.seconds)) + "  " : "";
        add(std::format("FILE_TEXT_{}", line.type), time + line.text);
      }
    }
  };

  if (live) {
    add("FILE_TYPE", get_label("FILE_LIVE"));
  }
  else {
    std::error_code error;
    const std::filesystem::path path = std::filesystem::absolute(ctr.getFileFullPath(), error);
    add("FILE_PATH", error ? ctr.getFileFullPath() : path.lexically_normal().string());
    add_texts(true);
    add("FILE_TYPE", find_format());
    SDL_PathInfo info;
    const bool exists = SDL_GetPathInfo(ctr.getFileFullPath().c_str(), &info);
    add("FILE_SIZE", format_size(exists ? info.size : ctr.get_midi().size()));
    if (exists) {
      add("FILE_MODIFIED", format_date(info.modify_time));
    }
    add("FILE_RESOLUTION", find_resolution());
  }
  data.rows.push_back({});

  vector<string> times;
  vector<string> key_labels;
  for (const auto& measure : stream.measureMap) {
    times.push_back(std::format("{}/{}", measure.currentTime.getTop(), measure.currentTime.getBottom()));
    key_labels.push_back(ctr.getKeySigLabel(measure.getLocation()));
  }
  string tempo = ctr.getTempoLabel(ctr.timeOffset);
  if (!live && data.count > 0) {
    const auto [slowest, fastest] = stream.find_tempo_range();
    tempo = join_range(slowest, fastest) + " BPM";
  }
  const auto add_found = [&](const string& id, const string& value) {
    add(id, data.count > 0 && !value.empty() ? value : no_value);
  };
  add("FILE_LENGTH", toMinutes(std::floor(get_length())));
  add("FILE_MEASURE_COUNT", std::to_string(ctr.getMeasureCount()));
  add("FILE_TRACK_COUNT", std::to_string(ctr.getTrackCount()));
  add("FILE_NOTE_COUNT", std::to_string(data.count));
  add_found("FILE_TIME_SIGNATURE", list_values(times));
  add_found("FILE_KEY_SIGNATURE", list_values(key_labels));
  add_found("FILE_TEMPO", tempo);

  data.rows.push_back({});
  add_texts(false);
  if (data.rows.back() == fact()) {
    data.rows.pop_back();
  }
}

void file_info::list_changes() {
  const bool live = ctr.getLiveState();
  const auto& measures = ctr.getStream().measureMap;
  for (size_t i = 0; i < measures.size(); i++) {
    const measureController& measure = measures[i];
    const double start = measure.getLocation();
    int tempo = ctr.getTempo(start);
    if (live && i + 1 < measures.size()) {
      // measures played live have the tempo they were played at
      const double minutes = std::max(1.0, measures[i + 1].getLocation() - start) / UNIT_TPS / 60;
      tempo = std::lround(measure.currentTime.getQPM() / minutes);
    }
    measure_change change;
    change.values = {std::format("{}/{}", measure.currentTime.getTop(), measure.currentTime.getBottom()),
                     ctr.getKeySigLabel(start), std::format("{} BPM", tempo)};
    bool any = false;
    for (unsigned int v = 0; v < change.values.size(); v++) {
      change.changed[v] = data.changes.empty() || data.changes.back().values[v] != change.values[v];
      any = any || change.changed[v];
    }
    if (any) {
      change.number = std::to_string(measure.getNumber());
      change.time = toMinutes(std::floor(start / UNIT_TPS));
      data.changes.push_back(change);
    }
  }
}

int file_info::draw_facts(const vector<fact>& facts, const rect& area) const {
  const int column_width = (area.width - column_gap) / 2;
  const int rows = (facts.size() + 1) / 2;
  for (unsigned int i = 0; i < facts.size(); i++) {
    const int x = area.x + (i / rows) * (column_width + column_gap);
    const int y = area.y + (i % rows) * row_height;
    const auto& [label, value] = facts[i];
    drawTextEx(label, x, y, ctr.bgDark, 255, font_size);
    draw_right(value, x + column_width, y, font_size, ctr.bgDark);
  }
  const int line_y = area.y + rows * row_height + 8;
  drawRectangle(area.x, line_y, area.width, 1, ctr.bgMenuShade);
  return rows * row_height + 20;
}

void file_info::draw_chart(const note_scene& scene, const bar_chart& chart, const rect& area, int gap) const {
  const int most = std::max(1, *std::ranges::max_element(chart.totals));
  const int base = area.y + area.height;
  for (int bar = 0; bar < chart.bars; bar++) {
    const auto [left, right] = find_bar(area, chart.bars, gap, bar);
    int passed = 0;
    int bottom = base;
    for (int color = 0; color < chart.colors && passed < chart.totals[bar]; color++) {
      passed += chart.get_count(bar, color);
      const int top = base - std::lround(area.height * static_cast<double>(passed) / most);
      if (top < bottom) {
        drawRectangle(left, top, right - left, bottom - top, scene.colors_off[color]);
        bottom = top;
      }
    }
  }
  drawRectangle(area.x, base, area.width, 1, ctr.bgMenuShade);
}

void file_info::draw_rows(FILE_PAGE page, const rect& area, int count, int row_height,
                          const std::function<void(int, int)>& draw_row) {
  const int shown = std::max(1, area.height / row_height);
  int& first = first_rows[static_cast<int>(page)];
  first = std::clamp(first, 0, std::max(0, count - shown));
  for (int row = first; row < std::min(count, first + shown); row++) {
    draw_row(row, area.y + (row - first) * row_height);
  }
  if (count > shown) {
    const int x = area.x + area.width - scroll_bar_width;
    constexpr int least_height = 16;
    const int height = std::max<int>(least_height, static_cast<long>(area.height) * shown / count);
    const int y = area.y + std::lround((area.height - height) * static_cast<double>(first) / (count - shown));
    drawRectangle(x, area.y, scroll_bar_width, area.height, ctr.bgMenuShade, 90);
    drawRectangle(x, y, scroll_bar_width, height, ctr.bgOpt2);
  }
}

void file_info::draw_file(const rect& area) {
  draw_rows(FILE_PAGE::FILE, area, data.rows.size(), row_height, [&](int row, int y) {
    const auto& [label, value] = data.rows[row];
    drawTextEx(label, area.x, y, ctr.bgMenuOffText, 255, font_size);
    drawTextEx(value, area.x + value_x, y, ctr.bgDark, 255, font_size);
  });
}

void file_info::draw_notes(const note_scene& scene, const rect& area) const {
  const double count = std::max(1, data.count);
  const vector<fact> facts = {
      {get_label("FILE_NOTE_COUNT"), std::to_string(data.count)},
      {get_label("FILE_PERCUSSION"), std::to_string(data.count - data.pitched.count)},
      {get_label("FILE_DENSITY"), std::format("{:.1f}", data.count / std::max(1.0, get_length()))},
      {get_label("FILE_MOST_DENSITY"), std::to_string(data.most_per_second)},
      {get_label("FILE_POLYPHONY"), std::format("{:.1f}", data.length_sum / get_length())},
      {get_label("FILE_MOST_POLYPHONY"), std::to_string(data.most_sounding)},
      {get_label("FILE_NOTE_LENGTH"), format_seconds(data.length_sum / count)},
      {get_label("FILE_SHORTEST"), format_seconds(data.shortest)},
      {get_label("FILE_LONGEST"), format_seconds(data.longest)},
      {get_label("FILE_MEAN_VELOCITY"), std::format("{:.0f}", data.all.velocity_sum / count)},
      {get_label("FILE_VELOCITY_RANGE"), join_range(data.softest, data.loudest)},
      {get_label("FILE_PEDAL"), ctr.getLiveState() ? no_value : std::to_string(data.pedal_presses)},
  };
  const int top = area.y + draw_facts(facts, area);

  constexpr int label_height = 17;
  const int column_width = (area.width - column_gap) / 2;
  const int chart_y = top + row_height + 4;
  const int base = area.y + area.height - label_height;
  drawTextEx(get_label("FILE_VELOCITIES"), area.x, top, ctr.bgDark, 255, font_size);
  const rect velocity_area = {area.x, chart_y, column_width, base - chart_y};
  draw_chart(scene, velocities, velocity_area, 2);
  for (const int velocity : {0, 32, 64, 96, 127}) {
    const string label = std::to_string(velocity);
    const int width = std::lround(measureTextEx(label, small_size).x);
    const int x = area.x + velocity * column_width / 127 - width / 2;
    drawTextEx(label, std::clamp(x, area.x, area.x + column_width - width), base + 3, ctr.bgDark, 255,
               small_size);
  }

  const int right_x = area.x + column_width + column_gap;
  drawTextEx(get_label("FILE_LENGTHS"), right_x, top, ctr.bgDark, 255, font_size);
  const rect length_area = {right_x, chart_y, column_width, base - chart_y};
  constexpr int gap = 4;
  draw_chart(scene, lengths, length_area, gap);
  // where each bar starts
  constexpr const char* labels[] = {"0", "0.06", "0.13", "0.25", "0.5", "1", "2", "4+"};
  static_assert(std::size(labels) == length_bars);
  for (int bar = 0; bar < length_bars; bar++) {
    drawTextEx(labels[bar], find_bar(length_area, length_bars, gap, bar).first, base + 3, ctr.bgDark, 255,
               small_size);
  }
}

void file_info::draw_pitches(const note_scene& scene, const rect& area) const {
  const bool flat = is_flat();
  const part& p = data.pitched;
  const int most_played = std::ranges::max_element(keys.totals) - keys.totals.begin();
  const int used = keys.bars - std::ranges::count(keys.totals, 0);
  const auto show = [&](const string& value) { return p.count > 0 ? value : no_value; };
  const int top =
      area.y +
      draw_facts({{get_label("FILE_PITCH_RANGE"),
                   show(name_key(p.lowest, flat) + " – " + name_key(p.highest, flat))},
                  {get_label("FILE_MEAN_PITCH"),
                   show(name_key(std::lround(data.key_sum / std::max(1, p.count)), flat))},
                  {get_label("FILE_KEYS_USED"), show(std::to_string(used))},
                  {get_label("FILE_MOST_PLAYED"),
                   show(std::format("{} ({})", name_key(most_played, flat), keys.totals[most_played]))}},
                 area);

  constexpr int label_height = 17;
  constexpr int piano_height = 14;
  const int chart_height = (area.y + area.height - top) / 2 - row_height - label_height - 8;

  drawTextEx(get_label("FILE_KEYS"), area.x, top, ctr.bgDark, 255, font_size);
  // the keys of a piano, and any others in use
  const int lowest = p.count > 0 ? std::min(MIN_NOTE_IDX, p.lowest) : MIN_NOTE_IDX;
  const int highest = p.count > 0 ? std::max(MAX_NOTE_IDX, p.highest) : MAX_NOTE_IDX;
  bar_chart shown(highest - lowest + 1, keys.colors);
  std::copy_n(keys.counts.begin() + lowest * keys.colors, shown.counts.size(), shown.counts.begin());
  std::copy_n(keys.totals.begin() + lowest, shown.totals.size(), shown.totals.begin());
  const rect key_area = {area.x, top + row_height, area.width, chart_height - piano_height};
  draw_chart(scene, shown, key_area, 1);

  const int piano_y = key_area.y + key_area.height + 1;
  drawRectangle(area.x, piano_y, area.width, piano_height, ctr.bgLight);
  for (int key = lowest; key <= highest; key++) {
    const auto [left, right] = find_bar(key_area, shown.bars, 0, key - lowest);
    const int pitch = key % TONIC_COUNT;
    const bool is_black = pitch == 1 || pitch == 3 || pitch == 6 || pitch == 8 || pitch == 10;
    if (is_black) {
      drawRectangle(left, piano_y, right - left, piano_height * 3 / 5, ctr.bgDark);
      drawRectangle((left + right) / 2, piano_y, 1, piano_height, ctr.bgMenuShade);
    }
    else if (key > lowest && (pitch == 0 || pitch == 5)) {
      drawRectangle(left, piano_y, 1, piano_height, ctr.bgMenuShade);
    }
    if (pitch == 0) {
      draw_centered(name_key(key, flat), (left + right) / 2, piano_y + piano_height + 2, small_size,
                    ctr.bgDark);
    }
  }

  const int pitch_y = area.y + area.height - label_height - chart_height - row_height;
  drawTextEx(get_label("FILE_PITCHES"), area.x, pitch_y, ctr.bgDark, 255, font_size);
  constexpr int gap = 4;
  const rect pitch_area = {area.x, pitch_y + row_height + 4, area.width, chart_height - 4};
  draw_chart(scene, pitches, pitch_area, gap);
  for (int pitch = 0; pitch < TONIC_COUNT; pitch++) {
    const auto [left, right] = find_bar(pitch_area, TONIC_COUNT, gap, pitch);
    string name = name_key(pitch, flat);
    name = name.substr(0, name.find('-'));
    draw_centered(name, (left + right) / 2, pitch_area.y + pitch_area.height + 3, small_size, ctr.bgDark);
  }
}

void file_info::draw_parts(const note_scene& scene, const rect& area) {
  constexpr int swatch = 12;
  constexpr int name_x = swatch + 8;
  constexpr int instrument_x = 190;
  constexpr int bar_x = 360;
  constexpr int bar_width = 80;
  constexpr int count_right = 492;
  constexpr int range_right = 572;
  const int velocity_right = area.width - scroll_bar_gap;
  const auto draw_label = [&](const string& id, int x, bool right) {
    const string label = get_label(id);
    const int offset = right ? std::lround(measureTextEx(label, small_size).x) : 0;
    drawTextEx(label, area.x + x - offset, area.y, ctr.bgMenuOffText, 255, small_size);
  };
  draw_label("FILE_NAME", name_x, false);
  draw_label("FILE_INSTRUMENT", instrument_x, false);
  draw_label("FILE_NOTES", count_right, true);
  draw_label("FILE_PITCH_RANGE", range_right, true);
  draw_label("FILE_VELOCITY", velocity_right, true);

  vector<int> order;
  for (unsigned int i = 0; i < data.parts.size(); i++) {
    if (data.parts[i].count > 0) {
      order.push_back(i);
    }
  }
  const vector<part_text>& texts = ctr.getStream().text.parts;
  const bool flat = is_flat();
  const int most = *std::ranges::max_element(tracks.totals);
  const rect list = {area.x, area.y + small_row_height, area.width, area.height - small_row_height};
  draw_rows(FILE_PAGE::TRACKS, list, order.size(), small_row_height, [&](int row, int y) {
    const int i = order[row];
    const part& p = data.parts[i];
    int main_color = 0;
    for (int color = 0; color < tracks.colors; color++) {
      main_color = tracks.get_count(i, color) > tracks.get_count(i, main_color) ? color : main_color;
    }
    drawRectangle(area.x, y + 1, swatch, swatch, scene.colors_off[main_color]);
    drawTextEx(fit_text(name_part(i), instrument_x - name_x - 10, small_size), area.x + name_x, y, ctr.bgDark,
               255, small_size);
    // both hands of a divided track have its instrument
    const unsigned int text = texts.size() == 1 ? 0 : i;
    const string instruments = text < texts.size() ? texts[text].instruments : "";
    drawTextEx(fit_text(instruments, bar_x - instrument_x - 10, small_size), area.x + instrument_x, y,
               ctr.bgDark, 255, small_size);

    // its size next to the largest
    const int bar_left = area.x + bar_x;
    drawRectangle(bar_left, y + 5, bar_width, 4, ctr.bgMenuShade, 90);
    const double scale = static_cast<double>(bar_width) / most;
    int passed = 0;
    for (int color = 0; color < tracks.colors && passed < p.count; color++) {
      const int left = bar_left + std::lround(passed * scale);
      passed += tracks.get_count(i, color);
      const int right = bar_left + std::max(1L, std::lround(passed * scale));
      if (right > left) {
        drawRectangle(left, y + 5, right - left, 4, scene.colors_off[color]);
      }
    }
    draw_right(std::to_string(p.count), area.x + count_right, y, small_size, ctr.bgDark);
    draw_right(name_key(p.lowest, flat) + " – " + name_key(p.highest, flat), area.x + range_right, y,
               small_size, ctr.bgDark);
    draw_right(std::format("{:.0f}", p.velocity_sum / p.count), area.x + velocity_right, y, small_size,
               ctr.bgDark);
  });
}

void file_info::draw_measures(const note_scene& scene, const rect& area) {
  constexpr int chart_height = 80;
  constexpr int label_height = 17;
  drawTextEx(get_label("FILE_DENSITY"), area.x, area.y, ctr.bgDark, 255, font_size);
  const rect chart_area = {area.x, area.y + row_height + 4, area.width, chart_height};
  draw_chart(scene, density, chart_area, 1);
  const int label_y = chart_area.y + chart_height + 3;
  const int labels = std::clamp(static_cast<int>(get_length()), 1, 4);
  for (int i = 0; i <= labels; i++) {
    const string time = toMinutes(std::floor(get_length() * i / labels));
    const int width = std::lround(measureTextEx(time, small_size).x);
    drawTextEx(time, std::lround(area.x + (area.width - width) * static_cast<double>(i) / labels), label_y,
               ctr.bgDark, 255, small_size);
  }

  constexpr array<int, 5> columns = {0, 90, 180, 330, 480};
  const int header_y = label_y + label_height + 12;
  drawRectangle(area.x, header_y - 7, area.width, 1, ctr.bgMenuShade);
  constexpr array<const char*, 5> headers = {"FILE_MEASURE", "FILE_TIME", "FILE_TIME_SIGNATURE",
                                             "FILE_KEY_SIGNATURE", "FILE_TEMPO"};
  for (unsigned int i = 0; i < columns.size(); i++) {
    drawTextEx(get_label(headers[i]), area.x + columns[i], header_y, ctr.bgMenuOffText, 255, small_size);
  }
  const int list_y = header_y + small_row_height;
  const rect list = {area.x, list_y, area.width, area.y + area.height - list_y};
  draw_rows(FILE_PAGE::MEASURES, list, data.changes.size(), small_row_height, [&](int row, int y) {
    const measure_change& change = data.changes[row];
    drawTextEx(change.number, area.x + columns[0], y, ctr.bgDark, 255, small_size);
    drawTextEx(change.time, area.x + columns[1], y, ctr.bgDark, 255, small_size);
    for (unsigned int v = 0; v < change.values.size(); v++) {
      drawTextEx(change.values[v], area.x + columns[v + 2], y,
                 change.changed[v] ? ctr.bgDark : ctr.bgMenuShade, 255, small_size);
    }
  });
}

void file_info::render(const note_scene& scene, const rect& area, FILE_PAGE page) {
  count_notes();
  count_colors(scene);

  constexpr int title_height = 45;
  const rect inner = {area.x + margin, area.y + title_height, area.width - 2 * margin,
                      area.height - title_height - margin};
  const bool has_file = ctr.getLiveState() || ctr.getFileType() != FILE_NONE;
  if (!has_file || (data.count == 0 && page != FILE_PAGE::FILE)) {
    drawTextEx(get_label(has_file ? "FILE_NO_NOTES" : "FILE_NONE"), inner.x, inner.y, ctr.bgMenuShade, 255,
               font_size);
    return;
  }
  switch (page) {
    case FILE_PAGE::FILE:
      draw_file(inner);
      break;
    case FILE_PAGE::NOTES:
      draw_notes(scene, inner);
      break;
    case FILE_PAGE::PITCHES:
      draw_pitches(scene, inner);
      break;
    case FILE_PAGE::TRACKS:
      draw_parts(scene, inner);
      break;
    case FILE_PAGE::MEASURES:
      draw_measures(scene, inner);
      break;
    case FILE_PAGE::NONE:
      break;
  }
}
