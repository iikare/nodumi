#version 330

in vec2 fragTexCoord;
in vec4 fragColor;

uniform sampler2D texture0;
// the window without what is drawn here
uniform sampler2D texture1;
// from a pixel to its place on the cells, as these scroll between pixels
uniform vec2 under_shift;

out vec4 finalColor;

void main() {
    // thin strokes of small text are never fully opaque
    float amount = smoothstep(0.05f, 0.6f, texture(texture0, fragTexCoord).a) * fragColor.a;
    if (amount <= 0.0f) {
      discard;
    }
    // an average, so thin borders don't count
    const int reach = 2;
    const int side = 2 * reach + 1;
    vec2 size = vec2(textureSize(texture1, 0));
    vec3 under = vec3(0.0f);
    for (int y = -reach; y <= reach; y++) {
        for (int x = -reach; x <= reach; x++) {
            under += texture(texture1, (gl_FragCoord.xy + under_shift + vec2(x, y)) / size).rgb;
        }
    }
    float luma = dot(under / float(side * side), vec3(0.299f, 0.587f, 0.114f));
    finalColor = vec4(vec3(1.0f - smoothstep(0.48f, 0.52f, luma)), amount);
}
