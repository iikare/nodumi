#pragma once

#include <vector>

#include "color.h"
#include "note.h"

using std::vector;

// state and colors of the notes in a frame, shared by the display modes
class note_scene {
 public:
  note_scene(int color_mode, int tonic_offset);

  bool is_sounding(int i) const;
  // light around a note, brightest as it starts
  float find_light(int i) const;
  // place of a note in the color sets
  int find_color(int i) const;
  int find_tonic(int key) const;
  const colorRGB& get_color(int i, bool on) const { return (on ? colors_on : colors_off)[find_color(i)]; }

  const vector<note>& notes;
  const double offset;
  const int color_mode;
  const vector<colorRGB>& colors_on;
  const vector<colorRGB>& colors_off;

 private:
  const int tonic_offset;
};
