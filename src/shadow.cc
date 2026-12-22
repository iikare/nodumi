#include "shadow.h"

#include "define.h"

void shadowController::init() { update(); }

void shadowController::update() {
  unload();
  buffer = ctr.gfx.load_target(ctr.getWidth(), ctr.getHeight() - ctr.menuHeight);
}

void shadowController::unload() { ctr.gfx.unload_target(buffer); }
