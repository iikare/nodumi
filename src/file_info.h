#pragma once

#include <array>
#include <functional>
#include <string>
#include <vector>

#include "box.h"
#include "data.h"
#include "enum.h"
#include "scene.h"

using std::string;
using std::vector;

// figures, charts, and texts of the open file or live input
class file_info {
 public:
  // for when the file or its notes change
  void reset();
  void render(const note_scene& scene, const rect& area, FILE_PAGE page);
  // moves the list of a page by some rows
  void scroll(FILE_PAGE page, int rows) { first_rows[static_cast<int>(page)] += rows; }

 private:
  // label and value
  using fact = std::array<string, 2>;

  // notes of each color in each bar
  struct bar_chart {
    bar_chart(int bars = 0, int colors = 0)
        : bars(bars), colors(colors), counts(bars * colors), totals(bars) {}
    void add(int bar, int color);
    int get_count(int bar, int color) const { return counts[bar * colors + color]; }

    int bars;
    int colors;
    vector<int> counts;
    vector<int> totals;
  };

  struct part {
    int count = 0;
    int lowest = 0;
    int highest = 0;
    double velocity_sum = 0;
  };

  struct measure_change {
    string number;
    string time;
    // time signature, key signature, and tempo
    std::array<string, 3> values;
    std::array<bool, 3> changed;
  };

  static constexpr int velocity_bars = 32;
  static constexpr int length_bars = 8;
  static constexpr int most_density_bars = 127;

  // everything counted from the notes and the file
  struct summary {
    int count = 0;
    vector<part> parts;
    part all;
    part pitched;  // without percussion
    double key_sum = 0;
    int softest = 0;
    int loudest = 0;
    double length_sum = 0;  // in seconds, as all lengths
    double shortest = 0;
    double longest = 0;
    double end = 0;
    int most_sounding = 0;
    int most_per_second = 0;
    int pedal_presses = 0;
    vector<fact> rows;
    vector<measure_change> changes;
  };

  void count_notes();
  void count_chords();
  void count_pedal();
  void count_colors(const note_scene& scene);
  void list_facts();
  void list_changes();
  bool is_flat() const;
  // seconds in the file, or in live input so far
  double get_length() const;
  string name_part(int index) const;

  void draw_file(const rect& area);
  void draw_notes(const note_scene& scene, const rect& area) const;
  void draw_pitches(const note_scene& scene, const rect& area) const;
  void draw_parts(const note_scene& scene, const rect& area);
  void draw_measures(const note_scene& scene, const rect& area);
  // returns the height taken
  int draw_facts(const vector<fact>& facts, const rect& area) const;
  // bars over a line, with a gap between them
  void draw_chart(const note_scene& scene, const bar_chart& chart, const rect& area, int gap) const;
  // as many rows as there is room for, with a scroll bar next to them if there are more
  void draw_rows(FILE_PAGE page, const rect& area, int count, int row_height,
                 const std::function<void(int, int)>& draw_row);

  bool stale = true;
  summary data;
  // what the colors of the charts were found with
  std::array<int, 4> color_state = {};
  bar_chart velocities;
  bar_chart lengths;
  bar_chart keys;
  bar_chart pitches;
  bar_chart tracks;
  bar_chart density;
  std::array<int, static_cast<int>(FILE_PAGE::NONE)> first_rows = {};
};
