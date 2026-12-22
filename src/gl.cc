#include "gl.h"

#include <SDL3/SDL.h>

#include "log.h"

#define GL_DEFINE(type, name) type name = nullptr;
GL_FUNCS(GL_DEFINE)
#undef GL_DEFINE

bool gl_load() {
  bool loaded = true;

#define GL_LOAD(type, name)                                    \
  name = reinterpret_cast<type>(SDL_GL_GetProcAddress(#name)); \
  if (name == nullptr) {                                       \
    logW(LL_CRIT, "missing gl function:", #name);              \
    loaded = false;                                            \
  }
  GL_FUNCS(GL_LOAD)
#undef GL_LOAD

  return loaded;
}
