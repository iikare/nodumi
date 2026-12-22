#version 330

in vec2 offset;
flat in float radius;
flat in vec4 color;

// 1 adds light, 0 covers what is under
uniform float glow;

out vec4 final_color;

void main() {
  float dist = length(offset);
  float core = clamp(radius - dist + 0.5f, 0.0f, 1.0f);
  float halo = 0.2f * glow * exp(-dist * dist / (radius * radius * 2.0f));
  float cover = color.a * max(core, halo);
  // premultiplied
  final_color = vec4(color.rgb * cover, cover * (1.0f - glow));
}
