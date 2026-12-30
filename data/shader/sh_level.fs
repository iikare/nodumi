#version 330

in vec2 fragTexCoord;
in vec4 fragColor;

uniform sampler2D texture0;
uniform float thr_bw;
uniform float thr_r;
uniform float thr_g;
uniform float thr_b;
// black, then white
uniform vec2 levels_in;
uniform vec2 levels_out;
uniform float gamma;
uniform int use_levels;
uniform int use_bw;
uniform int use_rgb;

out vec4 finalColor;

void main() {
  vec2 st = fragTexCoord;
  vec4 texColor = texture(texture0, st);

  if (use_levels != 0) {
    const float least_range = 1.0f / 255.0f;
    vec3 ratio = clamp((texColor.rgb - levels_in.x) / max(levels_in.y - levels_in.x, least_range), 0.0f, 1.0f);
    texColor.rgb = mix(vec3(levels_out.x), vec3(levels_out.y), pow(ratio, vec3(1.0f / gamma)));
  }
  if (use_bw != 0) {
    texColor = texColor * vec4(vec3(thr_bw), 1.0f);
  }
  if (use_rgb != 0) {
    texColor = texColor * vec4(thr_r, thr_g, thr_b, 1.0f);
  }

  finalColor = texColor;
}
