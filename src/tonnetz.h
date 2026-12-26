#pragma once

#include <array>
#include <vector>

#include "box.h"
#include "data.h"
#include "gfx_types.h"
#include "scene.h"

using std::vector;

// a grid of notes with fifths to the right and major thirds up, where chords are triangles
class tonnetz_mode {
 public:
  // for when the notes change
  void reset();

  // returns the note under the pointer, or -1
  int render(const note_scene& scene, const rect& area, const point& mouse, bool show_path,
             bool show_measure);

 private:
  using pitch_weights = std::array<double, TONIC_COUNT>;

  // place of a pitch class, in fifths and major thirds from C
  struct place {
    int fifths = 0;
    int thirds = 0;
  };
  struct chord {
    double start;
    int root;
    bool is_minor;
    place at;  // of the root
  };

  static int find_pitch(const place& at);
  static std::array<place, 3> find_corners(const chord& c);
  // in steps of the grid
  static vec2 find_position(const place& at);
  static vec2 find_middle(const chord& c);

  // finds the chords that start until now, or all of a file
  void find_chords(const note_scene& scene);
  void add_span(const note_scene& scene, double left, double right);
  struct measure_ring {
    vec2 center;
    float radius;
  };
  // above the middle, where the newest chord goes
  static measure_ring find_ring(const rect& area);
  // number and progress of the measure
  static void draw_measure(const note_scene& scene, const measure_ring& ring);
  // moves towards the newest chord, faster with a higher rate
  vec2 follow(int newest, double offset, double rate) const;

  vector<chord> chords;
  // of the last span, which still count a little in the next one
  pitch_weights weights = {};
  double found_until = 0;
  bool found_all = false;
};
