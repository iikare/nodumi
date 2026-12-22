#version 430

// moves every particle by one step, pushed and carried along by its neighbors in the grid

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

layout(std430, binding = 0) buffer particle_buffer {
  particle particles[];
};

// mass, then momentum in x and y, for each cell
layout(std430, binding = 1) readonly buffer grid_buffer {
  int cells[];
};

// range of the ring buffer in use
uniform int first;
uniform int count;
uniform int capacity;

uniform vec2 grid_size;
uniform float cell_size;
uniform float mass_scale;
uniform float momentum_scale;

// seconds
uniform float step_time;
uniform float now;
// pixels per second, y down
uniform vec2 wind;

vec3 read_cell(ivec2 cell) {
  ivec2 size = ivec2(grid_size);
  cell = clamp(cell, ivec2(0), size - 1);
  int index = (cell.y * size.x + cell.x) * 3;
  return vec3(cells[index] / mass_scale, cells[index + 1] / momentum_scale, cells[index + 2] / momentum_scale);
}

// mass and momentum between cell centers
vec3 read_grid(vec2 position) {
  vec2 place = position / cell_size + 0.5f;
  ivec2 corner = ivec2(floor(place));
  vec2 part = place - vec2(corner);
  return mix(mix(read_cell(corner), read_cell(corner + ivec2(1, 0)), part.x),
             mix(read_cell(corner + ivec2(0, 1)), read_cell(corner + ivec2(1, 1)), part.x), part.y);
}

float hash(vec3 p) {
  p = fract(p * vec3(0.1031f, 0.1030f, 0.0973f));
  p += dot(p, p.yzx + 33.33f);
  return fract((p.x + p.y) * p.z);
}

float noise(vec3 p) {
  vec3 cell = floor(p);
  vec3 part = p - cell;
  part = part * part * (3.0f - 2.0f * part);
  vec2 o = vec2(0.0f, 1.0f);
  return mix(mix(mix(hash(cell + o.xxx), hash(cell + o.yxx), part.x),
                 mix(hash(cell + o.xyx), hash(cell + o.yyx), part.x), part.y),
             mix(mix(hash(cell + o.xxy), hash(cell + o.yxy), part.x),
                 mix(hash(cell + o.xyy), hash(cell + o.yyy), part.x), part.y), part.z);
}

// a flow that swirls without gathering particles anywhere
vec2 swirl(vec2 position) {
  const float scale = 1.0f / 55.0f;
  const float offset = 0.1f;
  vec3 p = vec3(position * scale, now * 0.6f);
  float dx = noise(p + vec3(offset, 0.0f, 0.0f)) - noise(p - vec3(offset, 0.0f, 0.0f));
  float dy = noise(p + vec3(0.0f, offset, 0.0f)) - noise(p - vec3(0.0f, offset, 0.0f));
  return vec2(dy, -dx) / (2.0f * offset);
}

void main() {
  const float wind_rate = 2.2f;
  const float swirl_speed = 46.0f;
  const float push = 240.0f;
  const float carry_rate = 5.0f;
  const float max_push = 900.0f;

  if (gl_GlobalInvocationID.x >= uint(count)) {
    return;
  }
  uint index = (uint(first) + gl_GlobalInvocationID.x) % uint(capacity);
  particle p = particles[index];
  p.age += step_time;
  if (p.age < 0.0f || p.age >= p.life) {
    particles[index].age = p.age;
    return;
  }

  vec3 here = read_grid(p.position);
  vec2 reach = vec2(cell_size, 0.0f);
  vec2 slope = vec2(read_grid(p.position + reach.xy).x - read_grid(p.position - reach.xy).x,
                    read_grid(p.position + reach.yx).x - read_grid(p.position - reach.yx).x) * 0.5f;

  // relative to the local mass, so a dense crowd doesn't burst
  vec2 force = -slope / (1.0f + here.x) * push;
  force *= min(1.0f, max_push / max(length(force), 0.001f));
  p.velocity += force * step_time;

  if (here.x > 0.001f) {
    // a lone particle has nothing to be carried by
    float crowd = clamp((here.x - 1.0f) * 0.25f, 0.0f, 1.0f);
    p.velocity += (here.yz / here.x - p.velocity) * (1.0f - exp(-carry_rate * crowd * step_time));
  }

  // lighter embers follow the air more
  vec2 air = wind + swirl(p.position) * swirl_speed;
  p.velocity += (air - p.velocity) * (1.0f - exp(-wind_rate * mix(0.7f, 1.4f, p.seed) * step_time));

  p.position += p.velocity * step_time;
  particles[index] = p;
}
