#pragma once

#include <cstdint>
#include <vector>

#include "box.h"
#include "color.h"
#include "gfx_types.h"
#include "scene.h"

using std::vector;

// strip of the whole song, with arcs that join repeated passages
class overview_strip {
 public:
  static constexpr int height = 88;

  // for when the notes change
  void reset();
  void unload();

  // pointer is its place along the strip, or -1
  void render(const note_scene& scene, const rect& area, int pointer);
  // song time at a place along the strip
  double find_time(const rect& area, int x) const;

 private:
  struct measure_print {
    vector<int> notes;  // sorted, each made of a place and a key
    uint64_t mask[4] = {};
  };
  // range of measures that was heard before
  struct repeat {
    int from;
    int to;
    int count;
    int first;  // where the passage was first heard
  };

  static bool are_alike(const measure_print& a, const measure_print& b);
  vector<measure_print> make_prints() const;
  void find_repeats();

  void draw_arc(const repeat& r, int width, float alpha, bool on_dark) const;
  static void fit_layer(render_target& target, int width);
  // parts that stay the same while a song plays
  void draw_song(const note_scene& scene, int width);
  // draws arcs of the passages in a measure, and returns whether there are any
  bool draw_current(int measure, int width);

  vector<repeat> repeats;
  bool found = false;

  render_target layer;
  render_target current_layer;
  bool drawn = false;
  vector<int> drawn_current;
  vector<colorRGB> drawn_colors;
  vector<colorRGB> drawn_parts;
  colorRGB drawn_paper;
  int drawn_mode = -1;
  int drawn_tonic = -1;
  int drawn_scaling = -1;
};
