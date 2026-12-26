#include "font.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <limits>

#include "define.h"
#include "log.h"

void glyph_atlas::init() { add_page(); }

void glyph_atlas::unload() {
  for (auto& page : pages) {
    ctr.gfx.unload_texture(page);
  }
  pages.clear();
}

void glyph_atlas::add_page() {
  constexpr int size = gfx_controller::solid_texture_size;
  constexpr int block = gfx_controller::solid_block;
  vector<unsigned char> pixels(size * size, 0);
  for (int y = 0; y < block; y++) {
    std::fill_n(pixels.begin() + y * size, block, 255);
  }
  pages.push_back(ctr.gfx.load_alpha_texture(size, size, pixels.data()));
  ctr.gfx.set_solid_texture(pages.back().id);

  shelf_x = block + 1;
  shelf_y = 0;
  shelf_height = block + 1;
}

void glyph_atlas::add(glyph& g, const unsigned char* pixels) {
  constexpr int size = gfx_controller::solid_texture_size;
  const int cell_w = g.width + 2 * border;
  const int cell_h = g.height + 2 * border;
  if (cell_w > size || cell_h + gfx_controller::solid_block + 1 > size) {
    logW(LL_WARN, "glyph too large for atlas:", g.width, "x", g.height);
    return;
  }

  if (shelf_x + cell_w > size) {
    shelf_x = 0;
    shelf_y += shelf_height;
    shelf_height = 0;
  }
  if (shelf_y + cell_h > size) {
    add_page();
    if (shelf_x + cell_w > size) {
      shelf_x = 0;
      shelf_y += shelf_height;
      shelf_height = 0;
    }
  }

  ctr.gfx.update_alpha_texture(pages.back(), shelf_x + border, shelf_y + border, g.width, g.height, pixels);
  g.page = pages.back().id;
  g.u0 = static_cast<float>(shelf_x) / size;
  g.v0 = static_cast<float>(shelf_y) / size;
  g.u1 = static_cast<float>(shelf_x + cell_w) / size;
  g.v1 = static_cast<float>(shelf_y + cell_h) / size;

  shelf_x += cell_w;
  shelf_height = std::max(shelf_height, cell_h);
}

font_face::font_face(const unsigned char* data, int px_size) : size(px_size) {
  valid = stbtt_InitFont(&info, data, 0) != 0;
  if (!valid) {
    logW(LL_CRIT, "unable to read font data");
    return;
  }
  scale = stbtt_ScaleForPixelHeight(&info, px_size);
  int ascent = 0;
  stbtt_GetFontVMetrics(&info, &ascent, nullptr, nullptr);
  baseline = static_cast<int>(ascent * scale);
}

const glyph& font_face::get_glyph(int codepoint) {
  const auto it = glyphs.find(codepoint);
  if (it != glyphs.end()) {
    return it->second;
  }

  glyph g;
  if (valid) {
    const int index = stbtt_FindGlyphIndex(&info, codepoint);
    if (index == 0 && codepoint != '?') {
      g = get_glyph('?');
    }
    else {
      int advance = 0;
      stbtt_GetGlyphHMetrics(&info, index, &advance, nullptr);
      g.advance = static_cast<int>(advance * scale);

      unsigned char* pixels =
          stbtt_GetGlyphBitmap(&info, scale, scale, index, &g.width, &g.height, &g.offset_x, &g.offset_y);
      g.offset_y += baseline;
      if (pixels != nullptr) {
        ctr.atlas.add(g, pixels);
        stbtt_FreeBitmap(pixels, nullptr);
      }
    }
  }
  return glyphs.insert({codepoint, g}).first->second;
}

vec2 font_face::measure(const string& msg) {
  if (msg.empty()) {
    return {0, 0};
  }
  float width = 0;
  const char* text = msg.c_str();
  while (const Uint32 codepoint = SDL_StepUTF8(&text, nullptr)) {
    width += get_glyph(codepoint).advance + TEXT_SPACING;
  }
  return {width, static_cast<float>(size)};
}

vec2 font_face::find_middle(const string& msg) {
  constexpr float none = std::numeric_limits<float>::max();
  vec2 low = {none, none};
  vec2 high = {-none, -none};
  float pen_x = 0;
  const char* text = msg.c_str();
  while (const Uint32 codepoint = SDL_StepUTF8(&text, nullptr)) {
    const glyph& g = get_glyph(codepoint);
    if (g.width > 0) {
      low.x = std::min(low.x, pen_x + g.offset_x);
      low.y = std::min(low.y, static_cast<float>(g.offset_y));
      high.x = std::max(high.x, pen_x + g.offset_x + g.width);
      high.y = std::max(high.y, static_cast<float>(g.offset_y + g.height));
    }
    pen_x += g.advance + TEXT_SPACING;
  }
  return high.x < low.x ? vec2{0, 0} : vec2{(low.x + high.x) / 2, (low.y + high.y) / 2};
}
