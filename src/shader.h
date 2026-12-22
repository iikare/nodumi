#pragma once

#include <algorithm>
#include <map>
#include <string>
#include <type_traits>
#include <vector>

#include "asset.h"
#include "build_target.h"
#include "color.h"
#include "gfx.h"
#include "uniform.h"

using std::is_same;
using std::map;
using std::string;
using std::to_string;
using std::vector;

class shaderData {
 public:
  // default_vs is used by assets with only a fragment shader
  shaderData(const asset& item, const char* default_vs);

  const shader_program& get_program() const { return program; }

  void setShaderTexture(const string& uf, const texture& tex);

  template <class T>
  void setShaderValue(const string& uf, const T& val) {
    set_values(uf, &val, 1);
  }
  // sends the first num values, or all of them
  template <class T>
  void setShaderValue(const string& uf, const vector<T>& val, int num = -1) {
    const int size = val.size();
    set_values(uf, val.data(), num < 0 ? size : std::min(num, size));
  }

  void unloadData();

 private:
  struct uniform_slot {
    uniformType type;
    int location;
  };

  template <class T>
  void set_values(const string& uf, const T* values, int count) {
    if constexpr (is_same<T, colorRGB>::value) {
      vector<vec3> scaled(count);
      for (int i = 0; i < count; i++) {
        scaled[i] = {static_cast<float>(values[i].r / 255.0f), static_cast<float>(values[i].g / 255.0f),
                     static_cast<float>(values[i].b / 255.0f)};
      }
      set_values(uf, scaled.data(), count);
    }
    else {
      constexpr uniformType type = is_same<T, int>::value     ? SHADER_UNIFORM_INT
                                   : is_same<T, float>::value ? SHADER_UNIFORM_FLOAT
                                   : is_same<T, vec2>::value  ? SHADER_UNIFORM_VEC2
                                   : is_same<T, vec3>::value  ? SHADER_UNIFORM_VEC3
                                                              : SHADER_UNIFORM_NONE;
      static_assert(type != SHADER_UNIFORM_NONE, "invalid type passed to uniform");
      upload(uf, type, values, count);
    }
  }
  void upload(const string& uf, uniformType type, const void* values, int count);

  string name;
  shader_program program;

  map<string, uniform_slot> uniforms;
  // place of each sampler in the program's list
  map<string, int> sampler_index;
};
