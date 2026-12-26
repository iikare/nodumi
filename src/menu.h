#pragma once

#include <SDL3/SDL_scancode.h>

#include <iterator>
#include <string>
#include <vector>

#include "build_target.h"
#include "data.h"
#include "enum.h"
#include "misc.h"

using std::string;
using std::vector;

class menuController;

class menuItem {
 public:
  menuItem();

  string getContent() const;
  int getX() const;
  int getY() const;
  int getWidth() const;
  int getHeight() const;

  void setContent(const string& nContent);
  void setX(int nX);
  void setY(int nY);
  void setWidth(int nWidth);
  void setHeight(int nHeight);

  bool enabled = true;

 private:
  int x;
  int y;
  int width;
  int height;
  string content;
};

class menu {
 public:
  menu(point XY, menuContentType contentType, int menuType, int menuX = 0, int menuY = 0,
       menu* parentMenu = nullptr, int parentPos = -1);

  int getX() const { return x; }
  int getY() const { return y; }
  int getWidth() const { return width; }
  int getHeight() const { return height; }
  int getSize() const { return itemCount; }
  int getItemX(int idx) const;
  int getItemY(int idx) const;
  int getActiveElement() const;
  string getContent(int idx) const;
  rect getSquare() const;
  colorRGB getColor() const;

  bool isContentLabel(const string& label, int idx) const;
  bool isActive() const { return getActiveElement() == MENU_INACTIVE; }

  void setXY(int nX, int nY);
  void setContent(const string& nContent, int idx);
  void setContentLabel(const string& label, int idx);
  void setSquare();
  void setAngle();
  void setColor(const colorRGB& col);
  void setColor(const string& col_hex);

  void swapLabel(const string& str_id1, const string& str_id2, int idx);

  void findActiveElement(point xy);

  void findMenuLocation(int& rcX, int& rcY) const;
  void findColorSelectLocation(int& cpX, int& cpY, int rcX, int rcY) const;

  void update(const vector<string>& itemNames);
  // marks the item in use, or none for -1
  void set_selected(int idx) { selected = idx; }
  // greys out an item and closes the menu it opened, unless on
  void set_enabled(int idx, bool on);
  bool is_enabled(int idx) const;

  void addChildMenu(menu* child);
  void hideChildMenu();
  bool childOpen() const;
  bool parentOpen() const;

  vector<int> findOpenChildMenu() const;

  bool clickCircle(int circleType) const;

  void draw();

  // keys that pick an item, in the order of the keyboard
  static constexpr SDL_Scancode item_keys[] = {
      SDL_SCANCODE_1,    SDL_SCANCODE_2,         SDL_SCANCODE_3,           SDL_SCANCODE_4,
      SDL_SCANCODE_5,    SDL_SCANCODE_6,         SDL_SCANCODE_7,           SDL_SCANCODE_8,
      SDL_SCANCODE_9,    SDL_SCANCODE_0,         SDL_SCANCODE_MINUS,       SDL_SCANCODE_EQUALS,
      SDL_SCANCODE_Q,    SDL_SCANCODE_W,         SDL_SCANCODE_E,           SDL_SCANCODE_R,
      SDL_SCANCODE_T,    SDL_SCANCODE_Y,         SDL_SCANCODE_U,           SDL_SCANCODE_I,
      SDL_SCANCODE_O,    SDL_SCANCODE_P,         SDL_SCANCODE_LEFTBRACKET, SDL_SCANCODE_RIGHTBRACKET,
      SDL_SCANCODE_A,    SDL_SCANCODE_S,         SDL_SCANCODE_D,           SDL_SCANCODE_F,
      SDL_SCANCODE_G,    SDL_SCANCODE_H,         SDL_SCANCODE_J,           SDL_SCANCODE_K,
      SDL_SCANCODE_L,    SDL_SCANCODE_SEMICOLON, SDL_SCANCODE_APOSTROPHE,  SDL_SCANCODE_Z,
      SDL_SCANCODE_X,    SDL_SCANCODE_C,         SDL_SCANCODE_V,           SDL_SCANCODE_B,
      SDL_SCANCODE_N,    SDL_SCANCODE_M,         SDL_SCANCODE_COMMA,       SDL_SCANCODE_PERIOD,
      SDL_SCANCODE_SLASH};
  static constexpr int key_count = std::size(item_keys);
  static constexpr int digit_count = 10;

  bool render;

  int mainSize;
  menu* parent;
  int parentIndex;

  friend class menuController;

 private:
  int x;
  int y;
  int width;
  int height;
  int itemCount;
  int mainX;
  int mainY;
  int activeElement;
  int selected = -1;
  int type;
  int pX = 0;
  int pY = 0;
  double angle = 0;
  vector<menuItem> items;
  vector<menu*> childMenu;

  bool changed = false;
  colorRGB record_col;

  void setRingColor();
  void draw_disabled() const;
  const colorRGB& find_text_color(int idx) const;
  // the key that picks an item
  void draw_key(int idx, const colorRGB& col, unsigned char alpha) const;

  static constexpr unsigned char key_alpha = 110;
  static constexpr float circleRatio = 0.425;
  static constexpr float circleWidth = 0.075;
  static constexpr float squareDim = (circleRatio - circleWidth - 0.05) * COLOR_WIDTH * 1.414;
};
