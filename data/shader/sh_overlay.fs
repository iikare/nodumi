#version 330

const int max_changes = 8;

in vec2 fragTexCoord;
// whether the line is dark where it starts, and where along it that changes
flat in int starts_dark;
flat in float changes[max_changes];

// the pixels behind the line
uniform sampler2D texture1;
uniform vec2 u_resolution;
// across texture1 along the line
uniform vec2 line_dir;
// ends of the line on texture1
uniform vec2 line_span;
uniform vec3 line_color;
uniform int use_line_color;
// whether each cell under the line counts, however small
uniform int by_cell;
uniform int hover;

out vec4 finalColor;

float find_luma(vec3 color) {
  return dot(color, vec3(0.299f, 0.587f, 0.114f));
}

bool is_on_bright_area(float place) {
  bool dark = starts_dark != 0;
  for (int i = 0; i < max_changes; i++) {
    if (place > changes[i]) {
      dark = !dark;
    }
  }
  return dark;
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
  float amount = hover != 0 ? 1.7f : 1.0f;
  if (by_cell != 0 ? is_on_bright_cell(along) : is_on_bright_area(fragTexCoord.y)) {
    finalColor = vec4(0.2f * under, 0.45f * amount);
  }
  else {
    // mixed with white, as overlay hardly shows on dark colors
    const float white_share = 0.65f;
    vec3 overlay = min(2.0f * under, 1.0f);
    finalColor = vec4(mix(overlay, vec3(1.0f), white_share), 0.4f * amount);
  }
}
