#version 430

// adds the mass and momentum of every particle to the grid cells around it

layout(local_size_x = 64) in;

struct particle {
  vec2 position;
  vec2 velocity;
  float age;
  float life;
  float size;
  float seed;
  uint hot;
  uint cool;
};

layout(std430, binding = 0) readonly buffer particle_buffer {
  particle particles[];
};

// mass, then momentum in x and y, for each cell
layout(std430, binding = 1) buffer grid_buffer {
  int cells[];
};

// range of the ring buffer in use
uniform int first;
uniform int count;
uniform int capacity;

uniform vec2 grid_size;
uniform float cell_size;
// atomics only add integers
uniform float mass_scale;
uniform float momentum_scale;

void main() {
  if (gl_GlobalInvocationID.x >= uint(count)) {
    return;
  }
  particle p = particles[(uint(first) + gl_GlobalInvocationID.x) % uint(capacity)];
  if (p.age < 0.0f || p.age >= p.life) {
    return;
  }

  ivec2 size = ivec2(grid_size);
  // the grid starts one cell before the edge of the screen
  vec2 place = p.position / cell_size + 0.5f;
  ivec2 corner = ivec2(floor(place));
  vec2 part = place - vec2(corner);

  for (int i = 0; i < 4; i++) {
    ivec2 side = ivec2(i & 1, i >> 1);
    ivec2 cell = corner + side;
    if (any(lessThan(cell, ivec2(0))) || any(greaterThanEqual(cell, size))) {
      continue;
    }
    vec2 share = mix(1.0f - part, part, vec2(side));
    float mass = share.x * share.y;
    int index = (cell.y * size.x + cell.x) * 3;
    atomicAdd(cells[index], int(round(mass * mass_scale)));
    atomicAdd(cells[index + 1], int(round(mass * p.velocity.x * momentum_scale)));
    atomicAdd(cells[index + 2], int(round(mass * p.velocity.y * momentum_scale)));
  }
}
