#version 330

in vec2 fragTexCoord;
in vec4 fragColor;

uniform sampler2D texture0;
// the window without what is drawn here
uniform sampler2D texture1;
// lower left corner and size of the text that is drawn, with no size for lines
uniform vec2 text_corner;
uniform vec2 text_size;
// how far the backing of the text reaches past it
uniform float text_margin;

out vec4 finalColor;

vec3 find_under(vec2 pixel) {
    return texelFetch(texture1, ivec2(pixel), 0).rgb;
}

float find_luma(vec3 color) {
    return dot(color, vec3(0.299f, 0.587f, 0.114f));
}

// average of the light or dark colors under the text, whichever cover more of it
vec3 find_main_color() {
    const int columns = 8;
    const int rows = 4;
    vec4 light = vec4(0.0f);
    vec4 dark = vec4(0.0f);
    for (int x = 0; x < columns; x++) {
      for (int y = 0; y < rows; y++) {
        vec2 place = (vec2(x, y) + 0.5f) / vec2(columns, rows);
        vec3 color = find_under(text_corner + place * text_size);
        if (find_luma(color) < 0.5f) {
          dark += vec4(color, 1.0f);
        }
        else {
          light += vec4(color, 1.0f);
        }
      }
    }
    vec4 more = light.a >= dark.a ? light : dark;
    return more.rgb / more.a;
}

void main() {
    // thin strokes of small text are never fully opaque
    float amount = smoothstep(0.05f, 0.6f, texture(texture0, fragTexCoord).a) * fragColor.a;
    float luma = find_luma(find_under(gl_FragCoord.xy));
    vec3 color = vec3(1.0f - step(0.5f, luma));

    if (text_size.x > 0.0f) {
      vec3 main_color = find_main_color();
      color = vec3(1.0f - step(0.5f, find_luma(main_color)));
      // black is the backing, seen only where the text is hard to tell from what is under it
      if (fragColor.r < 0.5f) {
        vec2 past = max(abs(gl_FragCoord.xy - text_corner - text_size / 2.0f) - text_size / 2.0f, 0.0f);
        amount *= 1.0f - smoothstep(0.0f, text_margin, length(past));
        amount *= 1.0f - smoothstep(0.3f, 0.6f, abs(luma - color.r));
        color = main_color;
      }
    }

    if (amount <= 0.0f) {
      discard;
    }
    finalColor = vec4(color, amount);
}
