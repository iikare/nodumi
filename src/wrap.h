#pragma once

#include <string>
#include <vector>

#include "build_target.h"
#include "cie2k.h"
#include "color.h"
#include "data.h"
#include "define.h"

using std::string;
using std::vector;

void clearBackground();
void clearBackground(const colorRGB& col);


void drawRectangle(float x, float y, float w, float h, const colorRGB& col, unsigned char alpha = 255);
void drawRectangleLines(float x, float y, float w, float h, float width, const colorRGB& col);
void drawLineEx(float xi, float yi, float xf, float yf, float thick, const colorRGB& col, unsigned char alpha = 255);
// soft edged, for the slanted note lines, since the render texture has no msaa
void draw_line_smooth(float xi, float yi, float xf, float yf, float thick, const colorRGB& col,
                      unsigned char alpha = 255);
void draw_aa_strip(const vec2* a, const vec2* b, int count, const colorRGB& col, unsigned char alpha = 255);

void drawTextEx(const string& msg, const vec2& pos, const colorRGB& col, unsigned char alpha = 255,
                int size = 14, const string& font = DEFAULT_FONT);
void drawTextEx(const string& msg, int x, int y, const colorRGB& col, unsigned char alpha = 255, int size = 14,
                const string& font = DEFAULT_FONT);

void drawSymbol(int sym, int size, int x, int y, const colorRGB& col, unsigned char alpha = 255,
                const string& font = GLYPH_FONT);
void drawSymbolRotated(int sym, int size, float x, float y, float angle, const colorRGB& col,
                       unsigned char alpha = 255, const string& font = GLYPH_FONT);

void drawRing(const vec2& center, float iRad, float oRad, const colorRGB& col, float alpha = 255,
              float startAngle = 0, float endAngle = 360);

struct disc {
  vec2 at;
  float radius;
  colorRGB col;
  float alpha = 255;
};
// round at any size, with only an outline of some pixels unless it is 0
void draw_discs(const vector<disc>& discs, float outline = 0);

struct strip_point {
  vec2 at;
  float thick;
  colorRGB col;
  float alpha = 255;
};
// a line whose color and thickness change along it, and that fades towards its sides if it is soft
void draw_gradient_strip(const vector<strip_point>& points, bool soft = false);

// fades out from the center
void draw_soft_disc(const vec2& center, float radius, const colorRGB& col, float alpha);

struct color_corner {
  vec2 at;
  colorRGB col;
  float alpha = 255;
};
void draw_gradient_triangle(const color_corner& a, const color_corner& b, const color_corner& c);
// from one color to another along an arc, with angles in turns clockwise from the top
void draw_gradient_arc(const vec2& center, float radius, float thick, double start, double end,
                       const colorRGB& start_col, float start_alpha, const colorRGB& end_col,
                       float end_alpha);

void drawTextureEx(const texture& tex, const vec2& pos, float scale = 1.0f);
// corners that point out, or in when the window is fullscreen
void draw_fullscreen_icon(const rect& box, bool fullscreen, bool hover);
void draw_target(const render_target& target, const vec2& pos);
void draw_target(const render_target& target, const vec2& pos, float w, float h);
// a white rectangle with texture coordinates from 0 to 1, for shaders to draw over
void draw_shader_rect(float x, float y, float w, float h);

const vec2 measureTextEx(const string& msg, int size = 14, const string& font = DEFAULT_FONT);

template <class... T>
bool isKeyPressed(T... keys) {
  return (... || ctr.window.is_key_pressed(static_cast<SDL_Scancode>(keys)));
}

template <class... T>
bool isKeyDown(T... keys) {
  return (... || ctr.window.is_key_down(static_cast<SDL_Scancode>(keys)));
}

template <class T>
auto deltaE(const T& a, const T& b) {
  auto t = static_cast<cie2k::TYPE>(ctr.option.get(OPTION::CIE_FUNCTION));
  switch (t) {
    using enum cie2k::TYPE;
    case CIE_00:
      return cie2k::deltaE<T, CIE_00>(a, b);
    case CIE_94:
      return cie2k::deltaE<T, CIE_94>(a, b);
    case CIE_76:
      return cie2k::deltaE<T, CIE_76>(a, b);
    default:
      return 0.0;
  }
}

ostream& operator<<(ostream& out, const vec2& vec);
ostream& operator<<(ostream& out, const vec3& vec);
