#include "gl.h"

#include <SDL3/SDL.h>

#include "log.h"

#define GL_DEFINE(type, name) type name = nullptr;
GL_FUNCS(GL_DEFINE)
GL_COMPUTE_FUNCS(GL_DEFINE)
#undef GL_DEFINE

namespace {

bool has_compute = false;

}  // namespace

bool gl_load() {
  bool loaded = true;

#define GL_LOAD(type, name)                                    \
  name = reinterpret_cast<type>(SDL_GL_GetProcAddress(#name)); \
  if (name == nullptr) {                                       \
    logW(LL_CRIT, "missing gl function:", #name);              \
    loaded = false;                                            \
  }
  GL_FUNCS(GL_LOAD)
  if (!loaded) {
    return false;
  }

  int major = 0;
  int minor = 0;
  glGetIntegerv(GL_MAJOR_VERSION, &major);
  glGetIntegerv(GL_MINOR_VERSION, &minor);
  has_compute = major > 4 || (major == 4 && minor >= 3);
  if (has_compute) {
    GL_COMPUTE_FUNCS(GL_LOAD)
  }
#undef GL_LOAD

  return loaded;
}

bool gl_has_compute() { return has_compute; }
