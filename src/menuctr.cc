#include "menuctr.h"

#include <algorithm>

#include "build_target.h"
#include "enum.h"
#include "misc.h"
#include "wrap.h"

void menuController::registerMenu(menu& newMenu) {
  if (newMenu.type == TYPE_MAIN) {
    mainMenuOffset += newMenu.mainSize;
  }
  newMenu.render = false;
  menuSet.push_back(&newMenu);
}

void menuController::render() {
  for (unsigned int i = 0; i < menuSet.size(); i++) {
    menuSet[i]->draw();
  }
}

void menuController::hide() {
  for (unsigned int i = 0; i < menuSet.size(); i++) {
    menuSet[i]->render = false;
  }
}

menu* menuController::find_open() const {
  for (menu* m : menuSet) {
    if (m->render && any_of(m->type, TYPE_MAIN, TYPE_SUB) && !m->childOpen()) {
      return m;
    }
  }
  return nullptr;
}

bool menuController::takes_keys() const {
  // a held key repeats as text after its pick closed the menu
  if (pick_key != SDL_SCANCODE_UNKNOWN) {
    return true;
  }
  return find_open() != nullptr && !ctr.dialog.get_status(DIALOG::PREFERENCES);
}

bool menuController::process_keys() {
  if (!isKeyDown(pick_key)) {
    pick_key = SDL_SCANCODE_UNKNOWN;
  }
  const SDL_Keymod mods = SDL_GetModState();
  const bool alt = (mods & SDL_KMOD_ALT) != 0;
  alt_picked = alt_picked && alt;

  int number = 0;
  int key = SDL_SCANCODE_UNKNOWN;
  for (int i = 0; i < menu::key_count; ++i) {
    const bool on_keypad = i < menu::digit_count && isKeyPressed(SDL_SCANCODE_KP_1 + i);
    if (on_keypad || isKeyPressed(menu::item_keys[i])) {
      number = i + 1;
      key = on_keypad ? SDL_SCANCODE_KP_1 + i : menu::item_keys[i];
    }
  }
  if (number == 0 || (mods & (SDL_KMOD_CTRL | SDL_KMOD_SHIFT | SDL_KMOD_GUI | SDL_KMOD_MODE)) != 0) {
    return false;
  }

  menu* target = nullptr;
  int item = 0;
  // with alt still held after opening a menu, further keys pick from it
  if (alt && !(alt_picked && find_open())) {
    for (menu* m : menuSet) {
      number -= m->type == TYPE_MAIN ? 1 : 0;
      if (number == 0) {
        target = m;
        break;
      }
    }
  }
  else if (alt || takes_keys()) {
    target = find_open();
    // the first item of a main menu is its title
    item = target && target->type == TYPE_MAIN ? number : number - 1;
  }
  if (!target || item >= target->getSize() || !target->is_enabled(item)) {
    return false;
  }
  pick_menu = target;
  pick_item = item;
  pick_key = key;
  alt_picked = alt;
  return true;
}

bool menuController::apply_pick() {
  if (!pick_menu) {
    return false;
  }
  for (menu* m : menuSet) {
    m->activeElement = m == pick_menu ? pick_item : MENU_INACTIVE;
  }
  return true;
}

void menuController::finish_pick() {
  const bool title = pick_menu->type == TYPE_MAIN && pick_item == 0;
  if (!title && !pick_menu->childOpen()) {
    hide();
  }
  pick_menu = nullptr;
}

void menuController::updateMouse() {
  for (unsigned int i = 0; i < menuSet.size(); i++) {
    if (menuSet[i]->render) {
      if (pointInBox(getMousePosition(), (rect){menuSet[i]->x, menuSet[i]->y, menuSet[i]->width, menuSet[i]->height})) {
        mouseMenu = true;
        return;
      }
    }
  }
  mouseMenu = false;
}

bool menuController::mouseOnMenu() { return mouseMenu; }

bool menuController::on_item() const {
  return std::any_of(menuSet.begin(), menuSet.end(), [](const menu* m) {
    // a closed menu only has its title in the menu bar
    const int item = m->getActiveElement();
    return m->render ? item > -1 && m->is_enabled(item) : m->type == TYPE_MAIN && item == 0;
  });
}

bool menuController::on_disabled() const {
  return std::ranges::any_of(
      menuSet, [](const menu* m) { return m->render && !m->is_enabled(m->getActiveElement()); });
}

void menuController::updateRenderStatus() {
  for (const auto& i : menuSet) {
    if (i->parent) {
      if (!i->parent->render) {
        i->render = false;
      }
    }
  }
}

