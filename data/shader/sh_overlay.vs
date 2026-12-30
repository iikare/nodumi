#version 330

layout(location = 0) in vec2 vertex_position;
layout(location = 1) in vec2 vertex_uv;

uniform vec2 view_size;
// the pixels behind the line
uniform sampler2D texture1;
// across texture1 along the line
uniform vec2 line_dir;
// ends of the line on texture1
uniform vec2 line_span;

out vec2 fragTexCoord;
// a bit for each part of the line, set where it is dark on a bright background
flat out uint dark_parts;

const int part_count = 32;

// clears runs of set bits shorter than this
uint drop_short_runs(uint parts, int least) {
  uint kept = 0u;
  int start = 0;
  for (int i = 0; i <= part_count; i++) {
    if (i < part_count && (parts >> i & 1u) != 0u) {
      continue;
    }
    if (i - start >= least) {
      for (int j = start; j < i; j++) {
        kept |= 1u << j;
      }
    }
    start = i + 1;
  }
  return kept;
}

void main() {
  float luma[part_count];
  const int samples = 8;
  for (int i = 0; i < part_count; i++) {
    luma[i] = 0.0f;
    for (int j = 0; j < samples; j++) {
      float along = mix(line_span.x, line_span.y, (i + (j + 0.5f) / samples) / part_count);
      luma[i] += dot(textureLod(texture1, along * line_dir, 0.0f).rgb, vec3(0.299f, 0.587f, 0.114f)) / samples;
    }
  }

  const float bright = 0.6f;
  const int reach = 2;
  uint parts = 0u;
  for (int i = 0; i < part_count; i++) {
    float sum = 0.0f;
    for (int j = -reach; j <= reach; j++) {
      sum += luma[clamp(i + j, 0, part_count - 1)];
    }
    if (sum > bright * (2 * reach + 1)) {
      parts |= 1u << i;
    }
  }
  // only a large part of the line changes, along with small gaps in it
  const int least_parts = part_count / 4;
  parts = drop_short_runs(parts, least_parts);
  dark_parts = ~drop_short_runs(~parts, least_parts);

  fragTexCoord = vertex_uv;
  gl_Position = vec4(vertex_position * vec2(2.0f, -2.0f) / view_size + vec2(-1.0f, 1.0f), 0.0f, 1.0f);
}
