#include "glow.h"

#include <algorithm>
#include <string>

#include "define.h"
#include "wrap.h"

using std::string;

namespace {

void draw_pass(const string& shader, render_target& source, render_target& dest, bool add) {
  const vec2 texel = {1.0f / source.tex.width, 1.0f / source.tex.height};
  ctr.setShaderValue(shader, "texel", texel);

  ctr.pushTextureMode("FB_GLOW", &dest);
  if (add) {
    ctr.gfx.begin_add_blend();
  }
  else {
    ctr.gfx.begin_replace_blend();
  }
  ctr.beginShaderMode(shader);
  draw_target(source, {0, 0}, dest.tex.width, dest.tex.height);
  ctr.endShaderMode();
  ctr.gfx.end_blend();
  ctr.popTextureMode();
}

}  // namespace

void glowController::update() {
  unload();
  for (int i = 0; i < level_count; i++) {
    levels[i] = ctr.gfx.load_light_target(std::max(1, ctr.getWidth() >> i), std::max(1, ctr.getHeight() >> i));
  }
}

void glowController::unload() {
  for (auto& level : levels) {
    ctr.gfx.unload_target(level);
  }
}

void glowController::render(double glow) {
  if (!ctr.gfx.has_light()) {
    return;
  }

  ctr.pushTextureMode("FB_LIGHT", &levels[0]);
  clearBackground();
  ctr.gfx.draw_light();
  ctr.popTextureMode();

  for (int i = 1; i < level_count; i++) {
    draw_pass("SH_GLOW_DOWN", levels[i - 1], levels[i], false);
  }
  for (int i = level_count - 1; i > 1; i--) {
    draw_pass("SH_GLOW_UP", levels[i], levels[i - 1], true);
  }

  constexpr float strength = 1.0f;
  ctr.setShaderValue("SH_GLOW", "strength", strength);
  ctr.setShaderValue("SH_GLOW", "glow", static_cast<float>(glow));
  ctr.gfx.begin_premultiplied_blend();
  ctr.beginShaderMode("SH_GLOW");
  draw_target(levels[1], {0, 0}, ctr.getWidth(), ctr.getHeight());
  ctr.endShaderMode();
  ctr.gfx.end_blend();
}
