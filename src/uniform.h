#pragma once

#include <string>

using std::string;

// named after the glsl types, as the shader generator writes them
enum uniformType {
  SHADER_UNIFORM_INT,
  SHADER_UNIFORM_FLOAT,
  SHADER_UNIFORM_VEC2,
  SHADER_UNIFORM_VEC3,
  SHADER_UNIFORM_SAMPLER2D,
  SHADER_UNIFORM_NONE
};

struct uniform {
  uniform(const char* name, uniformType type) {
    this->type = type;
    this->name = name;
  }

  uniformType type;
  string name;
};
