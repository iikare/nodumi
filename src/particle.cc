#include "particle.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "define.h"
#include "gl.h"

namespace {

constexpr double step_time = 1 / 120.0;
constexpr float max_life = 2.6f;
constexpr float cell_size = 12;
constexpr float mass_scale = 1024;
constexpr float momentum_scale = 64;
constexpr double tau = 2 * M_PI;

rgba to_bytes(const colorRGB& col) {
  const auto to_byte = [](double value) { return static_cast<unsigned char>(std::clamp(value, 0.0, 255.0)); };
  return {to_byte(col.r), to_byte(col.g), to_byte(col.b), 255};
}

// from 0 to 1
double get_brightness(const colorRGB& col) { return (0.299 * col.r + 0.587 * col.g + 0.114 * col.b) / 255; }

colorRGB mix(const colorRGB& a, const colorRGB& b, double ratio) {
  return colorRGB(a.r + (b.r - a.r) * ratio, a.g + (b.g - a.g) * ratio, a.b + (b.b - a.b) * ratio);
}

// darkens colors that are too bright to read on a light background
colorRGB limit_brightness(const colorRGB& col, double limit) {
  const double brightness = get_brightness(col);
  return brightness > limit ? mix(colorRGB(0, 0, 0), col, limit / brightness) : col;
}

}  // namespace

void particleController::init() {
  if (!gl_has_compute()) {
    logW(LL_WARN, "particle effects need gl 4.3");
    return;
  }

  glGenVertexArrays(1, &vao);
  glGenBuffers(1, &particle_buffer);
  glGenBuffers(1, &grid_buffer);

  glBindVertexArray(vao);
  glBindBuffer(GL_ARRAY_BUFFER, particle_buffer);
  glBufferData(GL_ARRAY_BUFFER, capacity * sizeof(particle), nullptr, GL_DYNAMIC_COPY);
  const auto add_attribute = [](int slot, int type, bool normalized, size_t offset) {
    glVertexAttribPointer(slot, 4, type, normalized, sizeof(particle), reinterpret_cast<void*>(offset));
    glVertexAttribDivisor(slot, 1);
    glEnableVertexAttribArray(slot);
  };
  add_attribute(0, GL_FLOAT, false, offsetof(particle, position));
  add_attribute(1, GL_FLOAT, false, offsetof(particle, age));
  add_attribute(2, GL_UNSIGNED_BYTE, true, offsetof(particle, hot));
  add_attribute(3, GL_UNSIGNED_BYTE, true, offsetof(particle, cool));
  ctr.gfx.restore_state();
  ready = true;
}

void particleController::unload() {
  if (!ready) {
    return;
  }
  glDeleteBuffers(1, &particle_buffer);
  glDeleteBuffers(1, &grid_buffer);
  glDeleteVertexArrays(1, &vao);
  ready = false;
}

void particleController::clear() {
  emitters.clear();
  spawned.clear();
  batches.clear();
  first = 0;
  live_count = 0;
  step_count = 0;
  lead = 0;
  random.seed(1);
}

float particleController::get_random(float low, float high) {
  return low + (high - low) * std::uniform_real_distribution<float>(0, 1)(random);
}

double particleController::get_strength(int index) const {
  const auto& notes = ctr.getNotes();
  return index < static_cast<int>(notes.size()) ? std::clamp(notes[index].velocity / 127.0, 0.1, 1.0) : 0.5;
}

void particleController::add_emitter(int index, const particle_source& source) {
  if (!ready) {
    return;
  }
  emitter& e = emitters[index];
  e.source = source;
  e.sounding = true;
}

void particleController::spawn(int index, const particle_source& source, int count, double speed,
                               double spread_time) {
  const double strength = get_strength(index);
  colorRGB hot_col = mix(source.col, colorRGB(255, 255, 255), 0.3 * glow);
  colorRGB cool_col = mix(source.col, source.col_inv, 0.6);
  if (glow == 0) {
    hot_col = limit_brightness(hot_col, 0.42);
    cool_col = limit_brightness(cool_col, 0.3);
  }
  const rgba hot = to_bytes(hot_col);
  const rgba cool = to_bytes(cool_col);

  for (int i = 0; i < count; i++) {
    if (live_count + static_cast<int>(spawned.size()) >= capacity) {
      return;
    }
    particle p;
    p.position = {static_cast<float>(source.x + source.w * get_random(0, 1)),
                  static_cast<float>(source.y + source.h * get_random(0, 1))};
    const double angle = get_random(0, tau);
    const double push = speed * get_random(0.15f, 1);
    p.velocity = {static_cast<float>(push * cos(angle)), static_cast<float>(push * sin(angle))};
    // starts partway through the frame
    p.age = -get_random(0, 1) * spread_time;
    p.life = get_random(0.35f, 1) * (0.6 + 0.4 * strength) * max_life;
    p.size = get_random(0.7f, 1.5f) * (0.8 + 0.5 * strength);
    p.seed = get_random(0, 1);
    p.hot = hot;
    p.cool = cool;
    spawned.push_back(p);
  }
}

void particleController::update(bool emitting, double scroll, bool on_light) {
  if (!ready) {
    return;
  }
  // a long stall doesn't need to be caught up on
  constexpr double max_frame = 0.1;
  const double dt = std::min(ctr.window.get_frame_time(), max_frame);

  // light can't be added to a light background
  const double brightness = get_brightness(ctr.bgColor);
  glow = on_light ? 0 : std::clamp(1 - 1.6 * brightness, 0.0, ctr.image.exists() ? 0.6 : 1.0);

  if (emitting) {
    constexpr double onset_s = 0.1;
    constexpr double burst_time = 0.03;
    // particles per second
    constexpr double base_rate = 55;
    constexpr double full_rate_notes = 48;
    const double crowd = std::min(1.0, full_rate_notes / std::max<double>(emitters.size(), 1));
    const auto& notes = ctr.getNotes();

    for (auto it = emitters.begin(); it != emitters.end();) {
      auto& [index, e] = *it;
      const double strength = get_strength(index);
      if (!e.sounding) {
        spawn(index, e.source, std::lround(5 * strength * crowd), 30, dt);
        it = emitters.erase(it);
        continue;
      }
      if (e.due == 0) {
        // a seek into the middle of a note has no attack
        const double elapsed =
            index < static_cast<int>(notes.size()) ? (ctr.timeOffset - notes[index].x) / UNIT_TPS : 0;
        if (elapsed < onset_s) {
          spawn(index, e.source, std::lround((3 + 17 * strength) * crowd), 25 + 85 * strength, burst_time);
        }
        e.due = get_random(0, 1);
      }
      e.due += base_rate * (0.35 + 0.65 * strength) * crowd * dt;
      const int count = static_cast<int>(e.due);
      e.due -= count;
      spawn(index, e.source, count, 14, dt);
      e.sounding = false;
      ++it;
    }
  }
  else {
    emitters.clear();
  }
  upload();

  lead += dt;
  while (lead >= step_time) {
    lead -= step_time;
    step_count++;
    if (live_count > 0) {
      run_step(scroll);
    }
  }
  retire();
}

void particleController::upload() {
  if (spawned.empty()) {
    return;
  }
  const int count = spawned.size();
  const int start = (first + live_count) % capacity;
  const int until_wrap = std::min(count, capacity - start);
  glBindBuffer(GL_SHADER_STORAGE_BUFFER, particle_buffer);
  glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
  glBufferSubData(GL_SHADER_STORAGE_BUFFER, start * sizeof(particle), until_wrap * sizeof(particle),
                  spawned.data());
  if (until_wrap < count) {
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, (count - until_wrap) * sizeof(particle),
                    spawned.data() + until_wrap);
  }

  constexpr double max_wait = 0.1;
  const Sint64 longest = std::ceil((max_life + max_wait) / step_time) + 1;
  batches.push_back({step_count + longest, count});
  live_count += count;
  spawned.clear();
}

void particleController::retire() {
  while (!batches.empty() && batches.front().end_step <= step_count) {
    first = (first + batches.front().count) % capacity;
    live_count -= batches.front().count;
    batches.pop_front();
  }
}

void particleController::resize_grid() {
  const int width = std::ceil(ctr.getWidth() / cell_size) + 2;
  const int height = std::ceil(ctr.getHeight() / cell_size) + 2;
  if (width == grid_width && height == grid_height) {
    return;
  }
  grid_width = width;
  grid_height = height;
  glBindBuffer(GL_SHADER_STORAGE_BUFFER, grid_buffer);
  glBufferData(GL_SHADER_STORAGE_BUFFER, width * height * 3 * sizeof(int), nullptr, GL_DYNAMIC_COPY);
}

void particleController::run_step(double scroll) {
  constexpr int group_size = 64;
  constexpr double max_scroll = 400;
  constexpr float rise = 38;
  const int groups = (live_count + group_size - 1) / group_size;

  resize_grid();
  const vec2 grid_size = {static_cast<float>(grid_width), static_cast<float>(grid_height)};
  glBindBuffer(GL_SHADER_STORAGE_BUFFER, grid_buffer);
  glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
  glClearBufferData(GL_SHADER_STORAGE_BUFFER, GL_R32I, GL_RED_INTEGER, GL_INT, nullptr);
  glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, particle_buffer);
  glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, grid_buffer);

  for (const char* name : {"SH_PARTICLE_GRID", "SH_PARTICLE_STEP"}) {
    ctr.setShaderValue(name, "first", first);
    ctr.setShaderValue(name, "count", live_count);
    ctr.setShaderValue(name, "capacity", static_cast<int>(capacity));
    ctr.setShaderValue(name, "grid_size", grid_size);
    ctr.setShaderValue(name, "cell_size", static_cast<float>(cell_size));
    ctr.setShaderValue(name, "mass_scale", static_cast<float>(mass_scale));
    ctr.setShaderValue(name, "momentum_scale", static_cast<float>(momentum_scale));
  }
  const vec2 wind = {static_cast<float>(-0.55 * std::min(scroll, max_scroll)), -rise};
  ctr.setShaderValue("SH_PARTICLE_STEP", "step_time", static_cast<float>(step_time));
  ctr.setShaderValue("SH_PARTICLE_STEP", "now", static_cast<float>(step_count * step_time));
  ctr.setShaderValue("SH_PARTICLE_STEP", "wind", wind);

  glUseProgram(ctr.getShaderData("SH_PARTICLE_GRID").get_program().id);
  glDispatchCompute(groups, 1, 1);
  glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
  glUseProgram(ctr.getShaderData("SH_PARTICLE_STEP").get_program().id);
  glDispatchCompute(groups, 1, 1);
  glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT);
}

void particleController::render() {
  if (!ready || live_count == 0) {
    return;
  }
  const vec2 view_size = {static_cast<float>(ctr.getWidth()), static_cast<float>(ctr.getHeight())};
  ctr.setShaderValue("SH_PARTICLE", "view_size", view_size);
  ctr.setShaderValue("SH_PARTICLE", "lead", static_cast<float>(lead));
  ctr.setShaderValue("SH_PARTICLE", "glow", glow);

  ctr.gfx.begin_premultiplied_blend();
  ctr.gfx.flush();
  glUseProgram(ctr.getShaderData("SH_PARTICLE").get_program().id);
  glBindVertexArray(vao);
  const int until_wrap = std::min(live_count, capacity - first);
  glDrawArraysInstancedBaseInstance(GL_TRIANGLE_STRIP, 0, 4, until_wrap, first);
  if (until_wrap < live_count) {
    glDrawArraysInstancedBaseInstance(GL_TRIANGLE_STRIP, 0, 4, live_count - until_wrap, 0);
  }
  ctr.gfx.restore_state();
  ctr.gfx.end_blend();
}
