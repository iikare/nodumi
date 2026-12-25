#include "voronoi.h"

#include <cmath>

#include "define.h"
#include "lerp.h"
#include "scene.h"
#include "wrap.h"

using std::max;
using std::min;

namespace {

// sites are stored this many to a texture row
constexpr int site_tex_width = 1024;
// the grid aims for about this many sites per cell, and is at most this many cells across
constexpr float sites_per_cell = 3;
constexpr int max_grid = 512;

size_t pixel_hash(int64_t pixel, size_t mask) {
  uint64_t x = static_cast<uint64_t>(pixel) * 0x9E3779B97F4A7C15ull;
  x ^= x >> 29;
  return x & mask;
}

}  // namespace

bool voronoiController::has_view(const site_view& wanted) const {
  return view.width == wanted.width && view.height == wanted.height && view.top == wanted.top &&
         view.falling == wanted.falling && view.zoom == wanted.zoom && view.now_x == wanted.now_x &&
         view.color_mode == wanted.color_mode && view.tonic_offset == wanted.tonic_offset &&
         view.scaled_velocity == wanted.scaled_velocity &&
         std::abs(view.scroll - wanted.scroll) <= spare_screens * view.width && view.colors == wanted.colors;
}

void voronoiController::start_view(const site_view& wanted) {
  view = wanted;
  vertex.clear();
  color.clear();
  site_note.clear();
  site_pixel.clear();
  std::fill(site_table.begin(), site_table.end(), -1);
  dots.clear();
  recolored.clear();
}

void voronoiController::add_note(int note, float x, float y, int column, float radius, const colorRGB& col) {
  const int site = add_site(x, y, column, col);
  site_note[site] = note;
  const rgba dot_color = {static_cast<unsigned char>(col.r), static_cast<unsigned char>(col.g),
                          static_cast<unsigned char>(col.b), 255};
  dots.push_back({note, site, {x, y}, radius, dot_color, false, {}});
}

void voronoiController::finish_view() {
  hide_dots();
  if (!vertex.empty()) {
    upload_sites();
  }
}

void voronoiController::begin_frame(double scroll) {
  shift = view.scroll - scroll;
  // the first of several changes to a dot has its own color
  for (auto it = recolored.rbegin(); it != recolored.rend(); ++it) {
    dots[it->dot].color = it->original;
    dots[it->dot].size = {};
  }
  recolored.clear();
  recolored_sites.clear();
}

const voronoiController::dot_info* voronoiController::find_dot(int note) const {
  const auto it = std::ranges::lower_bound(dots, note, {}, &dot_info::note);
  return it != dots.end() && it->note == note ? &*it : nullptr;
}

voronoiController::dot_size voronoiController::find_size(const note& n, double offset) {
  constexpr double open_s = 0.1;
  constexpr double settle_s = 0.18;
  constexpr double settled = 0.55;
  constexpr double wide = 1.5;  // before it settles
  const double elapsed = std::max(0.0, offset - n.x);
  const double held = n.isOn ? elapsed : min(elapsed, n.duration);
  const double held_s = held / UNIT_TPS;
  const double opened = smooth_step(held_s / open_s);
  const double closed = smooth_step((elapsed - held) / note_scene::fade_time);
  const double center = opened * std::lerp(settled, wide, exp(-held_s / settle_s));
  return {static_cast<float>(1 - opened * (1 - closed)), static_cast<float>(center * (1 - closed))};
}

void voronoiController::set_color(const dot_info& dot, const colorRGB& col, const cell_colors& cell,
                                  float light, const dot_size& size) {
  const int index = &dot - dots.data();
  recolored.push_back({index, dot.color, light});
  dots[index].size = size;
  dots[index].color = {static_cast<unsigned char>(col.r), static_cast<unsigned char>(col.g),
                       static_cast<unsigned char>(col.b), 255};
  if (site_note[dot.site] == dot.note) {
    recolored_sites.push_back({dot.site, cell});
  }
}

void voronoiController::grow_site_table() {
  size_t size = max<size_t>(1024, site_table.size());
  while (size < 4 * (site_pixel.size() + 1)) {
    size *= 2;
  }
  site_table.assign(size, -1);
  for (size_t i = 0; i < site_pixel.size(); i++) {
    size_t slot = pixel_hash(site_pixel[i], size - 1);
    while (site_table[slot] != -1) {
      slot = (slot + 1) & (size - 1);
    }
    site_table[slot] = i;
  }
}

int voronoiController::add_site(float x, float y, int column, const colorRGB& col) {
  if (site_table.size() < 2 * (site_pixel.size() + 1)) {
    grow_site_table();
  }
  const int64_t pixel = (static_cast<int64_t>(column) << 32) | static_cast<uint32_t>(std::lround(y));
  const vec2 site = {x / view.width, 1 - y / view.height};

  const size_t mask = site_table.size() - 1;
  size_t slot = pixel_hash(pixel, mask);
  while (site_table[slot] != -1) {
    const int existing = site_table[slot];
    if (site_pixel[existing] == pixel) {
      vertex[existing] = site;
      color[existing] = col;
      return existing;
    }
    slot = (slot + 1) & mask;
  }
  site_table[slot] = vertex.size();
  site_pixel.push_back(pixel);
  vertex.push_back(site);
  color.push_back(col);
  site_note.push_back(-1);
  return vertex.size() - 1;
}

void voronoiController::fit_texture(texture& data_tex, int width, int height) {
  if (data_tex.id != 0 && data_tex.width == width && data_tex.height >= height) {
    return;
  }
  // rows grow in powers of two, so a few more sites don't mean a new texture every frame
  int rows = 1;
  while (rows < height) {
    rows *= 2;
  }
  ctr.gfx.unload_texture(data_tex);
  data_tex = ctr.gfx.load_data_texture(width, rows);
}

void voronoiController::upload_sites() {
  const int count = vertex.size();

  // the grid covers every site and wherever the screen can scroll to, in square cells of a few sites each
  float x0 = -spare_screens;
  float x1 = 1 + spare_screens;
  float y0 = 0;
  float y1 = 1;
  for (const auto& site : vertex) {
    x0 = min(x0, site.x);
    x1 = max(x1, site.x);
    y0 = min(y0, site.y);
    y1 = max(y1, site.y);
  }
  const float span_x = x1 - x0;
  const float span_y = y1 - y0;
  float cell = std::sqrt(span_x * span_y * sites_per_cell / max(count, 1));
  const int grid_w = std::clamp(static_cast<int>(std::ceil(span_x / cell)), 1, max_grid);
  const int grid_h = std::clamp(static_cast<int>(std::ceil(span_y / cell)), 1, max_grid);
  cell = max(span_x / grid_w, span_y / grid_h);

  // counting sort by cell, so each cell's sites sit next to each other
  cell_of.resize(count);
  cell_fill.assign(grid_w * grid_h, 0);
  for (int i = 0; i < count; i++) {
    const int cx = std::clamp(static_cast<int>((vertex[i].x - x0) / cell), 0, grid_w - 1);
    const int cy = std::clamp(static_cast<int>((vertex[i].y - y0) / cell), 0, grid_h - 1);
    cell_of[i] = cy * grid_w + cx;
    cell_fill[cell_of[i]]++;
  }

  cell_buffer.assign(grid_w * grid_h * 4, 0);
  int start = 0;
  for (int c = 0; c < grid_w * grid_h; c++) {
    cell_buffer[4 * c] = start;
    cell_buffer[4 * c + 1] = cell_fill[c];
    start += cell_fill[c];
    // from here on, the next free slot in the cell
    cell_fill[c] = cell_buffer[4 * c];
  }

  // each cell's search starts at the ring of the nearest occupied cell, found with a forward and a backward
  // chessboard distance pass
  const float far = grid_w + grid_h;
  for (int c = 0; c < grid_w * grid_h; c++) {
    cell_buffer[4 * c + 2] = cell_buffer[4 * c + 1] > 0 ? 0 : far;
  }
  const auto relax = [&](int x, int y, int nx, int ny) {
    if (nx >= 0 && nx < grid_w && ny >= 0 && ny < grid_h) {
      float& ring = cell_buffer[4 * (y * grid_w + x) + 2];
      ring = min(ring, cell_buffer[4 * (ny * grid_w + nx) + 2] + 1);
    }
  };
  for (int y = 0; y < grid_h; y++) {
    for (int x = 0; x < grid_w; x++) {
      relax(x, y, x - 1, y);
      relax(x, y, x - 1, y - 1);
      relax(x, y, x, y - 1);
      relax(x, y, x + 1, y - 1);
    }
  }
  for (int y = grid_h - 1; y >= 0; y--) {
    for (int x = grid_w - 1; x >= 0; x--) {
      relax(x, y, x + 1, y);
      relax(x, y, x + 1, y + 1);
      relax(x, y, x, y + 1);
      relax(x, y, x - 1, y + 1);
    }
  }

  const int rows = max(1, (count + site_tex_width - 1) / site_tex_width);
  site_buffer.assign(rows * site_tex_width * 4, 0);
  color_buffer.assign(rows * site_tex_width * 4, 0);
  site_slot.resize(count);
  for (int i = 0; i < count; i++) {
    const int slot = cell_fill[cell_of[i]]++;
    site_slot[i] = slot;
    site_buffer[4 * slot] = vertex[i].x;
    site_buffer[4 * slot + 1] = vertex[i].y;
    write_color(i, {color[i], color[i], 0});
  }
  uploaded_sites.clear();
  texture_rows = rows;

  fit_texture(site_tex, site_tex_width, rows);
  fit_texture(color_tex, site_tex_width, rows);
  fit_texture(cell_tex, max_grid, max_grid);
  ctr.gfx.update_data_texture(site_tex, site_tex_width, rows, site_buffer.data());
  ctr.gfx.update_data_texture(color_tex, site_tex_width, rows, color_buffer.data());
  ctr.gfx.update_data_texture(cell_tex, grid_w, grid_h, cell_buffer.data());

  ctr.setShaderValue("SH_VORONOI", "site_tex_width", site_tex_width);
  ctr.setShaderValue("SH_VORONOI", "grid_width", grid_w);
  ctr.setShaderValue("SH_VORONOI", "grid_height", grid_h);
  ctr.setShaderValue("SH_VORONOI", "grid_origin", vec2{x0, y0});
  ctr.setShaderValue("SH_VORONOI", "cell_size", cell);
  ctr.setShaderValue("SH_VORONOI", "screen_size",
                     vec2{static_cast<float>(view.width), static_cast<float>(view.height)});
}

void voronoiController::unloadData() {
  for (texture* data_tex : {&site_tex, &color_tex, &cell_tex}) {
    ctr.gfx.unload_texture(*data_tex);
  }
}

void voronoiController::write_color(int site, const cell_colors& cell) {
  // floats hold up to 24 bits exactly
  const auto pack = [](const colorRGB& c) {
    return static_cast<float>(std::lround(c.r) << 16 | std::lround(c.g) << 8 | std::lround(c.b));
  };
  float* texel = &color_buffer[4 * site_slot[site]];
  texel[0] = pack(cell.border);
  texel[1] = pack(cell.fill);
  texel[2] = cell.level;
}

void voronoiController::upload_colors() {
  if (recolored_sites == uploaded_sites) {
    return;
  }
  changed_rows.clear();
  for (const recolored_site& old : uploaded_sites) {
    write_color(old.site, {color[old.site], color[old.site], 0});
    changed_rows.push_back(site_slot[old.site] / site_tex_width);
  }
  for (const auto& [site, cell] : recolored_sites) {
    write_color(site, cell);
    changed_rows.push_back(site_slot[site] / site_tex_width);
  }
  std::ranges::sort(changed_rows);
  const auto repeated = std::ranges::unique(changed_rows);
  changed_rows.erase(repeated.begin(), repeated.end());
  for (const int row : changed_rows) {
    ctr.gfx.update_data_texture(color_tex, site_tex_width, 1, &color_buffer[4 * site_tex_width * row], row);
  }
  uploaded_sites = recolored_sites;
}

void voronoiController::render(int voro_y) {
  if (vertex.empty()) {
    return;
  }
  upload_colors();
  ctr.setShaderValue("SH_VORONOI", "scroll_shift", shift / view.width);
  ctr.setShaderValue("SH_VORONOI", "bg_color", ctr.get_cell_color());
  ctr.setShaderValue("SH_VORONOI", "render_bound", static_cast<float>(voro_y) / view.height);

  // the shader smooths its own edges, so it draws straight into the frame
  ctr.beginShaderMode("SH_VORONOI");
  ctr.setShaderTexture("SH_VORONOI", "site_data", site_tex);
  ctr.setShaderTexture("SH_VORONOI", "site_color", color_tex);
  ctr.setShaderTexture("SH_VORONOI", "cell_data", cell_tex);
  draw_shader_rect(0, 0, view.width, view.height);
  ctr.endShaderMode();
}

void voronoiController::hide_dots() {
  // walking back from the last note, a dot is hidden once the later dots on its pixel cover all of it
  site_cover.assign(vertex.size(), {{0, 0}, -1});
  for (int i = static_cast<int>(dots.size()) - 1; i >= 0; i--) {
    dot_info& dot = dots[i];
    dot_cover& cover = site_cover[dot.site];
    if (cover.radius < 0) {
      cover = {dot.center, dot.radius};
      continue;
    }
    const float offset = std::hypot(dot.center.x - cover.center.x, dot.center.y - cover.center.y);
    dot.hidden = dot.radius + offset <= cover.radius;
    if (!dot.hidden) {
      cover.radius = max(cover.radius, dot.radius - offset);
    }
  }
}

void voronoiController::draw_dots() {
  // only seen as light, under the dots
  for (const recolored_dot& lit : recolored) {
    if (lit.light > 0) {
      const dot_info& dot = dots[lit.dot];
      ctr.gfx.set_light(lit.light);
      drawRing({dot.center.x + shift, dot.center.y}, 0, max(1.0f, dot.radius - 1), dot.color);
    }
  }
  ctr.gfx.set_light(0);

  // one quad per dot, a pixel wider than it all round, which the shader cuts into a smooth circle
  ctr.setShaderValue("SH_DISC", "outline", 0.0f);
  ctr.beginShaderMode("SH_DISC");
  ctr.gfx.use_solid();
  const float width = view.width;
  for (const dot_info& dot : dots) {
    const float radius = dot.radius * dot.size.whole;
    const float half = radius + 1;
    const float x = dot.center.x + shift;
    if (dot.hidden || radius <= 0 || x + half <= 0 || x - half >= width) {
      continue;
    }
    const float reach = half / radius;
    const float left = x - half;
    const float right = x + half;
    const float top = dot.center.y - half;
    const float bottom = dot.center.y + half;
    ctr.gfx.quad({left, top, -reach, -reach, dot.color}, {left, bottom, -reach, reach, dot.color},
                 {right, bottom, reach, reach, dot.color}, {right, top, reach, -reach, dot.color});
  }
  ctr.endShaderMode();

  vector<disc> centers;
  for (const recolored_dot& lit : recolored) {
    const dot_info& dot = dots[lit.dot];
    if (!dot.hidden) {
      centers.push_back(
          {{dot.center.x + shift, dot.center.y}, dot.radius * dot.size.center, ctr.get_cell_color()});
    }
  }
  draw_discs(centers);
}
