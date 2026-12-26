#pragma once

#include <string>
#include <unordered_map>
#include <vector>

// needs size_t from the headers above
#include <stb_truetype.h>

#include "gfx_types.h"

using std::string;
using std::unordered_map;
using std::vector;

struct glyph {
  unsigned int page = 0;
  // where its quad sits in the page, a clear border around the glyph included
  float u0 = 0;
  float v0 = 0;
  float u1 = 0;
  float v1 = 0;
  // from the top left of the line to the glyph
  int offset_x = 0;
  int offset_y = 0;
  int width = 0;
  int height = 0;
  int advance = 0;
};

// packs the glyphs of every font and size into shared textures, which also hold the white texels for shapes
class glyph_atlas {
 public:
  void init();
  void unload();

  void add(glyph& g, const unsigned char* pixels);

  static constexpr int border = 1;

 private:
  void add_page();

  vector<texture> pages;
  // shelves are filled from left to right, then from top to bottom
  int shelf_x = 0;
  int shelf_y = 0;
  int shelf_height = 0;
};

// a font at one pixel size, which draws each glyph into the atlas when it is first needed
class font_face {
 public:
  font_face(const unsigned char* data, int px_size);

  // falls back to '?' for codepoints the font lacks
  const glyph& get_glyph(int codepoint);
  vec2 measure(const string& msg);
  // middle of what is visible, from the top left of the line
  vec2 find_middle(const string& msg);

 private:
  stbtt_fontinfo info = {};
  bool valid = false;
  float scale = 0;
  int baseline = 0;
  int size;

  unordered_map<int, glyph> glyphs;
};
