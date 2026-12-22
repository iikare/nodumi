#version 330

in vec2 fragTexCoord;
in vec4 fragColor;

// light with premultiplied color, which can go past 1
uniform sampler2D texture0;
uniform float strength;
// 1 adds light, 0 covers what is under
uniform float glow;

out vec4 final_color;

void main() {
  vec4 light = texture(texture0, fragTexCoord) * strength;
  float cover = min(light.a, 1.0f);
  vec3 covered = light.rgb * (cover / max(light.a, 1.0e-4f));
  vec3 color = mix(covered, light.rgb, glow);

  // breaks up the bands of faint light
  float noise = fract(52.9829189f * fract(dot(gl_FragCoord.xy, vec2(0.06711056f, 0.00583715f))));
  color += (noise - 0.5f) / 255.0f * smoothstep(0.0f, 0.02f, cover);

  // premultiplied
  final_color = vec4(max(color, 0.0f), cover * (1.0f - glow));
}
