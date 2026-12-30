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

const int max_changes = 8;

out vec2 fragTexCoord;
// whether the line is dark where it starts, and where along it that changes
flat out int starts_dark;
flat out float changes[max_changes];

// how well a line stands out up to some pixel, with the changes on the way
struct path {
  float score;
  int count;
  float changes[max_changes];
};

void add_change(inout path to, path from, float place, float cost) {
  to = from;
  to.score -= cost;
  to.changes[to.count] = place;
  to.count++;
}

void main() {
  // from here on, a dark line stands out more
  const float bright = 0.6f;
  // a change has to pay off, so only large areas get one
  const float cost = 0.1f;

  path light;
  light.score = 0.0f;
  light.count = 0;
  for (int i = 0; i < max_changes; i++) {
    light.changes[i] = 2.0f;
  }
  path dark = light;
  bool light_starts_dark = false;
  bool dark_starts_dark = true;

  int pixels = int(abs(line_span.y - line_span.x) * dot(vec2(textureSize(texture1, 0)), line_dir) + 0.5f);
  for (int i = 0; i < pixels; i++) {
    float place = (i + 0.5f) / pixels;
    vec3 under = textureLod(texture1, mix(line_span.x, line_span.y, place) * line_dir, 0.0f).rgb;
    float gain = (dot(under, vec3(0.299f, 0.587f, 0.114f)) - bright) / pixels;
    if (dark.score - cost > light.score && dark.count < max_changes) {
      add_change(light, dark, float(i) / pixels, cost);
      light_starts_dark = dark_starts_dark;
    }
    else if (light.score - cost > dark.score && light.count < max_changes) {
      add_change(dark, light, float(i) / pixels, cost);
      dark_starts_dark = light_starts_dark;
    }
    light.score -= gain;
    dark.score += gain;
  }
  bool ends_dark = dark.score > light.score;
  starts_dark = int(ends_dark ? dark_starts_dark : light_starts_dark);
  changes = ends_dark ? dark.changes : light.changes;

  fragTexCoord = vertex_uv;
  gl_Position = vec4(vertex_position * vec2(2.0f, -2.0f) / view_size + vec2(-1.0f, 1.0f), 0.0f, 1.0f);
}
