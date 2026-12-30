#pragma once

#include "data.h"
#include "enum.h"

// how a song is shown, saved along with it in an MKI file
struct view_settings {
  // place of the now line when notes fall, as a fraction of the way up
  static constexpr double default_fall_now = 0.2;
  // how much more live play is zoomed in
  static constexpr double live_zoom = 3;

  bool now_line = true;
  bool show_fps = true;
  bool show_image = true;
  bool measure_line = true;
  bool measure_number = true;
  bool show_key = false;
  bool show_tempo = false;
  bool show_overview = false;
  bool show_piano = false;

  int color_mode = COLOR_PART;
  int display_mode = DISPLAY_BAR;
  int song_time_type = SONGTIME_ABSOLUTE;
  int tonic_offset = 0;
  int orientation = ORIENT_HORIZONTAL;

  // zoom in pixels per time unit
  // two pixels per frame at 60 FPS, so measure lines move evenly
  double note_zoom = 0.24 * (ZOOM_TPS / static_cast<double>(UNIT_TPS));
  // cells are harder to follow than notes
  double voronoi_zoom = note_zoom / 4;
  double now_line_x = 0;
  double fall_now = default_fall_now;
};
