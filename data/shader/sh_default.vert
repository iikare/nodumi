#version 330

layout(location = 0) in vec2 vertex_position;
layout(location = 1) in vec2 vertex_uv;
layout(location = 2) in vec4 vertex_color;

// size of the render target in pixels, y runs down
uniform vec2 view_size;

out vec2 fragTexCoord;
out vec4 fragColor;

void main() {
  fragTexCoord = vertex_uv;
  fragColor = vertex_color;
  gl_Position = vec4(vertex_position * vec2(2.0f, -2.0f) / view_size + vec2(-1.0f, 1.0f), 0.0f, 1.0f);
}
