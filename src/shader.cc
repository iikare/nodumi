#include "shader.h"

#include "enum.h"
#include "gl.h"
#include "log.h"

namespace {

unsigned int compile_stage(const string& name, unsigned int stage, const char* source) {
  const unsigned int id = glCreateShader(stage);
  glShaderSource(id, 1, &source, nullptr);
  glCompileShader(id);

  int compiled = GL_FALSE;
  glGetShaderiv(id, GL_COMPILE_STATUS, &compiled);
  if (compiled == GL_TRUE) {
    return id;
  }
  int length = 0;
  glGetShaderiv(id, GL_INFO_LOG_LENGTH, &length);
  string message(length, '\0');
  glGetShaderInfoLog(id, length, nullptr, message.data());
  logW(LL_WARN, name, stage == GL_VERTEX_SHADER ? "vertex" : "fragment",
       "shader failed to compile:", message);
  glDeleteShader(id);
  return 0;
}

unsigned int link_program(const string& name, unsigned int vs, unsigned int fs) {
  const unsigned int id = glCreateProgram();
  glAttachShader(id, vs);
  glAttachShader(id, fs);
  glLinkProgram(id);

  int linked = GL_FALSE;
  glGetProgramiv(id, GL_LINK_STATUS, &linked);
  if (linked == GL_TRUE) {
    return id;
  }
  int length = 0;
  glGetProgramiv(id, GL_INFO_LOG_LENGTH, &length);
  string message(length, '\0');
  glGetProgramInfoLog(id, length, nullptr, message.data());
  logW(LL_WARN, name, "shader failed to link:", message);
  glDeleteProgram(id);
  return 0;
}

}  // namespace

shaderData::shaderData(const asset& item, const char* default_vs) : name(item.assetName) {
  if (item.assetType != ASSET::SHADER) {
    logW(LL_WARN, "attempt to load non-shader of type:", item.assetType);
    return;
  }

  const char* own_vs = reinterpret_cast<const char*>(item.dataVS);
  const char* own_fs = reinterpret_cast<const char*>(item.dataFS);
  const unsigned int vs = compile_stage(name, GL_VERTEX_SHADER, own_vs[0] != '\0' ? own_vs : default_vs);
  const unsigned int fs = compile_stage(name, GL_FRAGMENT_SHADER, own_fs);
  if (vs != 0 && fs != 0) {
    program.id = link_program(name, vs, fs);
  }
  glDeleteShader(vs);
  glDeleteShader(fs);

  // values set on a shader that failed to compile are ignored
  const auto find_location = [&](const char* uf) {
    return program.id != 0 ? glGetUniformLocation(program.id, uf) : -1;
  };
  glUseProgram(program.id);
  program.view_size = find_location("view_size");
  if (program.id != 0) {
    glUniform1i(find_location("texture0"), 0);
  }
  for (const auto& i : item.shaderUniforms) {
    const int location = find_location(i.name.c_str());
    uniforms.insert({i.name, {i.type, location}});
    if (i.type == SHADER_UNIFORM_SAMPLER2D) {
      sampler_index.insert({i.name, program.samplers.size()});
      program.samplers.push_back(0);
      if (program.id != 0) {
        glUniform1i(location, program.samplers.size());
      }
    }
  }
}

void shaderData::unloadData() {
  glDeleteProgram(program.id);
  program = {};
}

void shaderData::setShaderTexture(const string& uf, const texture& tex) {
  const auto it = sampler_index.find(uf);
  if (it == sampler_index.end()) {
    logW(LL_WARN, name, "- attempt to modify non-existent sampler:", uf);
    return;
  }
  program.samplers[it->second] = tex.id;
}

void shaderData::upload(const string& uf, uniformType type, const void* values, int count) {
  const auto it = uniforms.find(uf);
  if (it == uniforms.end()) {
    logW(LL_WARN, name, "- attempt to modify non-existent uniform:", uf);
    return;
  }
  if (type != it->second.type) {
    logW(LL_WARN, name, "- expecting uniform of type", to_string(it->second.type) + ",", "not",
         to_string(type));
    return;
  }
  if (program.id == 0 || count <= 0) {
    return;
  }

  glUseProgram(program.id);
  const int location = it->second.location;
  switch (type) {
    case SHADER_UNIFORM_INT:
      glUniform1iv(location, count, static_cast<const int*>(values));
      break;
    case SHADER_UNIFORM_FLOAT:
      glUniform1fv(location, count, static_cast<const float*>(values));
      break;
    case SHADER_UNIFORM_VEC2:
      glUniform2fv(location, count, static_cast<const float*>(values));
      break;
    case SHADER_UNIFORM_VEC3:
      glUniform3fv(location, count, static_cast<const float*>(values));
      break;
    default:
      break;
  }
}
