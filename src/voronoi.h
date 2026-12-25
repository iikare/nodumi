#pragma once

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

#include "build_target.h"
#include "color.h"
#include "data.h"
#include "log.h"
#include "note.h"

using std::pair;
using std::vector;

// what the sites and dots depend on
struct site_view {
  double zoom = 0;
  double now_x = 0;
  // only shifts them sideways
  double scroll = 0;
  int width = 0;
  int height = 0;
  int top = 0;
  bool falling = false;

  int color_mode = 0;
  int tonic_offset = 0;
  bool scaled_velocity = false;
  vector<colorRGB> colors;
};

class voronoiController {
 public:
  // how many screens can be scrolled before the sites have to be laid out again
  static constexpr double spare_screens = 0.5;

  void unloadData();
  // forgets the sites, for when the notes change
  void reset() { view.width = 0; }

  // whether the sites laid out last still fit
  bool has_view(const site_view& wanted) const;
  // lays out new sites, from start_view to finish_view, with one add_note per note in order of index
  // notes on the same pixel share a site, colored by the last one
  void start_view(const site_view& wanted);
  void add_note(int note, float x, float y, int column, float radius, const colorRGB& col);
  void finish_view();

  // starts a frame with every note in the color it was added with
  void begin_frame(double scroll);

  // as shares of the radius of a dot
  struct dot_size {
    float whole = 1;
    float center = 0;  // in the color of the cells
  };
  // the center opens wide as a note starts, settles, and closes again after it ends
  static dot_size find_size(const note& n, double offset);

  struct dot_info {
    int note;
    int site;
    // as of the scroll the sites were laid out at
    vec2 center;
    float radius;
    rgba color;
    bool hidden;
    dot_size size;
  };
  // the dot of a note, or null for one that wasn't added
  const dot_info* find_dot(int note) const;
  // how far the dots have moved since they were laid out
  float get_shift() const { return shift; }
  struct cell_colors {
    colorRGB border;
    colorRGB fill;
    float level;  // of the fill, from 0 to 1

    bool operator==(const cell_colors& other) const = default;
  };
  // recolors a note and its cell for this frame, light is as in gfx_controller::set_light
  void set_color(const dot_info& dot, const colorRGB& col, const cell_colors& cell, float light,
                 const dot_size& size);

  // draws the cells, below voro_y
  void render(int voro_y);
  // draws the dots in note order, leaving out any that later dots on the same pixel cover
  void draw_dots();

 private:
  int add_site(float x, float y, int column, const colorRGB& col);
  // finds the dots that later dots on their pixel cover
  void hide_dots();
  // sorts the sites into a grid and uploads them, so each pixel only searches the cells near it
  void upload_sites();
  void upload_colors();
  void write_color(int site, const cell_colors& cell);
  void fit_texture(texture& data_tex, int width, int height);

  site_view view;
  float shift = 0;

  // the sites from 0 to 1 across the screen with y up, their colors, and the last note on each
  vector<vec2> vertex;
  vector<colorRGB> color;
  vector<int> site_note;

  texture site_tex = {};
  texture color_tex = {};
  texture cell_tex = {};

  vector<float> site_buffer;
  vector<float> color_buffer;
  vector<float> cell_buffer;
  vector<int> cell_of;
  vector<int> cell_fill;
  // each site's place in the textures
  vector<int> site_slot;
  int texture_rows = 0;

  // each site's pixel, and an open addressing table from pixels to sites, kept between frames
  vector<int64_t> site_pixel;
  vector<int> site_table;
  void grow_site_table();

  vector<dot_info> dots;

  // notes that aren't in their own color this frame
  struct recolored_dot {
    int dot;
    rgba original;
    float light;
  };
  vector<recolored_dot> recolored;
  struct recolored_site {
    int site;
    cell_colors cell;

    bool operator==(const recolored_site& other) const = default;
  };
  vector<recolored_site> recolored_sites;
  // what the color texture has
  vector<recolored_site> uploaded_sites;
  vector<int> changed_rows;

  // for each site, a disc around its last note's dot that the dots of later notes already hide completely
  struct dot_cover {
    vec2 center;
    float radius;
  };
  vector<dot_cover> site_cover;
};
