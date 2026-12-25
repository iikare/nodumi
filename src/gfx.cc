#include "gfx.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <utility>

#include "define.h"
#include "gl.h"
#include "log.h"

namespace {

// leaves premultiplied color in a target that starts out clear
constexpr blend_mode blend_alpha = {GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA};
constexpr blend_mode blend_premultiplied = {GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA};
constexpr blend_mode blend_light = {GL_SRC_ALPHA, GL_ONE, GL_ONE, GL_ONE};
constexpr blend_mode blend_add = {GL_ONE, GL_ONE, GL_ONE, GL_ONE};
constexpr blend_mode blend_replace = {GL_ONE, GL_ZERO, GL_ONE, GL_ZERO};

}  // namespace

bool gfx_controller::init() {
  if (!gl_load()) {
    return false;
  }

  vertices.resize(max_vertices);
  vector<uint16_t> indices;
  indices.reserve(max_vertices / 4 * 6);
  for (int i = 0; i < max_vertices; i += 4) {
    for (const int corner : {0, 1, 2, 0, 2, 3}) {
      indices.push_back(i + corner);
    }
  }

  glGenVertexArrays(1, &vao);
  glGenBuffers(1, &vertex_buffer);
  glGenBuffers(1, &index_buffer);
  glBindVertexArray(vao);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, index_buffer);
  glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(uint16_t), indices.data(), GL_STATIC_DRAW);
  glBindBuffer(GL_ARRAY_BUFFER, vertex_buffer);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(vertex),
                        reinterpret_cast<void*>(offsetof(vertex, x)));
  glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(vertex),
                        reinterpret_cast<void*>(offsetof(vertex, u)));
  glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(vertex),
                        reinterpret_cast<void*>(offsetof(vertex, col)));
  for (int i = 0; i < 3; i++) {
    glEnableVertexAttribArray(i);
  }

  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  // shapes with negative sizes are left out
  glEnable(GL_CULL_FACE);
  glEnable(GL_BLEND);
  set_blend(blend_alpha);
  return true;
}

void gfx_controller::unload() {
  if (vao == 0) {
    return;
  }
  glDeleteBuffers(1, &vertex_buffer);
  glDeleteBuffers(1, &index_buffer);
  glDeleteVertexArrays(1, &vao);
  vao = 0;
}

void gfx_controller::set_default_shader(const shader_program* prog) {
  default_shader = prog;
  shader = prog;
}

texture gfx_controller::create_texture(int width, int height, int filter) {
  texture tex = {0, width, height};
  glGenTextures(1, &tex.id);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, tex.id);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  return tex;
}

texture gfx_controller::load_texture(int width, int height, const unsigned char* pixels) {
  const texture tex = create_texture(width, height, GL_LINEAR);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
  return tex;
}

texture gfx_controller::load_alpha_texture(int width, int height, const unsigned char* pixels) {
  const texture tex = create_texture(width, height, GL_LINEAR);
  constexpr GLint swizzle[] = {GL_ONE, GL_ONE, GL_ONE, GL_RED};
  glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, swizzle);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, width, height, 0, GL_RED, GL_UNSIGNED_BYTE, pixels);
  return tex;
}

texture gfx_controller::load_data_texture(int width, int height) {
  const texture tex = create_texture(width, height, GL_NEAREST);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, width, height, 0, GL_RGBA, GL_FLOAT, nullptr);
  return tex;
}

void gfx_controller::update_alpha_texture(const texture& tex, int x, int y, int width, int height,
                                          const unsigned char* pixels) {
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, tex.id);
  glTexSubImage2D(GL_TEXTURE_2D, 0, x, y, width, height, GL_RED, GL_UNSIGNED_BYTE, pixels);
}

void gfx_controller::update_data_texture(const texture& tex, int width, int height, const float* data,
                                         int first_row) {
  flush();
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, tex.id);
  glTexSubImage2D(GL_TEXTURE_2D, 0, 0, first_row, width, height, GL_RGBA, GL_FLOAT, data);
}

void gfx_controller::unload_texture(texture& tex) {
  if (tex.id == 0) {
    return;
  }
  flush();
  if (bound_texture == tex.id) {
    bound_texture = 0;
    bound_solid = false;
  }
  glDeleteTextures(1, &tex.id);
  tex = {};
}

render_target gfx_controller::load_target(int width, int height) {
  render_target target;
  target.tex = create_texture(width, height, GL_LINEAR);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
  attach_target(target);
  return target;
}

render_target gfx_controller::load_smooth_target(int width, int height) {
  render_target target = load_target(width, height);

  constexpr int wanted_samples = 8;
  int max_samples = 0;
  glGetIntegerv(GL_MAX_SAMPLES, &max_samples);
  glGenRenderbuffers(1, &target.sample_buffer);
  glBindRenderbuffer(GL_RENDERBUFFER, target.sample_buffer);
  glRenderbufferStorageMultisample(GL_RENDERBUFFER, std::min(wanted_samples, max_samples), GL_RGBA8, width,
                                   height);
  glGenFramebuffers(1, &target.sample_id);
  glBindFramebuffer(GL_FRAMEBUFFER, target.sample_id);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, target.sample_buffer);
  if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
    logW(LL_WARN, "no multisampling at size", width, "x", height);
    glDeleteFramebuffers(1, &target.sample_id);
    glDeleteRenderbuffers(1, &target.sample_buffer);
    target.sample_id = 0;
    target.sample_buffer = 0;
  }
  bind_target();
  return target;
}

void gfx_controller::resolve(const render_target& target) {
  if (!target.smooth) {
    return;
  }
  flush();
  const int width = target.tex.width;
  const int height = target.tex.height;
  glBindFramebuffer(GL_READ_FRAMEBUFFER, target.sample_id);
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target.id);
  glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  bind_target();
}

render_target gfx_controller::load_byte_target(int width, int height) {
  render_target target;
  target.tex = create_texture(width, height, GL_NEAREST);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, width, height, 0, GL_RED, GL_UNSIGNED_BYTE, nullptr);
  attach_target(target);
  return target;
}

render_target gfx_controller::load_light_target(int width, int height) {
  render_target target;
  target.tex = create_texture(width, height, GL_LINEAR);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width, height, 0, GL_RGBA, GL_FLOAT, nullptr);
  attach_target(target);
  return target;
}

void gfx_controller::attach_target(render_target& target) {
  glGenFramebuffers(1, &target.id);
  glBindFramebuffer(GL_FRAMEBUFFER, target.id);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target.tex.id, 0);
  if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
    logW(LL_CRIT, "incomplete render target with size", target.tex.width, "x", target.tex.height);
  }
  glClearColor(0, 0, 0, 0);
  glClear(GL_COLOR_BUFFER_BIT);

  bind_target();
}

void gfx_controller::unload_target(render_target& target) {
  if (target.id == 0) {
    return;
  }
  flush();
  if (current_target == &target) {
    current_target = nullptr;
  }
  glDeleteFramebuffers(1, &target.id);
  if (target.sample_id != 0) {
    glDeleteFramebuffers(1, &target.sample_id);
    glDeleteRenderbuffers(1, &target.sample_buffer);
  }
  unload_texture(target.tex);
  target = {};
}

void gfx_controller::bind_target() {
  if (current_target == nullptr) {
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return;
  }
  glBindFramebuffer(GL_FRAMEBUFFER, current_target->smooth ? current_target->sample_id : current_target->id);
  glViewport(0, 0, current_target->tex.width, current_target->tex.height);
}

void gfx_controller::begin_target(const render_target& target) {
  if (current_target == &target) {
    return;
  }
  flush();
  current_target = &target;
  bind_target();
}

void gfx_controller::begin_shader(const shader_program& prog) {
  // a shader that failed to compile leaves the default one in place
  const shader_program* next = prog.id != 0 ? &prog : default_shader;
  if (shader != next) {
    flush();
    shader = next;
  }
}

void gfx_controller::end_shader() {
  if (shader != default_shader) {
    flush();
    shader = default_shader;
  }
}

void gfx_controller::set_blend(const blend_mode& mode) {
  if (blend == mode) {
    return;
  }
  flush();
  blend = mode;
  glBlendFuncSeparate(mode.src, mode.dst, mode.src_alpha, mode.dst_alpha);
}

void gfx_controller::begin_premultiplied_blend() { set_blend(blend_premultiplied); }

void gfx_controller::begin_add_blend() { set_blend(blend_add); }

void gfx_controller::begin_replace_blend() { set_blend(blend_replace); }

void gfx_controller::end_blend() { set_blend(blend_alpha); }

void gfx_controller::begin_scissor(int x, int y, int width, int height) {
  if (current_target == nullptr) {
    return;
  }
  flush();
  glEnable(GL_SCISSOR_TEST);
  glScissor(x, current_target->tex.height - (y + height), width, height);
}

void gfx_controller::end_scissor() {
  flush();
  glDisable(GL_SCISSOR_TEST);
}

void gfx_controller::clear(const rgba& col) {
  // anything batched would be cleared away
  vertex_count = 0;
  glClearColor(col.r / 255.0f, col.g / 255.0f, col.b / 255.0f, col.a / 255.0f);
  glClear(GL_COLOR_BUFFER_BIT);
}

void gfx_controller::restore_state() {
  glBindVertexArray(vao);
  glBindBuffer(GL_ARRAY_BUFFER, vertex_buffer);
}

void gfx_controller::flush() {
  if (vertex_count == 0) {
    return;
  }
  const int count = vertex_count;
  vertex_count = 0;
  if (shader == nullptr || current_target == nullptr) {
    return;
  }

  glUseProgram(shader->id);
  glUniform2f(shader->view_size, current_target->tex.width, current_target->tex.height);
  for (unsigned int i = 0; i < shader->samplers.size(); i++) {
    glActiveTexture(GL_TEXTURE1 + i);
    glBindTexture(GL_TEXTURE_2D, shader->samplers[i]);
  }
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, bound_texture);

  // a new store each time, so the gpu can keep reading the last one
  glBufferData(GL_ARRAY_BUFFER, count * sizeof(vertex), vertices.data(), GL_STREAM_DRAW);
  glDrawElements(GL_TRIANGLES, count / 4 * 6, GL_UNSIGNED_SHORT, nullptr);
}

void gfx_controller::flush_shader(const shader_program& prog) {
  if (shader == &prog) {
    flush();
  }
}

void gfx_controller::copy_column(const texture& tex, int x) {
  if (current_target == nullptr) {
    return;
  }
  flush();
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, tex.id);
  glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, std::clamp(x, 0, current_target->tex.width - 1), 0, 1,
                      std::min(tex.height, current_target->tex.height));
}

void gfx_controller::copy_row(const texture& tex, int y) {
  if (current_target == nullptr) {
    return;
  }
  flush();
  const int height = current_target->tex.height;
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, tex.id);
  glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, height - 1 - std::clamp(y, 0, height - 1),
                      std::min(tex.width, current_target->tex.width), 1);
}

void gfx_controller::copy_target(const texture& tex) {
  if (current_target == nullptr) {
    return;
  }
  flush();
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, tex.id);
  glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, std::min(tex.width, current_target->tex.width),
                      std::min(tex.height, current_target->tex.height));
}

void gfx_controller::bind_read(const render_target& target) {
  flush();
  glBindFramebuffer(GL_FRAMEBUFFER, target.id);
}

vector<rgba> gfx_controller::read_pixels(const render_target& target, const rect& area) {
  const int left = std::max(0, area.x);
  const int top = std::max(0, area.y);
  const int width = std::min(target.tex.width, area.x + area.width) - left;
  const int height = std::min(target.tex.height, area.y + area.height) - top;
  if (width <= 0 || height <= 0) {
    return {};
  }
  vector<rgba> pixels(width * height);
  bind_read(target);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(left, target.tex.height - top - height, width, height, GL_RGBA, GL_UNSIGNED_BYTE,
               pixels.data());
  restore_target();
  return pixels;
}

void gfx_controller::present(const render_target& target, int width, int height) {
  flush();
  current_target = nullptr;
  glBindFramebuffer(GL_READ_FRAMEBUFFER, target.id);
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
  glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
}

void gfx_controller::keep_light(const vertex* corners) {
  for (int i = 0; i < 4; i++) {
    vertex lit = corners[i];
    lit.col.a = static_cast<unsigned char>(lit.col.a * light);
    lit_vertices.push_back(lit);
  }
}

void gfx_controller::turn_quad(vertex* corners) const {
  for (int i = 0; i < 4; i++) {
    vertex& v = corners[i];
    if (turned == turn::MIRRORED) {
      v.x = turn_corner.x - v.x;
      continue;
    }
    const float along = v.x;
    v.x = turn_corner.x - v.y;
    v.y = turn_corner.y + (turned == turn::UP ? -along : along);
  }
  if (turned != turn::DOWN) {
    // mirrored, so the corners go the other way around to face the front
    std::swap(corners[1], corners[3]);
  }
}

void gfx_controller::draw_light() {
  light = 0;
  set_blend(blend_light);
  for (size_t i = 0; i + 4 <= lit_vertices.size(); i += 4) {
    const vertex* v = &lit_vertices[i];
    solid_quad({v[0].x, v[0].y}, {v[1].x, v[1].y}, {v[2].x, v[2].y}, {v[3].x, v[3].y}, v[0].col, v[1].col,
               v[2].col, v[3].col);
  }
  lit_vertices.clear();
  end_blend();
}

void gfx_controller::set_solid_texture(unsigned int id) { solid_texture = id; }

void gfx_controller::use_texture(unsigned int id) {
  if (bound_texture != id) {
    flush();
    bound_texture = id;
  }
  bound_solid = false;
}

void gfx_controller::solid_strip(const vec2* points, int count, const rgba& col) {
  use_solid();
  const rgba color = col;
  const int quads = count / 2 - 1;
  for (int first = 0; first < quads;) {
    if (vertex_count + 4 > max_vertices) {
      flush();
    }
    const int last = std::min(quads, first + (max_vertices - vertex_count) / 4);
    vertex* const start = vertices.data() + vertex_count;
    vertex* out = start;
    for (int i = first; i < last; ++i, out += 4) {
      const vec2* rung = points + 2 * i;
      out[0] = {rung[0].x, rung[0].y, solid_uv, solid_uv, color};
      out[1] = {rung[1].x, rung[1].y, solid_uv, solid_uv, color};
      out[2] = {rung[3].x, rung[3].y, solid_uv, solid_uv, color};
      out[3] = {rung[2].x, rung[2].y, solid_uv, solid_uv, color};
    }
    if (turned != turn::NONE) {
      for (vertex* quad = start; quad < out; quad += 4) {
        turn_quad(quad);
      }
    }
    if (light > 0) {
      for (const vertex* quad = start; quad < out; quad += 4) {
        keep_light(quad);
      }
    }
    vertex_count += 4 * (last - first);
    first = last;
  }
}

void gfx_controller::use_solid() {
  if (!bound_solid) {
    use_solid_texture(solid_texture);
  }
}

void gfx_controller::use_solid_texture(unsigned int id) {
  use_texture(id);
  bound_solid = true;
}

void frame_reader::init(int w, int h) {
  unload();
  width = w;
  height = h;
  glGenBuffers(buffer_count, buffers);
  for (const unsigned int buffer : buffers) {
    glBindBuffer(GL_PIXEL_PACK_BUFFER, buffer);
    glBufferData(GL_PIXEL_PACK_BUFFER, width * height, nullptr, GL_STREAM_READ);
  }
  glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
}

void frame_reader::unload() {
  if (buffers[0] != 0) {
    glDeleteBuffers(buffer_count, buffers);
  }
  std::fill(std::begin(buffers), std::end(buffers), 0);
  next = 0;
  queued = 0;
}

void frame_reader::queue(const render_target& target) {
  ctr.gfx.bind_read(target);
  glBindBuffer(GL_PIXEL_PACK_BUFFER, buffers[next]);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(0, 0, width, height, GL_RED, GL_UNSIGNED_BYTE, nullptr);
  glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
  ctr.gfx.restore_target();
  next = (next + 1) % buffer_count;
  queued++;
}

void frame_reader::take(vector<unsigned char>& pixels) {
  const int size = width * height;
  pixels.resize(size);
  glBindBuffer(GL_PIXEL_PACK_BUFFER, buffers[(next + buffer_count - queued) % buffer_count]);
  const void* data = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, size, GL_MAP_READ_BIT);
  if (data != nullptr) {
    std::memcpy(pixels.data(), data, size);
    glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
  }
  glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
  queued--;
}
