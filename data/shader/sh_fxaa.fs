#version 330

in vec2 fragTexCoord;
in vec4 fragColor;

// a layer with premultiplied alpha
uniform sampler2D texture0;
uniform vec2 u_resolution;

out vec4 finalColor;

// least contrast of an edge, and relative to the brightest pixel near it
const float contrast_min = 1.0f / 16.0f;
const float contrast_ratio = 1.0f / 6.0f;
// pixels between the samples along an edge
const int step_count = 10;
const float steps[step_count] = float[](1.0f, 1.0f, 1.0f, 1.0f, 1.5f, 2.0f, 2.0f, 2.0f, 4.0f, 8.0f);

// alpha counts too, for the edges of dark shapes
float find_luma(vec4 color) {
  return 0.5f * (dot(color.rgb, vec3(0.299f, 0.587f, 0.114f)) + color.a);
}

float luma_at(vec2 st) {
  return find_luma(textureLod(texture0, st, 0.0f));
}

void main() {
  vec2 st = fragTexCoord;
  vec2 texel = 1.0f / u_resolution;

  vec4 center = textureLod(texture0, st, 0.0f);
  float luma_c = find_luma(center);
  float luma_n = luma_at(st + texel * vec2(0.0f, 1.0f));
  float luma_s = luma_at(st + texel * vec2(0.0f, -1.0f));
  float luma_e = luma_at(st + texel * vec2(1.0f, 0.0f));
  float luma_w = luma_at(st + texel * vec2(-1.0f, 0.0f));

  float luma_max = max(luma_c, max(max(luma_n, luma_s), max(luma_e, luma_w)));
  float luma_min = min(luma_c, min(min(luma_n, luma_s), min(luma_e, luma_w)));
  float contrast = luma_max - luma_min;
  if (contrast < max(contrast_min, luma_max * contrast_ratio)) {
    finalColor = center;
    return;
  }

  float luma_ne = luma_at(st + texel * vec2(1.0f, 1.0f));
  float luma_nw = luma_at(st + texel * vec2(-1.0f, 1.0f));
  float luma_se = luma_at(st + texel * vec2(1.0f, -1.0f));
  float luma_sw = luma_at(st + texel * vec2(-1.0f, -1.0f));

  float bend_h = abs(luma_nw + luma_sw - 2.0f * luma_w) + 2.0f * abs(luma_n + luma_s - 2.0f * luma_c) +
                 abs(luma_ne + luma_se - 2.0f * luma_e);
  float bend_v = abs(luma_nw + luma_ne - 2.0f * luma_n) + 2.0f * abs(luma_w + luma_e - 2.0f * luma_c) +
                 abs(luma_sw + luma_se - 2.0f * luma_s);
  bool horizontal = bend_h >= bend_v;

  // the steeper side of the pixel has the edge
  float luma_low = horizontal ? luma_s : luma_w;
  float luma_high = horizontal ? luma_n : luma_e;
  float slope_low = abs(luma_low - luma_c);
  float slope_high = abs(luma_high - luma_c);
  bool low = slope_low >= slope_high;
  float slope = 0.25f * max(slope_low, slope_high);
  float luma_edge = 0.5f * ((low ? luma_low : luma_high) + luma_c);
  vec2 across = (horizontal ? vec2(0.0f, texel.y) : vec2(texel.x, 0.0f)) * (low ? -1.0f : 1.0f);
  vec2 along = horizontal ? vec2(texel.x, 0.0f) : vec2(0.0f, texel.y);

  // walk both ways between the two rows of pixels, until the edge ends
  vec2 start = st + 0.5f * across;
  float dist_a = 0.0f;
  float dist_b = 0.0f;
  float end_a = 0.0f;
  float end_b = 0.0f;
  bool done_a = false;
  bool done_b = false;
  for (int i = 0; i < step_count && !(done_a && done_b); i++) {
    if (!done_a) {
      dist_a += steps[i];
      end_a = luma_at(start - along * dist_a) - luma_edge;
      done_a = abs(end_a) >= slope;
    }
    if (!done_b) {
      dist_b += steps[i];
      end_b = luma_at(start + along * dist_b) - luma_edge;
      done_b = abs(end_b) >= slope;
    }
  }

  // only the side of the edge that the nearer end cuts into is shifted
  float end_near = dist_a < dist_b ? end_a : end_b;
  bool cut = (end_near < 0.0f) != (luma_c < luma_edge);
  float shift = cut ? 0.5f - min(dist_a, dist_b) / (dist_a + dist_b) : 0.0f;
  finalColor = textureLod(texture0, st + across * shift, 0.0f);
}
