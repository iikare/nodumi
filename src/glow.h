#pragma once

#include "gfx_types.h"

// light around sounding notes, blurred over several sizes
class glowController {
 public:
  // sets the size to that of the window
  void update();
  void unload();

  // draws the light collected since the last frame, where glow is 1 to add it and 0 to cover what is under
  void render(double glow);

 private:
  // the first is the size of the window, each one after is half as large
  static constexpr int level_count = 6;
  render_target levels[level_count];
};
