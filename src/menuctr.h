#pragma once

#include <vector>

#include "build_target.h"
#include "log.h"
#include "menu.h"
#include "window.h"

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

  // keys pick an item of the open menu, and with alt numbers open a menu first
  bool process_keys();
  // whether typed characters belong to a menu
  bool takes_keys() const;
  // makes a picked item the active one of all menus, as if clicked
  bool apply_pick();
  // closes the menus unless the picked item opened one
  void finish_pick();

  bool mouseOnMenu();
  // whether the pointer is on a menu title or item
  bool on_item() const;
  // whether it is on a greyed out one
  bool on_disabled() const;

  void updateMouse();
  void updateRenderStatus();

  int getOffset() { return mainMenuOffset; }

 private:
  // innermost open menu of the menu bar
  menu* find_open() const;

  int mainMenuOffset;
  bool mouseMenu;
  vector<menu*> menuSet;

  menu* pick_menu = nullptr;
  int pick_item = 0;
  int pick_key = SDL_SCANCODE_UNKNOWN;  // until let go
  bool alt_picked = false;              // since alt was pressed
};
