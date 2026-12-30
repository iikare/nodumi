#version 330

in vec2 fragTexCoord;
flat in uint dark_parts;

// the pixels behind the line
uniform sampler2D texture1;
uniform vec2 u_resolution;
// across texture1 along the line
uniform vec2 line_dir;
// ends of the line on texture1
uniform vec2 line_span;
// width of the drawn area, and how far the line fades to its sides, in pixels
uniform float area_width;
uniform float softness;
uniform vec3 line_color;
uniform int use_line_color;
// whether each cell under the line counts, however small
uniform int by_cell;
uniform int hover;

out vec4 finalColor;

const int part_count = 32;

float find_luma(vec3 color) {
  return dot(color, vec3(0.299f, 0.587f, 0.114f));
}

bool is_dark_part(int part) {
  return (dark_parts >> clamp(part, 0, part_count - 1) & 1u) != 0u;
}

bool is_on_bright_cell(float along) {
  // average of nearby pixels, so that thin borders and noise don't break up the line
  const int reach = 8;
  float luma = 0.0f;
  for (int i = -reach; i <= reach; i++) {
    luma += find_luma(texture(texture1, (along + i / dot(u_resolution, line_dir)) * line_dir).rgb);
  }
  return luma > 0.6f * (2 * reach + 1);
}

void main() {
  if (use_line_color == 0) {
    finalColor = vec4(line_color, hover != 0 ? 1.0f : 0.5f);
    return;
  }

  float along = mix(line_span.x, line_span.y, fragTexCoord.y);
  vec3 under = texture(texture1, along * line_dir).rgb;
  float side = (fragTexCoord.x - 0.5f) * area_width / softness;
  float amount = exp(-0.5f * side * side) * (hover != 0 ? 1.7f : 1.0f);

  bool dark = false;
  if (by_cell != 0) {
    dark = is_on_bright_cell(along);
  }
  else {
    float place = fragTexCoord.y * part_count;
    int part = int(place);
    dark = is_dark_part(part);
    // fades out and in again where it changes
    const float fade = 0.5f;
    if (is_dark_part(part - 1) != dark) {
      amount *= smoothstep(0.0f, fade, fract(place));
    }
    if (is_dark_part(part + 1) != dark) {
      amount *= smoothstep(0.0f, fade, 1.0f - fract(place));
    }
  }

  if (dark) {
    finalColor = vec4(0.2f * under, 0.45f * amount);
  }
  else {
    // mixed with white, as overlay hardly shows on dark colors
    const float white_share = 0.65f;
    vec3 overlay = min(2.0f * under, 1.0f);
    finalColor = vec4(mix(overlay, vec3(1.0f), white_share), 0.4f * amount);
  }
}
