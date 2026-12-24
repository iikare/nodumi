#include "wrap.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

#include "define.h"
#include "lerp.h"

namespace {

rgba to_rgba(const colorRGB& col, float alpha = 255) {
  return {static_cast<unsigned char>(col.r), static_cast<unsigned char>(col.g),
          static_cast<unsigned char>(col.b), static_cast<unsigned char>(alpha)};
}

void emit_rect(float x, float y, float w, float h, const rgba& left, const rgba& right) {
  ctr.gfx.solid_quad({x, y}, {x, y + h}, {x + w, y + h}, {x + w, y}, left, left, right, right);
}

void emit_rect(float x, float y, float w, float h, const rgba& color) { emit_rect(x, y, w, h, color, color); }

// a glyph's quad from its top left corner and its two sides
void emit_glyph(const glyph& g, const vec2& at, const vec2& across, const vec2& down, const rgba& color) {
  ctr.gfx.use_solid_texture(g.page);
  ctr.gfx.quad({at.x, at.y, g.u0, g.v0, color}, {at.x + down.x, at.y + down.y, g.u0, g.v1, color},
               {at.x + across.x + down.x, at.y + across.y + down.y, g.u1, g.v1, color},
               {at.x + across.x, at.y + across.y, g.u1, g.v0, color});
}

// cubic ease in and out
constexpr float ease_cubic_in_out(float t, float b, float c, float d) {
  t /= 0.5f * d;
  if (t < 1) {
    return 0.5f * c * t * t * t + b;
  }
  t -= 2;
  return 0.5f * c * (t * t * t + 2.0f) + b;
}

constexpr int max_curve_segments = 24;
// ease from 0 to 1 at the end of each segment, by number of segments
constexpr auto curve_points = [] {
  std::array<std::array<float, max_curve_segments + 1>, max_curve_segments + 1> points = {};
  for (int count = 1; count <= max_curve_segments; ++count) {
    for (int i = 0; i <= count; ++i) {
      points[count][i] = ease_cubic_in_out(i, 0, 1, count);
    }
  }
  return points;
}();

// solid_strip with the edges softened the way draw_aa_strip does the sheet: each rung is pulled in by
// half the fringe and a one pixel fringe fades out past it, for targets with no msaa
void emit_smooth_quad_strip(const vec2* points, int count, const rgba& color) {
  if (ctr.gfx.has_smooth_target()) {
    ctr.gfx.solid_strip(points, count, color);
    return;
  }
  constexpr int max_rungs = 25;
  constexpr float feather = 1.0f;
  const int rungs = std::min(count / 2, max_rungs);
  if (rungs < 2) {
    return;
  }

  vec2 core_a[max_rungs];
  vec2 core_b[max_rungs];
  vec2 fringe_a[max_rungs];
  vec2 fringe_b[max_rungs];
  for (int i = 0; i < rungs; i++) {
    const vec2& a = points[2 * i];
    const vec2& b = points[2 * i + 1];
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    const float len = std::sqrt(dx * dx + dy * dy);
    const float shrink = len > 0 ? std::min(feather / 2, len * 0.4f) / len : 0;
    const float out = len > 0 ? feather / len : 0;
    core_a[i] = {a.x - dx * shrink, a.y - dy * shrink};
    core_b[i] = {b.x + dx * shrink, b.y + dy * shrink};
    fringe_a[i] = {core_a[i].x + dx * out, core_a[i].y + dy * out};
    fringe_b[i] = {core_b[i].x - dx * out, core_b[i].y - dy * out};
  }

  const rgba clear = {color.r, color.g, color.b, 0};
  for (int i = 1; i < rungs; i++) {
    // fringe, core, fringe, each walked from the a side to the b side like solid_strip's quads
    ctr.gfx.solid_quad(fringe_a[i - 1], core_a[i - 1], core_a[i], fringe_a[i], clear, color, color, clear);
    ctr.gfx.solid_quad(core_a[i - 1], core_b[i - 1], core_b[i], core_a[i], color);
    ctr.gfx.solid_quad(core_b[i - 1], fringe_b[i - 1], fringe_b[i], core_b[i], color, clear, clear, color);
  }
}

}  // namespace

void drawPixel(float x, float y, const colorRGB& col, unsigned char alpha) {
  emit_rect(static_cast<int>(x), static_cast<int>(y), 1, 1, to_rgba(col, alpha));
}

void drawLineEx(float xi, float yi, float xf, float yf, float thick, const colorRGB& col, unsigned char alpha) {
  const rgba color = to_rgba(col, alpha);

  const float dx = xf - xi;
  const float dy = yf - yi;
  const float length = std::sqrt(dx * dx + dy * dy);
  if (!(length > 0 && thick > 0)) {
    return;
  }
  const float scale = thick / (2 * length);
  const vec2 radius = {-scale * dy, scale * dx};
  const vec2 strip[4] = {{xi - radius.x, yi - radius.y},
                         {xi + radius.x, yi + radius.y},
                         {xf - radius.x, yf - radius.y},
                         {xf + radius.x, yf + radius.y}};
  ctr.gfx.solid_strip(strip, 4, color);
}

void draw_line_smooth(float xi, float yi, float xf, float yf, float thick, const colorRGB& col,
                      unsigned char alpha) {
  const rgba color = to_rgba(col, alpha);

  // the same corners as drawLineEx, with soft edges
  const float dx = xf - xi;
  const float dy = yf - yi;
  const float length = std::sqrt(dx * dx + dy * dy);
  if (!(length > 0 && thick > 0)) {
    return;
  }
  const float scale = thick / (2 * length);
  const vec2 radius = {-scale * dy, scale * dx};
  const vec2 strip[4] = {{xi - radius.x, yi - radius.y},
                         {xi + radius.x, yi + radius.y},
                         {xf - radius.x, yf - radius.y},
                         {xf + radius.x, yf + radius.y}};
  emit_smooth_quad_strip(strip, 4, color);
}

void drawLineBezier(float xi, float yi, float xf, float yf, float thick, const colorRGB& col) {
  const rgba color = to_rgba(col);

  constexpr float most_off = 0.2f;  // pixels between a segment and the curve
  const float span_x = xf - xi;
  const float span_y = yf - yi;
  // distance of a single segment from the curve, which shrinks with the square of their number
  const float height = std::fabs(span_y);
  const float bend = std::min(1.5f * height, 0.61f * std::sqrt(std::fabs(span_x) * height));
  const float wanted = std::sqrt(bend / most_off);
  int segments = max_curve_segments;
  if (wanted < max_curve_segments) {
    // rounded up
    segments = static_cast<int>(wanted);
    segments = std::max(1, segments + (segments < wanted));
  }
  const float step = span_x / static_cast<float>(segments);

  vec2 points[2 * max_curve_segments + 2];
  vec2 previous = {xi, yi};
  for (int i = 1; i <= segments; i++) {
    vec2 current;
    current.y = yi + span_y * curve_points[segments][i];
    current.x = previous.x + step;

    const float dy = current.y - previous.y;
    const float dx = current.x - previous.x;
    const float size = 0.5f * thick / std::sqrt(dx * dx + dy * dy);
    if (i == 1) {
      points[0] = {previous.x + dy * size, previous.y - dx * size};
      points[1] = {previous.x - dy * size, previous.y + dx * size};
    }
    points[2 * i + 1] = {current.x - dy * size, current.y + dx * size};
    points[2 * i] = {current.x + dy * size, current.y - dx * size};

    previous = current;
  }
  emit_smooth_quad_strip(points, 2 * segments + 2, color);
}

namespace {

void emit_triangle(vec2 p, vec2 q, vec2 r, unsigned char ap, unsigned char aq, unsigned char ar,
                   const colorRGB& col) {
  // back faces are culled, so keep one winding
  const float cross = (q.x - p.x) * (r.y - p.y) - (q.y - p.y) * (r.x - p.x);
  if (cross > 0) {
    std::swap(q, r);
    std::swap(aq, ar);
  }
  // the last corner twice, which leaves the quad's second triangle empty
  const rgba color_r = to_rgba(col, ar);
  ctr.gfx.solid_quad(p, q, r, r, to_rgba(col, ap), to_rgba(col, aq), color_r, color_r);
}

// unit normal of an edge polyline at point i, facing away from the opposite edge
vec2 find_edge_normal(const vec2* edge, const vec2* other, int i, int count) {
  const vec2& prev = edge[i > 0 ? i - 1 : 0];
  const vec2& next = edge[i + 1 < count ? i + 1 : count - 1];
  vec2 normal = {prev.y - next.y, next.x - prev.x};
  const float len = std::sqrt(normal.x * normal.x + normal.y * normal.y);
  if (len == 0) {
    return {0, 0};
  }
  normal = {normal.x / len, normal.y / len};

  // where the two edges meet, fall back to the neighbouring rung to tell outwards
  int j = i;
  if (edge[j].x == other[j].x && edge[j].y == other[j].y) {
    j = i > 0 ? i - 1 : i + 1 < count ? i + 1 : i;
  }
  if (normal.x * (edge[j].x - other[j].x) + normal.y * (edge[j].y - other[j].y) < 0) {
    normal = {-normal.x, -normal.y};
  }
  return normal;
}

}  // namespace

void draw_aa_strip(const vec2* a, const vec2* b, int count, const colorRGB& col, unsigned char alpha) {
  // the sheet is drawn into a render texture without msaa, so long edges get a soft fringe instead
  constexpr int max_count = 32;
  constexpr float feather = 1.0f;
  if (count > max_count) {
    count = max_count;
  }
  if (count < 2) {
    return;
  }

  // pull both edges in by half the fringe so the shape keeps its weight
  vec2 core_a[max_count];
  vec2 core_b[max_count];
  for (int i = 0; i < count; ++i) {
    const float dx = a[i].x - b[i].x;
    const float dy = a[i].y - b[i].y;
    const float len = std::sqrt(dx * dx + dy * dy);
    const float shrink = len > 0 ? std::min(feather / 2, len * 0.4f) / len : 0;
    core_a[i] = {a[i].x - dx * shrink, a[i].y - dy * shrink};
    core_b[i] = {b[i].x + dx * shrink, b[i].y + dy * shrink};
  }

  vec2 fringe_a[max_count];
  vec2 fringe_b[max_count];
  for (int i = 0; i < count; ++i) {
    const vec2 na = find_edge_normal(a, b, i, count);
    const vec2 nb = find_edge_normal(b, a, i, count);
    fringe_a[i] = {core_a[i].x + na.x * feather, core_a[i].y + na.y * feather};
    fringe_b[i] = {core_b[i].x + nb.x * feather, core_b[i].y + nb.y * feather};
  }

  for (int i = 0; i + 1 < count; ++i) {
    emit_triangle(core_a[i], core_b[i], core_a[i + 1], alpha, alpha, alpha, col);
    emit_triangle(core_b[i], core_b[i + 1], core_a[i + 1], alpha, alpha, alpha, col);
    emit_triangle(core_a[i], fringe_a[i], core_a[i + 1], alpha, 0, alpha, col);
    emit_triangle(fringe_a[i], fringe_a[i + 1], core_a[i + 1], 0, 0, alpha, col);
    emit_triangle(core_b[i], fringe_b[i], core_b[i + 1], alpha, 0, alpha, col);
    emit_triangle(fringe_b[i], fringe_b[i + 1], core_b[i + 1], 0, 0, alpha, col);
  }
}

void clearBackground() { ctr.gfx.clear({0, 0, 0, 0}); }
void clearBackground(const colorRGB& col) { ctr.gfx.clear(to_rgba(col)); }

void drawRectangle(float x, float y, float w, float h, const colorRGB& col, unsigned char alpha) {
  emit_rect(x, y, w, h, to_rgba(col, alpha));
}

void drawRectangleLines(float x, float y, float w, float h, float width, const colorRGB& col) {
  const rgba color = to_rgba(col);
  if (width > w || width > h) {
    width = std::min(w, h) / 2;
  }
  emit_rect(x, y, w, width, color);
  emit_rect(x, y + h - width, w, width, color);
  emit_rect(x, y + width, width, h - 2 * width, color);
  emit_rect(x + w - width, y + width, width, h - 2 * width, color);
}

void drawTextEx(const string& msg, const vec2& pos, const colorRGB& col, unsigned char alpha, int size,
                const string& font) {
  drawTextEx(msg, pos.x, pos.y, col, alpha, size, font);
}
void drawTextEx(const string& msg, int x, int y, const colorRGB& col, unsigned char alpha, int size,
                const string& font) {
  font_face& face = ctr.getFont(font, size);
  const rgba color = to_rgba(col, alpha);
  float pen_x = x;
  const char* text = msg.c_str();
  while (const Uint32 codepoint = SDL_StepUTF8(&text, nullptr)) {
    const glyph& g = face.get_glyph(codepoint);
    if (g.width > 0) {
      const vec2 corner = {pen_x + g.offset_x - glyph_atlas::border,
                           static_cast<float>(y + g.offset_y - glyph_atlas::border)};
      emit_glyph(g, corner, {static_cast<float>(g.width + 2 * glyph_atlas::border), 0},
                 {0, static_cast<float>(g.height + 2 * glyph_atlas::border)}, color);
    }
    pen_x += g.advance + TEXT_SPACING;
  }
}

void drawSymbol(int sym, int size, int x, int y, const colorRGB& col, unsigned char alpha, const string& font) {
  drawSymbolRotated(sym, size, x, y, 0, col, alpha, font);
}

void drawSymbolRotated(int sym, int size, float x, float y, float angle, const colorRGB& col, unsigned char alpha,
                       const string& font) {
  // turned about the top left of the glyph's line, which drawSymbol places at x and y
  const glyph& g = ctr.getFont(font, size).get_glyph(sym);
  if (g.width == 0) {
    return;
  }
  const float c = angle == 0 ? 1 : std::cos(DEG2RAD * angle);
  const float s = angle == 0 ? 0 : std::sin(DEG2RAD * angle);
  const float left = g.offset_x - glyph_atlas::border;
  const float top = g.offset_y - glyph_atlas::border;
  const float w = g.width + 2 * glyph_atlas::border;
  const float h = g.height + 2 * glyph_atlas::border;
  emit_glyph(g, {x + left * c - top * s, y + left * s + top * c}, {w * c, w * s}, {-h * s, h * c},
             to_rgba(col, alpha));
}

namespace {

// the point count for a full circle, raised when the one asked for can't look round at this radius
int circle_segments(int segments, float radius) {
  constexpr float error_rate = 0.5f;
  constexpr int min_segments = 4;
  // circles of the same size often follow each other
  static float last_radius = -1;
  static int last_segments = 0;
  if (segments < min_segments && radius == last_radius) {
    return last_segments;
  }
  if (segments < min_segments) {
    const float th = std::acos(2 * std::pow(1 - error_rate / radius, 2.0f) - 1);
    segments = static_cast<int>(360.0f * std::ceil(2 * static_cast<float>(M_PI) / th) / 360);
    if (segments <= 0) {
      segments = min_segments;
    }
    last_radius = radius;
    last_segments = segments;
  }
  return segments;
}

// unit circle points for a segment count, kept so circles need no trig of their own
struct unit_circle {
  // a ring's corners at each step
  vector<vec2> ring;
  // a filled circle's corners every second step, and the points between them
  vector<vec2> sector;
  vector<vec2> sector_mid;
};

const unit_circle& unit_circle_for(int segments) {
  static vector<unit_circle> cache;
  if (segments >= static_cast<int>(cache.size())) {
    cache.resize(segments + 1);
  }
  unit_circle& points = cache[segments];
  if (points.ring.empty()) {
    const float step = 360.0f / static_cast<float>(segments);
    float angle = 0;
    for (int i = 0; i <= segments; i++) {
      points.ring.push_back({std::cos(DEG2RAD * angle), std::sin(DEG2RAD * angle)});
      angle += step;
    }
    angle = 0;
    for (int i = 0; i <= segments / 2; i++) {
      points.sector.push_back({std::cos(DEG2RAD * angle), std::sin(DEG2RAD * angle)});
      points.sector_mid.push_back({std::cos(DEG2RAD * (angle + step)), std::sin(DEG2RAD * (angle + step))});
      angle += step * 2.0f;
    }
  }
  return points;
}

}  // namespace

void drawRing(const vec2& center, float iRad, float oRad, const colorRGB& col, float alpha, float sAngle,
              float eAngle) {
  const rgba color = to_rgba(col, alpha);
  float inner = iRad;
  float outer = oRad;
  if (outer < inner) {
    std::swap(inner, outer);
    if (outer <= 0.0f) {
      outer = 0.1f;
    }
  }
  const auto corner = [&](const vec2& unit, float radius) {
    return vec2{center.x + unit.x * radius, center.y + unit.y * radius};
  };

  // only whole circles come from the cached points
  if (sAngle != 0 || eAngle != 360) {
    if (eAngle < sAngle) {
      std::swap(sAngle, eAngle);
    }
    const int segments =
        std::max(static_cast<int>(1 + oRad), static_cast<int>(std::ceil((eAngle - sAngle) / 90)));
    const float step = (eAngle - sAngle) / segments;
    vec2 last = {std::cos(DEG2RAD * sAngle), std::sin(DEG2RAD * sAngle)};
    for (int i = 1; i <= segments; i++) {
      const float angle = sAngle + i * step;
      const vec2 next = {std::cos(DEG2RAD * angle), std::sin(DEG2RAD * angle)};
      ctr.gfx.solid_quad(corner(last, outer), corner(last, inner), corner(next, inner), corner(next, outer),
                         color);
      last = next;
    }
    return;
  }

  const int segments = circle_segments(static_cast<int>(1 + oRad), outer);
  const unit_circle& points = unit_circle_for(segments);
  if (inner <= 0.0f) {
    // a filled circle, two steps to a quad
    for (int i = 0; i < segments / 2; i++) {
      ctr.gfx.solid_quad(center, corner(points.sector[i + 1], outer), corner(points.sector_mid[i], outer),
                         corner(points.sector[i], outer), color);
    }
    if (segments % 2 == 1) {
      ctr.gfx.solid_quad(center, corner(points.sector_mid[segments / 2], outer),
                         corner(points.sector[segments / 2], outer), center, color);
    }
  }
  else {
    for (int i = 0; i < segments; i++) {
      ctr.gfx.solid_quad(corner(points.ring[i], outer), corner(points.ring[i], inner),
                         corner(points.ring[i + 1], inner), corner(points.ring[i + 1], outer), color);
    }
  }
}

void draw_soft_disc(const vec2& center, float radius, const colorRGB& col, float alpha) {
  constexpr float middle = 0.5f;
  constexpr float middle_alpha = 0.3f;
  const int segments = circle_segments(static_cast<int>(1 + radius), radius);
  const vector<vec2>& ring = unit_circle_for(segments).ring;
  const rgba full = to_rgba(col, alpha);
  const rgba half = to_rgba(col, alpha * middle_alpha);
  const rgba clear = to_rgba(col, 0);
  const auto corner = [&](const vec2& unit, float share) {
    return vec2{center.x + unit.x * radius * share, center.y + unit.y * radius * share};
  };
  for (int i = 0; i < segments; i++) {
    const vec2 near = corner(ring[i], middle);
    const vec2 next_near = corner(ring[i + 1], middle);
    ctr.gfx.solid_quad(near, center, center, next_near, half, full, full, half);
    ctr.gfx.solid_quad(corner(ring[i], 1), near, next_near, corner(ring[i + 1], 1), clear, half, half, clear);
  }
}

void draw_gradient_triangle(const color_corner& a, const color_corner& b, const color_corner& c) {
  // back faces are culled
  const float cross = (b.at.x - a.at.x) * (c.at.y - a.at.y) - (b.at.y - a.at.y) * (c.at.x - a.at.x);
  const color_corner& second = cross > 0 ? c : b;
  const color_corner& third = cross > 0 ? b : c;
  const rgba third_col = to_rgba(third.col, third.alpha);
  ctr.gfx.solid_quad(a.at, second.at, third.at, third.at, to_rgba(a.col, a.alpha),
                     to_rgba(second.col, second.alpha), third_col, third_col);
}

void draw_gradient_arc(const vec2& center, float radius, float thick, double start, double end,
                       const colorRGB& start_col, float start_alpha, const colorRGB& end_col,
                       float end_alpha) {
  constexpr double most_off = 0.1;  // pixels between a segment and the arc
  const double step = 2 * std::acos(1 - std::min(most_off / radius, 1.0));
  const int segments = std::max(1, static_cast<int>(std::ceil((end - start) * 2 * M_PI / step)));
  const auto find_unit = [&](int i) {
    const double angle = 2 * M_PI * (start + (end - start) * i / segments);
    return vec2{static_cast<float>(std::sin(angle)), static_cast<float>(-std::cos(angle))};
  };
  const auto corner = [&](const vec2& unit, float distance) {
    return vec2{center.x + unit.x * distance, center.y + unit.y * distance};
  };
  const auto find_col = [&](int i) {
    const double ratio = static_cast<double>(i) / segments;
    return to_rgba(colorLERP(start_col, end_col, ratio), start_alpha + (end_alpha - start_alpha) * ratio);
  };
  const float inner = std::max(0.0f, radius - thick / 2);
  const float outer = radius + thick / 2;
  vec2 last = find_unit(0);
  rgba last_col = find_col(0);
  for (int i = 1; i <= segments; i++) {
    const vec2 next = find_unit(i);
    const rgba next_col = find_col(i);
    ctr.gfx.solid_quad(corner(last, outer), corner(last, inner), corner(next, inner), corner(next, outer),
                       last_col, last_col, next_col, next_col);
    last = next;
    last_col = next_col;
  }
}

void drawGradientLineH(const vec2& a, const vec2& b, float thick, const colorRGB& col, float alphaA,
                       float alphaB) {
  emit_rect(a.x, static_cast<int>(a.y - thick / 2.0), b.x - a.x, static_cast<int>(thick), to_rgba(col, alphaB),
            to_rgba(col, alphaA));
}

void drawTextureEx(const texture& tex, const vec2& pos, float scale) {
  const rgba white = {255, 255, 255, 255};
  const float right = pos.x + tex.width * scale;
  const float bottom = pos.y + tex.height * scale;
  ctr.gfx.use_texture(tex.id);
  ctr.gfx.quad({pos.x, pos.y, 0, 0, white}, {pos.x, bottom, 0, 1, white}, {right, bottom, 1, 1, white},
               {right, pos.y, 1, 0, white});
}

void draw_fullscreen_icon(const rect& box, bool fullscreen, bool hover) {
  if (hover) {
    drawRectangle(box.x, box.y, box.width, box.height, ctr.bgMenuShade);
  }
  constexpr int margin = 5;
  constexpr int arm = 4;
  for (const bool right : {false, true}) {
    for (const bool low : {false, true}) {
      // the two arms of a corner meet at its outer end, or at its inner end when fullscreen
      const int x = right ? box.x + box.width - margin - arm : box.x + margin;
      const int y = low ? box.y + box.height - margin - arm : box.y + margin;
      drawRectangle(x, low != fullscreen ? y + arm - 1 : y, arm, 1, ctr.bgDark);
      drawRectangle(right != fullscreen ? x + arm - 1 : x, y, 1, arm, ctr.bgDark);
    }
  }
}

void draw_target(const render_target& target, const vec2& pos) {
  draw_target(target, pos, target.tex.width, target.tex.height);
}

void draw_target(const render_target& target, const vec2& pos, float w, float h) {
  // render targets are stored bottom row first
  const rgba white = {255, 255, 255, 255};
  const float right = pos.x + w;
  const float bottom = pos.y + h;
  ctr.gfx.use_texture(target.tex.id);
  ctr.gfx.quad({pos.x, pos.y, 0, 1, white}, {pos.x, bottom, 0, 0, white}, {right, bottom, 1, 0, white},
               {right, pos.y, 1, 1, white});
}

void draw_shader_rect(float x, float y, float w, float h) {
  const rgba white = {255, 255, 255, 255};
  ctr.gfx.use_solid();
  ctr.gfx.quad({x, y, 0, 0, white}, {x, y + h, 0, 1, white}, {x + w, y + h, 1, 1, white},
               {x + w, y, 1, 0, white});
}

const vec2 measureTextEx(const string& msg, int size, const string& font) {
  return ctr.getFont(font, size).measure(msg);
}

ostream& operator<<(ostream& out, const vec2& vec) {
  out << "{" << vec.x << ", " << vec.y << "} (vec2)";
  return out;
}

ostream& operator<<(ostream& out, const vec3& vec) {
  out << "{" << vec.x << ", " << vec.y << ", " << vec.z << "} (vec3)";
  return out;
}
