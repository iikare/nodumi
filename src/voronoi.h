#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

#include "build_target.h"
#include "color.h"
#include "data.h"
#include "log.h"

using std::vector;

class voronoiController {
 public:
  void unloadData();

  // starts this frame's sites and dots, then takes one site per note at its dot's screen position, where a
  // later note on the same pixel replaces the earlier one, as its dot is drawn over it and two sites in one
  // spot would turn their whole cell into border, and returns the site's index
  void clear_sites();
  int add_site(float x, float y, int column, const colorRGB& col);

  // adds a note's dot, centered on the site add_site gave back for it
  // light as in gfx_controller::set_light
  void add_dot(int site, float x, float y, float radius, const colorRGB& col, float light);

  // draws the cells of this frame's sites, below voro_y
  void render(int voro_y);

  // draws the dots in note order, leaving out any that later dots on the same pixel cover
  void draw_dots();

  // this frame's sites, from 0 to 1 across the screen with y up, and their colors
  vector<vec2> vertex;
  vector<colorRGB> color;

 private:
  // sorts the sites into a grid and uploads them, so each pixel only searches the cells near it
  void upload_sites();
  void fit_texture(texture& data_tex, int width, int height);

  texture site_tex = {};
  texture color_tex = {};
  texture cell_tex = {};

  vector<float> site_buffer;
  vector<float> color_buffer;
  vector<float> cell_buffer;
  vector<int> cell_of;
  vector<int> cell_fill;

  // each site's pixel, and an open addressing table from pixels to sites, kept between frames
  vector<int64_t> site_pixel;
  vector<int> site_table;
  void grow_site_table();

  struct dot_info {
    vec2 center;
    float radius;
    colorRGB color;
    int site;
    bool shown;
    float light;
  };
  vector<dot_info> dots;

  // for each site, a disc around its last note's dot that the dots of later notes already hide completely
  struct dot_cover {
    vec2 center;
    float radius;
  };
  vector<dot_cover> site_cover;
};
