#include "file_info.h"

#include <algorithm>
#include <cmath>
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
constexpr int column_gap = 32;

string name_key(int key, bool is_flat) {
  constexpr const char* sharps[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  constexpr const char* flats[] = {"C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"};
  return (is_flat ? flats : sharps)[key % TONIC_COUNT] + std::to_string(key / TONIC_COUNT - 1);
}

string join_range(int low, int high) {
  return low == high ? std::to_string(low) : std::format("{} – {}", low, high);
}

// different values in the order they appear, as many as there is room for
string list_values(const vector<string>& values, unsigned int most) {
  vector<string> shown;
  for (const string& value : values) {
    if (std::ranges::find(shown, value) == shown.end()) {
      shown.push_back(value);
    }
  }
  string result;
  for (unsigned int i = 0; i < std::min<size_t>(shown.size(), most); i++) {
    result += (i == 0 ? "" : ", ") + shown[i];
  }
  return shown.size() > most ? result + ", …" : result;
}

// cuts the end off a line that is too long
string fit_text(string text, int width, int size) {
  if (measureTextEx(text, size).x <= width) {
    return text;
  }
  while (!text.empty() && measureTextEx(text + "…", size).x > width) {
    // a character can take several bytes
    while (text.size() > 1 && (text.back() & 0xC0) == 0x80) {
      text.pop_back();
    }
    text.pop_back();
  }
  return text + "…";
}

void draw_right(const string& text, int right, int y, int size, const colorRGB& col) {
  drawTextEx(text, std::lround(right - measureTextEx(text, size).x), y, col, 255, size);
}

}  // namespace

void file_info::count_notes() {
  const vector<note>& notes = ctr.getNotes();
  // held live notes still change
  if (counted == ctr.getNoteCount() && !ctr.getLiveState()) {
    return;
  }
  *this = {};
  counted = ctr.getNoteCount();
  if (counted == 0) {
    return;
  }

  const auto add = [](part& p, const note& n) {
    p.lowest = p.count == 0 ? n.y : std::min(p.lowest, n.y);
    p.highest = p.count == 0 ? n.y : std::max(p.highest, n.y);
    p.count++;
    p.keys[std::clamp(n.y, 0, KEY_COUNT - 1)]++;
    p.velocities[std::clamp(n.velocity, 0, KEY_COUNT - 1)]++;
  };
  softest = notes.front().velocity;
  loudest = softest;
  double velocity_sum = 0;
  double length_sum = 0;
  // ends come before starts at the same time
  vector<pair<double, int>> changes;
  for (int i = 0; i < counted; i++) {
    const note& n = notes[i];
    add(all, n);
    parts.resize(std::max<size_t>(parts.size(), std::max(0, n.track) + 1));
    add(parts[std::max(0, n.track)], n);
    pitches[n.y % TONIC_COUNT]++;
    softest = std::min(softest, n.velocity);
    loudest = std::max(loudest, n.velocity);
    velocity_sum += n.velocity;
    length_sum += n.duration;
    changes.push_back({n.x, 1});
    changes.push_back({n.x + n.duration, -1});
    end = std::max(end, (n.x + n.duration) / UNIT_TPS);
  }
  mean_velocity = velocity_sum / counted;
  mean_length = length_sum / counted / UNIT_TPS;
  std::ranges::sort(changes);
  int sounding = 0;
  vector<double> starts;
  unsigned int first_in_second = 0;
  for (const auto& [time, change] : changes) {
    sounding += change;
    most_sounding = std::max(most_sounding, sounding);
    if (change > 0) {
      starts.push_back(time);
      while (starts[first_in_second] <= time - UNIT_TPS) {
        first_in_second++;
      }
      most_per_second = std::max<int>(most_per_second, starts.size() - first_in_second);
    }
  }
}

vector<array<string, 2>> file_info::make_facts() const {
  const bool live = ctr.getLiveState();
  const midi& stream = ctr.getStream();
  const string none = "N/A";

  string format = none;
  if (live) {
    format += " (live)";
  }
  else if (counted > 0) {
    format = ctr.getFileType() == FILE_MKI ? "MKI" : "MIDI";
  }
  const size_t bytes = live ? 0 : ctr.get_midi_size();
  const string size = bytes == 0     ? none
                      : bytes < 1000 ? std::format("{} B", bytes)
                                     : std::format("{:.1f} kB", bytes / 1000.0);

  vector<string> times;
  vector<string> keys;
  for (const auto& measure : stream.measureMap) {
    times.push_back(std::format("{}/{}", measure.currentTime.getTop(), measure.currentTime.getBottom()));
    keys.push_back(ctr.getKeySigLabel(measure.getLocation()));
  }
  string tempo = none;
  if (live) {
    tempo = ctr.getTempoLabel(ctr.timeOffset);
  }
  else if (counted > 0) {
    const auto [slowest, fastest] = stream.find_tempo_range();
    tempo = join_range(slowest, fastest) + " BPM";
  }

  const bool has_notes = counted > 0;
  const bool is_flat = has_notes && !ctr.find_key_sig(0).isSharp();
  const auto show = [&](const string& value) { return has_notes && !value.empty() ? value : none; };
  const double length = live ? end : ctr.getLastTime() / UNIT_TPS;
  const auto label = [](const string& id) { return ctr.text.getString(id); };
  return {
      {label("FILE_TYPE"), format},
      {label("FILE_SIZE"), size},
      {label("FILE_LENGTH"), show(toMinutes(std::floor(length)))},
      {label("FILE_MEASURE_COUNT"), std::to_string(ctr.getMeasureCount())},
      {label("FILE_TIME_SIGNATURE"), show(list_values(times, 4))},
      {label("FILE_KEY_SIGNATURE"), show(list_values(keys, 2))},
      {label("FILE_TEMPO"), show(tempo)},
      {label("FILE_NOTE_COUNT"), std::to_string(ctr.getNoteCount())},
      {label("FILE_PITCH_RANGE"),
       show(name_key(all.lowest, is_flat) + " – " + name_key(all.highest, is_flat))},
      {label("FILE_VELOCITY"),
       show(softest == loudest
                ? std::to_string(loudest)
                : std::format("{} (avg. {:.0f})", join_range(softest, loudest), mean_velocity))},
      {label("FILE_NOTE_LENGTH"), show(std::format("avg. {:.2f} s", mean_length))},
      {label("FILE_DENSITY"),
       show(std::format("avg. {:.1f}, max. {}", counted / std::max(1.0, length), most_per_second))},
      {label("FILE_POLYPHONY"), show(std::format("max. {}", most_sounding))},
      {label("FILE_RESOLUTION"), live ? none : show(std::format("{} PPQ", stream.getTPQ()))},
  };
}

void file_info::draw_pitches(const rect& area) const {
  drawTextEx(ctr.text.getString("FILE_PITCHES"), area.x, area.y, ctr.bgDark, 255, font_size);
  const int most = std::max(1, *std::ranges::max_element(pitches));
  const bool is_flat = counted > 0 && !ctr.find_key_sig(0).isSharp();
  constexpr int gap = 4;
  constexpr int label_height = 16;
  const double step = static_cast<double>(area.width + gap) / TONIC_COUNT;
  const int top = area.y + row_height + 4;
  const int base = area.y + area.height - label_height;
  for (int pitch = 0; pitch < TONIC_COUNT; pitch++) {
    const int left = std::lround(area.x + pitch * step);
    const int width = std::lround(area.x + (pitch + 1) * step) - gap - left;
    const int height = std::lround((base - top) * static_cast<double>(pitches[pitch]) / most);
    drawRectangle(left, base - height, width, height, ctr.bgOpt2);
    drawRectangle(left, base, width, 1, ctr.bgMenuShade);
    string name = name_key(pitch, is_flat);
    name = name.substr(0, name.find_first_of("-0123456789"));
    drawTextEx(name, std::lround(left + (width - measureTextEx(name, small_size).x) / 2), base + 3,
               ctr.bgDark, 255, small_size);
  }
}

vector<int> file_info::count_colors(const note_scene& scene, int index) const {
  const part& p = parts[index];
  vector<int> counts(scene.colors_off.size());
  const auto add = [&](int color, int count) {
    if (color >= 0 && color < static_cast<int>(counts.size())) {
      counts[color] += count;
    }
  };
  if (scene.color_mode == COLOR_PART) {
    add(index, p.count);
    return counts;
  }
  for (int i = 0; i < KEY_COUNT; i++) {
    if (scene.color_mode == COLOR_TONIC && p.keys[i] > 0) {
      add(scene.find_tonic(i), p.keys[i]);
    }
    if (scene.color_mode == COLOR_VELOCITY && p.velocities[i] > 0) {
      add(scene.find_velocity(i), p.velocities[i]);
    }
  }
  return counts;
}

void file_info::draw_parts(const note_scene& scene, const rect& area) const {
  drawTextEx(ctr.text.getString("FILE_TRACK_COUNT"), area.x, area.y, ctr.bgDark, 255, font_size);
  draw_right(std::to_string(ctr.getTrackCount()), area.x + area.width, area.y, font_size, ctr.bgDark);

  // the largest ones
  vector<int> order;
  for (unsigned int i = 0; i < parts.size(); i++) {
    if (parts[i].count > 0) {
      order.push_back(i);
    }
  }
  const int rows = (area.height - row_height) / row_height;
  const int count = order.size();
  const int shown = count > rows ? rows - 1 : count;
  std::ranges::stable_sort(order, std::greater{}, [&](int i) { return parts[i].count; });
  order.resize(shown);
  std::ranges::sort(order);

  const bool is_flat = counted > 0 && !ctr.find_key_sig(0).isSharp();
  constexpr int swatch = 12;
  constexpr int range_width = 76;
  int y = area.y + row_height + 4;
  for (const int i : order) {
    const part& p = parts[i];
    const vector<int> colors = count_colors(scene, i);
    const int main_color = std::ranges::max_element(colors) - colors.begin();
    drawRectangle(area.x, y + 1, swatch, swatch, scene.colors_off[main_color]);
    // its share of the notes
    const string notes = std::to_string(p.count);
    const int bar_left = area.x + swatch + 8;
    const int bar_right = area.x + area.width - range_width - 44;
    const int bar =
        std::max(1L, std::lround((bar_right - bar_left) * static_cast<double>(p.count) / counted));
    drawRectangle(bar_left, y + 5, bar_right - bar_left, 4, ctr.bgMenuShade, 90);
    double passed = 0;
    for (unsigned int c = 0; c < colors.size(); c++) {
      const int left = bar_left + std::lround(bar * passed / p.count);
      passed += colors[c];
      const int right = bar_left + std::lround(bar * passed / p.count);
      if (right > left) {
        drawRectangle(left, y + 5, right - left, 4, scene.colors_off[c]);
      }
    }
    draw_right(notes, area.x + area.width - range_width, y, small_size, ctr.bgDark);
    draw_right(name_key(p.lowest, is_flat) + " – " + name_key(p.highest, is_flat), area.x + area.width, y,
               small_size, ctr.bgDark);
    y += row_height;
  }
  if (shown < count) {
    drawTextEx(std::format("+{}", count - shown), area.x, y, ctr.bgDark, 255, small_size);
  }
}

void file_info::render(const note_scene& scene, const rect& area) {
  count_notes();
  drawRectangle(area.x, area.y, area.width, area.height, ctr.bgMenu);

  constexpr int margin = 12;
  constexpr int title_size = 25;
  const int left = area.x + margin;
  const int right = area.x + area.width - margin;
  int y = area.y + margin;
  const string title = ctr.text.getString("FILE_INFO_LABEL");
  drawTextEx(title, left, y, ctr.bgDark, 255, title_size);
  const vec2 title_extent = measureTextEx(title, title_size);
  const string path = ctr.getFilePath();
  const string name = fit_text(path, right - left - title_extent.x - column_gap, font_size);
  draw_right(name, right, y + title_extent.y - measureTextEx(name, font_size).y - 2, font_size, ctr.bgOpt2);
  y += title_extent.y + 8;

  const auto facts = make_facts();
  const int column_width = (right - left - column_gap) / 2;
  const int rows = (facts.size() + 1) / 2;
  for (unsigned int i = 0; i < facts.size(); i++) {
    const int x = left + (i / rows) * (column_width + column_gap);
    const int row_y = y + (i % rows) * row_height;
    const auto& [label, value] = facts[i];
    drawTextEx(label, x, row_y, ctr.bgDark, 255, font_size);
    const int room = column_width - measureTextEx(label, font_size).x - 8;
    draw_right(fit_text(value, room, font_size), x + column_width, row_y, font_size, ctr.bgDark);
  }
  y += rows * row_height + 8;
  drawRectangle(left, y, right - left, 1, ctr.bgMenuShade);
  y += 12;

  const int height = area.y + area.height - margin - y;
  draw_pitches({left, y, column_width, height});
  draw_parts(scene, {left + column_width + column_gap, y, column_width, height});
}
