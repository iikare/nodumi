#version 330

in vec2 fragTexCoord;
in vec4 fragColor;

uniform sampler2D texture0;
// size of a source texel in texture coordinates
uniform vec2 texel;

out vec4 final_color;

void main() {
  vec4 sum = texture(texture0, fragTexCoord) * 4.0f;
  sum += texture(texture0, fragTexCoord + texel * vec2(-1.0f, -1.0f));
  sum += texture(texture0, fragTexCoord + texel * vec2(1.0f, -1.0f));
  sum += texture(texture0, fragTexCoord + texel * vec2(-1.0f, 1.0f));
  sum += texture(texture0, fragTexCoord + texel * vec2(1.0f, 1.0f));
  final_color = sum / 8.0f;
}
