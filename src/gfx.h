#pragma once

#include <vector>

#include "box.h"
#include "gfx_types.h"

using std::vector;

struct vertex {
  float x;
  float y;
  float u;
  float v;
  rgba col;
};

struct shader_program {
  unsigned int id = 0;
  int view_size = -1;
  // ids of the textures sampled aside from texture0, bound from unit 1 up
  vector<unsigned int> samplers;
};

// gl blend factors, for color and for alpha
struct blend_mode {
  int src;
  int dst;
  int src_alpha;
  int dst_alpha;

  bool operator==(const blend_mode& other) const = default;
};

// reads targets a few frames late, which spares a wait for the gpu
class frame_reader {
 public:
  void init(int w, int h);
  void unload();

  void queue(const render_target& target);
  // copies out the first channel of the oldest queued target, from the bottom row up
  void take(vector<unsigned char>& pixels);

  bool is_full() const { return queued == buffer_count; }
  bool is_empty() const { return queued == 0; }

 private:
  static constexpr int buffer_count = 3;

  unsigned int buffers[buffer_count] = {};
  int width = 0;
  int height = 0;
  int next = 0;
  int queued = 0;
};

// batches quads in pixels, y down, and draws them in order whenever the state they need changes
class gfx_controller {
 public:
  bool init();
  void unload();

  // drawn with whenever no other shader is set
  void set_default_shader(const shader_program* prog);

  texture load_texture(int width, int height, const unsigned char* pixels);
  // one channel, read as the alpha of white
  texture load_alpha_texture(int width, int height, const unsigned char* pixels);
  // four float channels, unfiltered
  texture load_data_texture(int width, int height);
  void update_alpha_texture(const texture& tex, int x, int y, int width, int height,
                            const unsigned char* pixels);
  void update_data_texture(const texture& tex, int width, int height, const float* data, int first_row = 0);
  void unload_texture(texture& tex);

  render_target load_target(int width, int height);
  // can also be drawn into with several samples per pixel
  render_target load_smooth_target(int width, int height);
  // makes what was drawn into a smooth target readable
  void resolve(const render_target& target);
  // one channel
  render_target load_byte_target(int width, int height);
  // half float channels, for colors past 1
  render_target load_light_target(int width, int height);
  void unload_target(render_target& target);

  void begin_target(const render_target& target);
  // whether the current target smooths the edges of what is drawn into it
  bool has_smooth_target() const { return current_target != nullptr && current_target->smooth; }
  void begin_shader(const shader_program& prog);
  void end_shader();
  // colors already multiplied by their alpha, where less alpha adds light
  void begin_premultiplied_blend();
  void begin_add_blend();
  void begin_replace_blend();
  void end_blend();
  void begin_scissor(int x, int y, int width, int height);
  void end_scissor();

  void clear(const rgba& col);
  void flush();
  // binds the vertex state again after drawing without the batch
  void restore_state();
  // draws what is batched with a shader about to change
  void flush_shader(const shader_program& prog);

  // copies one column of the current target into a texture as tall as it
  void copy_column(const texture& tex, int x);
  // copies one row of it into a texture as wide as it, from left to right
  void copy_row(const texture& tex, int y);
  // copies all of the target
  void copy_target(const texture& tex);
  // draws what is batched and binds a target to read from, until restore_target
  void bind_read(const render_target& target);
  // the part of an area that is inside the target
  vector<rgba> read_pixels(const render_target& target, const rect& area);
  void restore_target() { bind_target(); }
  // copies a target to the window
  // shows the lower left part of the target that fits the window
  void present(const render_target& target, int width, int height);

  // until end_turn, x goes up or down from the corner and y goes left from it
  void begin_turn(const vec2& corner, bool up) {
    turned = up ? turn::UP : turn::DOWN;
    turn_corner = corner;
  }
  // until end_turn, x goes left from the corner
  void begin_mirror(const vec2& corner) {
    turned = turn::MIRRORED;
    turn_corner = corner;
  }
  void end_turn() { turned = turn::NONE; }

  // shapes drawn while level is above 0 are also kept as light, scaled by it
  void set_light(float level) { light = level; }
  bool has_light() const { return !lit_vertices.empty(); }
  // adds the kept shapes to the current target and lets go of them
  void draw_light();

  // a texture whose texels around solid_uv are white, which shapes are drawn with
  void set_solid_texture(unsigned int id);
  void use_texture(unsigned int id);
  // keeps any texture in use that has the white texels
  void use_solid();
  void use_solid_texture(unsigned int id);

  // corners in order: top left, bottom left, bottom right, top right
  void quad(const vertex& a, const vertex& b, const vertex& c, const vertex& d) {
    if (vertex_count + 4 > max_vertices) {
      flush();
    }
    vertex* out = vertices.data() + vertex_count;
    out[0] = a;
    out[1] = b;
    out[2] = c;
    out[3] = d;
    vertex_count += 4;
    if (turned != turn::NONE) {
      turn_quad(out);
    }
    if (light > 0) {
      keep_light(out);
    }
  }
  void solid_quad(const vec2& a, const vec2& b, const vec2& c, const vec2& d, const rgba& col) {
    solid_quad(a, b, c, d, col, col, col, col);
  }
  void solid_quad(const vec2& a, const vec2& b, const vec2& c, const vec2& d, const rgba& col_a,
                  const rgba& col_b, const rgba& col_c, const rgba& col_d) {
    use_solid();
    quad({a.x, a.y, solid_uv, solid_uv, col_a}, {b.x, b.y, solid_uv, solid_uv, col_b},
         {c.x, c.y, solid_uv, solid_uv, col_c}, {d.x, d.y, solid_uv, solid_uv, col_d});
  }

  // quads between rungs of two points each
  void solid_strip(const vec2* points, int count, const rgba& col);

  static constexpr int solid_texture_size = 1024;
  static constexpr int solid_block = 3;

 private:
  // the most that 16 bit indices reach
  static constexpr int max_vertices = 65536;
  static constexpr float solid_uv = solid_block / 2.0f / solid_texture_size;

  texture create_texture(int width, int height, int filter);
  // makes the target's texture ready to draw into
  void attach_target(render_target& target);
  void set_blend(const blend_mode& mode);
  void bind_target();
  void keep_light(const vertex* corners);
  void turn_quad(vertex* corners) const;

  vector<vertex> vertices;
  int vertex_count = 0;

  vector<vertex> lit_vertices;
  float light = 0;

  enum class turn { NONE, UP, DOWN, MIRRORED };
  turn turned = turn::NONE;
  vec2 turn_corner;

  const shader_program* default_shader = nullptr;
  const shader_program* shader = nullptr;
  const render_target* current_target = nullptr;

  unsigned int solid_texture = 0;
  unsigned int bound_texture = 0;
  bool bound_solid = false;
  blend_mode blend = {};

  unsigned int vao = 0;
  unsigned int vertex_buffer = 0;
  unsigned int index_buffer = 0;
};
