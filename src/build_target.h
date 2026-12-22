#pragma once

#if defined(TARGET_REL)
  #define NO_DEBUG
#endif

#if defined(TARGET_WIN)
  #define _USE_MATH_DEFINES
#endif

#include "gfx_types.h"
