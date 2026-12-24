#version 330

in vec2 fragTexCoord;
in vec4 fragColor;

uniform sampler2D texture0;
// the window without what is drawn here
uniform sampler2D texture1;

out vec4 finalColor;

void main() {
    // thin strokes of small text are never fully opaque
    float amount = smoothstep(0.05f, 0.6f, texture(texture0, fragTexCoord).a) * fragColor.a;
    if (amount <= 0.0f) {
      discard;
    }
    vec3 under = texelFetch(texture1, ivec2(gl_FragCoord.xy), 0).rgb;
    float luma = dot(under, vec3(0.299f, 0.587f, 0.114f));
    finalColor = vec4(vec3(1.0f - step(0.5f, luma)), amount);
}
