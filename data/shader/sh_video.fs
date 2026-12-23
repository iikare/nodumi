#version 330

in vec2 fragTexCoord;
in vec4 fragColor;

uniform sampler2D texture0;
// of the video, in pixels
uniform vec2 size;
// row of the texture above the frame
uniform float top;

out vec4 final_color;

vec3 find_color(int column, int row) {
  return texelFetch(texture0, ivec2(clamp(column, 0, int(size.x) - 1), int(top) - 1 - row), 0).rgb;
}

// chroma is sampled at every other pixel, between two rows
vec3 find_mean(ivec2 pos) {
  vec3 sum = vec3(0.0f);
  for (int row = pos.y; row < pos.y + 2; row++) {
    sum += find_color(pos.x - 1, row) + 2.0f * find_color(pos.x, row) + find_color(pos.x + 1, row);
  }
  return sum / 8.0f;
}

// nv12 with the colors of bt.709: rows of luma from the top, then of chroma
void main() {
  const vec3 weights = vec3(0.2126f, 0.7152f, 0.0722f);
  ivec2 pos = ivec2(gl_FragCoord.xy);
  int chroma_row = pos.y - int(size.y);

  float value = 0.0f;
  if (chroma_row < 0) {
    value = 16.0f + 219.0f * dot(find_color(pos.x, pos.y), weights);
  }
  else {
    int side = pos.x % 2;
    vec3 color = find_mean(ivec2(pos.x - side, 2 * chroma_row));
    float luma = dot(color, weights);
    float chroma = side == 0 ? (color.b - luma) / 1.8556f : (color.r - luma) / 1.5748f;
    value = 128.0f + 224.0f * chroma;
  }
  final_color = vec4(value / 255.0f, 0.0f, 0.0f, 1.0f);
}
