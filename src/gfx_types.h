#pragma once

struct vec2 {
  float x = 0;
  float y = 0;
};

struct vec3 {
  float x = 0;
  float y = 0;
  float z = 0;
};

struct rgba {
  unsigned char r = 0;
  unsigned char g = 0;
  unsigned char b = 0;
  unsigned char a = 255;
};

struct texture {
  unsigned int id = 0;
  int width = 0;
  int height = 0;
};

struct render_target {
  unsigned int id = 0;
  texture tex;

  // drawn into instead while smooth is set, 0 without multisampling
  unsigned int sample_id = 0;
  unsigned int sample_buffer = 0;
  bool smooth = false;
};
