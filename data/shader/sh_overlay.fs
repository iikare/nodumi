#version 330
in vec2 fragTexCoord;
in vec4 fragColor;

uniform sampler2D texture0;
uniform sampler2D texture1;
uniform vec2 u_resolution;
// across texture1 along the line
uniform vec2 line_dir;
uniform vec3 line_color;
uniform int use_line_color;
uniform int hover;

out vec4 finalColor;

vec3 blend(vec3 fg, vec3 bg) {
  return mix(1.0 - 2.0 * (1.0 - bg) * (1.0 - fg), 2.0 * bg * fg, step(bg, vec3(0.5)));
}

float find_luma(vec3 color) {
  return dot(color, vec3(0.299f, 0.587f, 0.114f));
}

// overlay on dark colors, darkened on light ones
vec3 find_line(vec3 fg, float along) {
  vec3 under = texture(texture1, along * line_dir).rgb;

  // average of nearby pixels, so that thin borders and noise don't break up the line
  const int reach = 8;
  float luma = 0.0f;
  for (int i = -reach; i <= reach; i++) {
    luma += find_luma(texture(texture1, (along + i / dot(u_resolution, line_dir)) * line_dir).rgb);
  }
  luma /= 2 * reach + 1;

  // past this, darkening stands out more than overlay
  if (luma > 0.6f) {
    return 0.5f * under;
  }
  const float opacity = 0.75f;
  vec3 line = mix(under, blend(fg, under), opacity);
  // mixed with white where overlay hardly shows
  const float least_white = 0.45f;
  float line_luma = find_luma(line);
  float missing = mix(find_luma(under), 1.0f, least_white) - line_luma;
  return mix(line, vec3(1.0f), clamp(missing / max(1.0f - line_luma, 1e-3f), 0.0f, 1.0f));
}

void main() {
  vec2 st = fragTexCoord;
  st.y = 1.0f - st.y;
  vec4 tex_color_a = texture(texture0, st);
  vec4 tex_color_b = texture(texture1, st.y * line_dir);

  if (use_line_color != 0) {
    finalColor = vec4(find_line(tex_color_a.rgb, st.y), tex_color_b.a);
    if (hover != 0) { // brightened state by default
      finalColor.a = finalColor.a / 2.0f; 
    }
  }
  else {
    // uses overlay blending
    finalColor = vec4(line_color, 1.0f);
    if (hover == 0) {
      finalColor.a = finalColor.a / 2.0f; 
    }
  }

}
