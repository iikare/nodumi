#version 330

layout(location = 0) in vec4 position_velocity;
// age, life, size, and seed
layout(location = 1) in vec4 state;
layout(location = 2) in vec4 hot;
layout(location = 3) in vec4 cool;

// size of the render target in pixels, y runs down
uniform vec2 view_size;
// seconds since the last step
uniform float lead;
// 1 adds light, 0 covers what is under
uniform float glow;

// pixels from the center
out vec2 offset;
flat out float radius;
flat out vec4 color;

void main() {
  // room for the glow, in radii
  const float extent = 3.5f;

  float age = state.x + lead;
  float t = age / state.y;
  if (age < 0.0f || t >= 1.0f) {
    gl_Position = vec4(2.0f, 2.0f, 2.0f, 1.0f);
    return;
  }

  float flicker = 0.82f + 0.18f * sin(age * (9.0f + 14.0f * state.w) + state.w * 40.0f);
  // light dies down, solid particles stay opaque and shrink
  float fade = smoothstep(0.0f, 0.05f, t) * mix(1.0f - smoothstep(0.7f, 1.0f, t), (1.0f - t) * flicker, glow);
  color = vec4(mix(hot.rgb, cool.rgb, smoothstep(0.0f, 0.75f, t)), fade);
  radius = state.z * mix(1.9f * (1.0f - 0.7f * t), 1.0f - 0.5f * t, glow);

  vec2 corner = vec2(gl_VertexID >> 1, gl_VertexID & 1) * 2.0f - 1.0f;
  offset = corner * (radius * extent + 1.0f);
  vec2 position = position_velocity.xy + position_velocity.zw * lead + offset;
  gl_Position = vec4(position * vec2(2.0f, -2.0f) / view_size + vec2(-1.0f, 1.0f), 0.0f, 1.0f);
}
