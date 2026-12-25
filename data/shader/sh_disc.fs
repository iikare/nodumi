#version 330

in vec2 fragTexCoord;
in vec4 fragColor;

// pixels from the edge inwards, or 0 to fill the disc
uniform float outline;

out vec4 finalColor;

void main() {
    // texture coordinates are 0 at the dot's center and 1 on its edge, so one pixel is their step across it
    // x of a turned dot goes along y of the window
    float pixel = max(abs(dFdx(fragTexCoord.x)), abs(dFdy(fragTexCoord.x)));
    float inside = (1.0f - length(fragTexCoord)) / pixel;
    float cover = clamp(inside + 0.5f, 0.0f, 1.0f);
    if (outline > 0.0f) {
      cover *= clamp(outline - inside + 0.5f, 0.0f, 1.0f);
    }
    if (cover <= 0.0f) {
      discard;
    }
    finalColor = vec4(fragColor.rgb, fragColor.a * cover);
}
