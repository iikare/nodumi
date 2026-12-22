#pragma once

#include <SDL3/SDL.h>

#include <deque>
#include <map>
#include <random>
#include <vector>

#include "color.h"

using std::vector;

// area that a sounding note emits from, in pixels
struct particle_source {
  double x = 0;
  double y = 0;
  double w = 0;
  double h = 0;
  colorRGB col;
  colorRGB col_inv;
};

// embers simulated in compute shaders, where they push and carry each other
class particleController {
 public:
  // needs the shaders to be loaded
  void init();
  void unload();

  // for every sounding note, each frame
  void add_emitter(int index, const particle_source& source);
  // scroll is the speed of the notes in pixels per second, 0 when they are still
  // on_light is for a display that is light whatever the background color
  void update(bool emitting, double scroll, bool on_light);
  void render();
  // same input after a clear gives the same particles
  void clear();

  bool has_particles() const { return live_count > 0; }

 private:
  // layout matches the shaders
  struct particle {
    vec2 position;
    vec2 velocity;
    float age;
    float life;
    float size;
    float seed;
    rgba hot;
    rgba cool;
  };
  struct emitter {
    particle_source source;
    // share of the next particle that is due
    double due = 0;
    bool sounding = false;
  };
  struct batch {
    Sint64 end_step;
    int count;
  };

  float get_random(float low, float high);
  // velocity of the note, from 0 to 1
  double get_strength(int index) const;
  void spawn(int index, const particle_source& source, int count, double speed, double spread_time);
  void upload();
  void run_step(double scroll);
  void retire();
  void resize_grid();

  static constexpr int capacity = 16384;

  bool ready = false;
  unsigned int vao = 0;
  unsigned int particle_buffer = 0;
  unsigned int grid_buffer = 0;
  int grid_width = 0;
  int grid_height = 0;

  std::map<int, emitter> emitters;
  vector<particle> spawned;

  // particles are kept in a ring, oldest first
  std::deque<batch> batches;
  int first = 0;
  int live_count = 0;

  Sint64 step_count = 0;
  // seconds that didn't fill a step
  double lead = 0;
  // 1 adds light, 0 covers what is under
  float glow = 1;

  std::minstd_rand random;
};
