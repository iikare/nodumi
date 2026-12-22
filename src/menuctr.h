#pragma once

#include <vector>

#include "build_target.h"
#include "log.h"
#include "menu.h"

using std::vector;

class menuController {
 public:
  menuController() {
    mainMenuOffset = 0;
    mouseMenu = false;
    menuSet = {};
  }

  void registerMenu(menu& newMenu);
  void render();
  void hide();


  bool mouseOnMenu();
  // whether the pointer is on a menu title or item
  bool on_item() const;

  void updateMouse();
  void updateRenderStatus();

  int getOffset() { return mainMenuOffset; }

 private:
  int mainMenuOffset;
  bool mouseMenu;
  vector<menu*> menuSet;
};
