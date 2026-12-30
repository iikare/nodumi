#include "menu.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

#include "box.h"
#include "data.h"
#include "define.h"
#include "draw.h"
#include "enum.h"
#include "menuctr.h"
#include "misc.h"
#include "wrap.h"

using std::max;
using std::min;
using std::string;

namespace {
// fully bright color of a hue in degrees, in the whole steps a pixel has
colorRGB hue_color(float hue, float saturation) {
  const auto channel = [&](float offset) {
    const float k = std::fmod(offset + hue / 60.0f, 6.0f);
    return std::floor((1 - saturation * std::clamp(std::min(k, 4 - k), 0.0f, 1.0f)) * 255.0f);
  };
  return colorRGB(channel(5), channel(3), channel(1));
}

// longest start of a label that leaves room for the key of its item
string fit_label(string label) {
  constexpr int margin = 4;
  while (!label.empty() && measureTextEx(label).x > ITEM_WIDTH - ITEM_HEIGHT - margin) {
    size_t last = label.size() - 1;
    while (last > 0 && (label[last] & 0xC0) == 0x80) {
      --last;  // to the start of a UTF-8 character
    }
    label.resize(last);
  }
  return label;
}

}  // namespace

menuItem::menuItem() : x(0), y(0), width(0), height(0), content("") {}

string menuItem::getContent() const { return content; }

int menuItem::getX() const { return x; }

int menuItem::getY() const { return y; }

int menuItem::getWidth() const { return width; }

int menuItem::getHeight() const { return height; }

void menuItem::setContent(const string& nContent) { content = nContent; }

void menuItem::setX(int nX) { x = nX; }

void menuItem::setY(int nY) { y = nY; }

void menuItem::setWidth(int nWidth) { width = nWidth; }

void menuItem::setHeight(int nHeight) { height = nHeight; }

menu::menu(point XY, menuContentType contentType, int menuType, int menuX, int menuY, menu* parentMenu,
           int parentPos)
    : render(false),
      mainSize(ITEM_WIDTH),
      x(menuX),
      y(menuY),
      width(0),
      height(0),
      mainX(XY.x),
      mainY(XY.y),
      activeElement(-1) {
  vector<string> itemNames = ctr.generateMenuLabels(contentType);
  itemCount = itemNames.size();

  if (parentMenu != nullptr) {
    parentMenu->addChildMenu(this);
    parent = parentMenu;
  }
  else {
    parent = nullptr;
  }

  menuType != TYPE_COLOR ? width = ITEM_WIDTH : width = COLOR_WIDTH;
  menuType != TYPE_COLOR ? height = ITEM_HEIGHT* itemCount : height = COLOR_HEIGHT;
  items = {};
  childMenu = {};
  items.resize(itemCount);
  type = menuType;
  pX = 0;
  pY = 0;
  angle = 0;
  parentIndex = parentPos;

  for (int i = 0; i < itemCount; i++) {
    items[i].setContent(itemNames[i]);
    items[i].setX(x);
    items[i].setY(y + i * ITEM_HEIGHT);
    items[i].setWidth(ITEM_WIDTH);
    items[i].setHeight(ITEM_HEIGHT);
  }
  if (type == TYPE_MAIN) {
    mainSize = 8 + 1 + measureTextEx(itemNames[0]).x;
  }
  if (type == TYPE_COLOR) {
    ctr.setShaderValue("SH_RING", "ring_len", circleRatio);
    ctr.setShaderValue("SH_RING", "ring_width", circleWidth);
  }

  ctr.menu.registerMenu(*this);
}

int menu::getItemX(int idx) const {
  if (idx >= itemCount || idx < 0) {
    logW(LL_WARN, "attempted to get menu itemX at nonexistent menu index ", idx);
    return -1;
  }
  return items[idx].getX();
}

int menu::getItemY(int idx) const {
  if (idx >= itemCount || idx < 0) {
    logW(LL_WARN, "attempted to get menu itemY at nonexistent menu index", idx);
    return -1;
  }
  return items[idx].getY();
}

string menu::getContent(int idx) const {
  if (idx >= itemCount || idx < 0) {
    logW(LL_WARN, "attempted to get menu item at nonexistent menu index", idx);
    return "";
  }
  return items[idx].getContent();
}

int menu::getActiveElement() const { return activeElement; }

bool menu::isContentLabel(const string& label, int idx) const {
  return getContent(idx) == ctr.text.getString(label);
}

void menu::setContent(const string& nContent, int idx) {
  if (idx >= itemCount || idx < 0) {
    logW(LL_WARN, "attempted to set menu item at nonexistent menu index", idx, "(" + nContent + ")");
    return;
  }
  items[idx].setContent(nContent);
}

void menu::setContentLabel(const string& label, int idx) {
  if (idx >= itemCount || idx < 0) {
    logW(LL_WARN, "attempted to set menu item at nonexistent menu index", idx,
         "(" + ctr.text.getString(label) + ")");
    return;
  }
  items[idx].setContent(ctr.text.getString(label));
}

void menu::setXY(int nX, int nY) {
  x = nX;
  y = nY;
  for (int i = 0; i < itemCount; i++) {
    items[i].setX(x);
    items[i].setY(y + i * ITEM_HEIGHT);
  }
}

void menu::swapLabel(const string& str_id1, const string& str_id2, int idx) {
  // requires str_id1/str_id2 to be the current label,
  // and str_id2/str_id1 to be the switched-to label
  if (isContentLabel(str_id1, idx)) {
    setContentLabel(str_id2, idx);
  }
  else if (isContentLabel(str_id2, idx)) {
    setContentLabel(str_id1, idx);
  }
}

void menu::findActiveElement(point XY) {
  int curX = XY.x;
  int curY = XY.y;
  if (type == TYPE_MAIN) {
    if (!pointInBox(vec2{static_cast<float>(curX), static_cast<float>(curY)},
                    (rect){getItemX(0), getItemY(0), mainSize, ITEM_HEIGHT})) {
      if (!pointInBox(vec2{static_cast<float>(curX), static_cast<float>(curY)},
                      (rect){getItemX(1), getItemY(1), width, height - ITEM_HEIGHT})) {
        activeElement = -1;
        return;
      }
    }
  }
  else if (type == TYPE_COLOR) {
    if (!pointInBox(vec2{static_cast<float>(curX), static_cast<float>(curY)},
                    (rect){x, y, COLOR_WIDTH, COLOR_HEIGHT})) {
      activeElement = -1;
    }
    else {
      activeElement = 0;
    }
    return;
  }
  else {
    if (!pointInBox(vec2{static_cast<float>(curX), static_cast<float>(curY)}, (rect){x, y, width, height})) {
      activeElement = -1;
      return;
    }
  }
  for (int i = 0; i < itemCount; i++) {
    if (i == 0 && type == TYPE_MAIN) {
      if (pointInBox(vec2{static_cast<float>(curX), static_cast<float>(curY)},
                     (rect){getItemX(i), getItemY(i), mainSize, ITEM_HEIGHT})) {
        activeElement = i;
        break;
      }
    }
    else {
      if (pointInBox(vec2{static_cast<float>(curX), static_cast<float>(curY)},
                     (rect){getItemX(i), getItemY(i), width, ITEM_HEIGHT})) {
        activeElement = i;
        break;
      }
    }
  }
}

void menu::update(const vector<string>& itemNames) {
  activeElement = -1;
  selected = -1;
  itemCount = itemNames.size();
  height = ITEM_HEIGHT * itemCount;
  items.clear();
  items.resize(itemCount);

  for (int i = 0; i < itemCount; i++) {
    items[i].setContent(fit_label(itemNames[i]));
    items[i].setX(x);
    items[i].setY(y + i * ITEM_HEIGHT);
    items[i].setWidth(ITEM_WIDTH);
    items[i].setHeight(ITEM_HEIGHT);
  }
}

void menu::addChildMenu(menu* child) { childMenu.push_back(child); }

void menu::set_enabled(int idx, bool on) {
  if (idx < 0 || idx >= itemCount) {
    return;
  }
  items[idx].enabled = on;
  for (menu* child : childMenu) {
    if (!on && child->parentIndex == idx) {
      child->render = false;
    }
  }
}

bool menu::is_enabled(int idx) const { return idx < 0 || idx >= itemCount || items[idx].enabled; }

void menu::draw_disabled() const {
  for (int i = 0; i < itemCount; i++) {
    if (!is_enabled(i)) {
      drawRectangle(getItemX(i), getItemY(i), ITEM_WIDTH, ITEM_HEIGHT, ctr.bgMenuOff);
    }
  }
}

const colorRGB& menu::find_text_color(int idx) const {
  return !is_enabled(idx) ? ctr.bgMenuOffText : idx == selected ? ctr.bgLight : ctr.bgDark;
}

void menu::hideChildMenu() {
  for (unsigned int i = 0; i < childMenu.size(); i++) {
    childMenu[i]->render = false;
  }
}

bool menu::childOpen() const {
  for (unsigned int i = 0; i < childMenu.size(); i++) {
    if (childMenu[i]->render == true) {
      return true;
    }
  }
  return false;
}

bool menu::parentOpen() const {
  if (parent != nullptr) {
    return parent->render;
  }
  return false;
}

vector<int> menu::findOpenChildMenu() const {
  vector<int> result;

  for (unsigned int i = 0; i < childMenu.size(); i++) {
    if (childMenu[i]->render) {
      result.push_back(childMenu[i]->parentIndex);
    }
  }

  return result;
}

void menu::setSquare() {
  const float circleX = x + COLOR_WIDTH / 2.0f;
  const float circleY = y + COLOR_HEIGHT / 2.0f;

  if (type == TYPE_COLOR) {
    pX = round(max(min(getMousePosition().x - circleX + squareDim / 2.0, double(squareDim)), 0.0));
    pY = round(max(min(getMousePosition().y - circleY + squareDim / 2.0, double(squareDim)), 0.0));
  }
}

rect menu::getSquare() const {
  const float circleX = x + COLOR_WIDTH / 2.0f;
  const float circleY = y + COLOR_HEIGHT / 2.0f;

  rect result = {0, 0, 0, 0};
  result.x = circleX - squareDim / 2.0;
  result.y = circleY - squareDim / 2.0;
  result.width = squareDim;
  result.height = squareDim;

  return result;
}

void menu::setAngle() {
  const float circleX = x + COLOR_WIDTH / 2.0f;
  const float circleY = y + COLOR_HEIGHT / 2.0f;

  if (type == TYPE_COLOR) {
    int deltaX = circleX - ctr.getMouseX();
    int deltaY = circleY - ctr.getMouseY();
    angle = atan2(-deltaY, deltaX) * 180.0 / M_PI + 180;
    angle = fmod(angle, 360.0);

    setRingColor();
  }
}

bool menu::clickCircle(int circleType) const {
  const float circleX = x + COLOR_WIDTH / 2.0f;
  const float circleY = y + COLOR_HEIGHT / 2.0f;

  if (circleType == 0) {
    if (getDistance(ctr.getMouseX(), ctr.getMouseY(), circleX, circleY) >
        (circleRatio - circleWidth) * COLOR_WIDTH) {
      return true;
    }
  }
  if (circleType == 1) {
    if (getDistance(ctr.getMouseX(), ctr.getMouseY(), circleX - squareDim / 2.0 + pX,
                    circleY - squareDim / 2.0 + pY) < 5.0f) {
      return true;
    }
  }
  return false;
}

void menu::setColor(const string& col_hex) {
  // expects full string w/'#' prefix
  record_col = colorRGB(col_hex.substr(1));
  setColor(record_col);
  changed = false;
}

void menu::setColor(const colorRGB& col) {
  changed = true;

  if (all_of(0, col.r, col.g, col.b)) {
    angle = 0;
    pX = 0;
    pY = squareDim + 1;
    setRingColor();
    return;
  }

  colorHSV colHSV = col.getHSV();

  angle = colHSV.h;
  pX = round(colHSV.s * squareDim);
  pY = (1.0 - min(1.0, colHSV.v / 255.0)) * (squareDim + 1);

  setRingColor();
}

colorRGB menu::getColor() const {
  if (!changed) {
    return record_col;
  }
  colorHSV col;

  col.h = angle;
  // the marker can sit a pixel past the square
  col.s = std::clamp<double>(pX / squareDim, 0, 1);
  col.v = std::clamp<double>(round(255 - pY / squareDim * 255), 0, 255);

  return col.getRGB();
}

void menu::setRingColor() {
  if (type == TYPE_COLOR) {
    ctr.setShaderValue("SH_SQUARE", "blend_color", hue_color(angle, 1));
  }
}

void menu::draw_key(int idx, const colorRGB& col, unsigned char alpha) const {
  // the first item of a main menu is its title
  const int place = type == TYPE_MAIN ? idx - 1 : idx;
  if (place >= key_count) {
    return;
  }
  // digits need shift on some keyboard layouts
  const string label = place < digit_count
                           ? std::to_string((place + 1) % digit_count)
                           : SDL_GetKeyName(SDL_GetKeyFromScancode(item_keys[place], SDL_KMOD_NONE, false));
  // in the middle of a square at the end of the item
  const int margin = (ITEM_HEIGHT - static_cast<int>(measureTextEx(label).x)) / 2;
  drawTextEx(label, getItemX(idx) + width - ITEM_HEIGHT + margin, getItemY(idx) + 5, col, alpha);
}

void menu::draw() {
  findActiveElement(getMousePosition());
  if (type == TYPE_MAIN) {
    if (render) {
      drawRectangle(x, y, mainSize, ITEM_HEIGHT, ctr.bgMenuShade);
      drawRectangle(x, getItemY(1), width, height - ITEM_HEIGHT, ctr.bgMenu);
      draw_disabled();
      if (getActiveElement() != -1 && is_enabled(getActiveElement())) {
        if (getActiveElement() == 0) {
          drawRectangle(getItemX(getActiveElement()), getItemY(getActiveElement()), mainSize, ITEM_HEIGHT,
                        ctr.bgMenuShade);
        }
        else {
          drawRectangle(getItemX(getActiveElement()), getItemY(getActiveElement()), ITEM_WIDTH, ITEM_HEIGHT,
                        ctr.bgMenuShade);
        }
      }

      vector<int> openChildren = findOpenChildMenu();

      for (unsigned int i = 0; i < openChildren.size(); i++) {
        drawRectangle(getItemX(openChildren[i]), getItemY(openChildren[i]), ITEM_WIDTH, ITEM_HEIGHT,
                      ctr.bgMenuShade);
      }

      for (int i = 1; i < itemCount; i++) {
        drawLineEx(x, getItemY(i) + 1, x + ITEM_WIDTH, getItemY(i) + 0.5, 1, ctr.bgMenuLine, 255 * 0.5);
      }
      for (int i = 0; i < itemCount; i++) {
        if (i == 0) {
          drawTextEx(getContent(i), getItemX(i) + 4, getItemY(i) + 4, ctr.bgDark);
        }
        else {
          drawTextEx(getContent(i), getItemX(i) + 4, getItemY(i) + 5, find_text_color(i));
          draw_key(i, find_text_color(i), key_alpha);
        }
      }
    }
    else {
      if (getActiveElement() == 0) {
        drawRectangle(getItemX(getActiveElement()), getItemY(getActiveElement()), mainSize, ITEM_HEIGHT,
                      ctr.bgMenuShade);
      }
      else {
        drawRectangle(x, y, mainSize, ITEM_HEIGHT, ctr.bgMenu);
      }
      drawTextEx(getContent(0), getItemX(0) + 4, getItemY(0) + 4, ctr.bgDark);
    }
  }
  else if (type == TYPE_COLOR) {
    if (render) {
      const float circleX = x + COLOR_WIDTH / 2.0f;
      const float circleY = y + COLOR_HEIGHT / 2.0f;

      drawRectangle(x, y, COLOR_WIDTH, COLOR_HEIGHT, ctr.bgMenu);

      ctr.beginShaderMode("SH_RING");
      draw_shader_rect(x, y, COLOR_WIDTH, COLOR_HEIGHT);
      ctr.endShaderMode();

      ctr.beginShaderMode("SH_SQUARE");
      draw_shader_rect(circleX - squareDim / 2.0f, circleY - squareDim / 2.0f, static_cast<int>(squareDim),
                       static_cast<int>(squareDim));
      ctr.endShaderMode();

      drawRing({float(circleX - squareDim / 2.0 + pX), float(circleY - squareDim / 2.0 + pY)}, 0.0f, 5.0f,
               hue_color(fmod(angle, 360.0), 0.3f));

      drawRing(
          {float(circleX + (circleRatio - circleWidth / 2.0) * COLOR_WIDTH * cos(angle * M_PI / 180.0)),
           float(circleY - (circleRatio - circleWidth / 2.0) * COLOR_HEIGHT * sin(angle * M_PI / 180.0))},
          0.0f, 5.0f, hue_color(fmod(angle, 360.0), 0.3f));

      drawRectangle(x + COLOR_WIDTH - 36, y + COLOR_HEIGHT - 36, 36, 36, getColor());

      string hexColor = colorToHex(getColor());
      int yOffset = 1 + measureTextEx(hexColor).y;
      drawTextEx(hexColor, x + 4, y + COLOR_HEIGHT - yOffset - 2, ctr.bgDark);
    }
  }
  else {
    if (render) {
      drawRectangle(x, y, width, height, ctr.bgMenu);
      draw_disabled();
      if (getActiveElement() != -1 && is_enabled(getActiveElement())) {
        drawRectangle(getItemX(getActiveElement()), getItemY(getActiveElement()), ITEM_WIDTH, ITEM_HEIGHT,
                      ctr.bgMenuShade);
      }
      if (selected >= 0 && selected < itemCount) {
        // the shade of a hovered item shows through
        const unsigned char alpha = selected == getActiveElement() ? 190 : 255;
        drawRectangle(getItemX(selected), getItemY(selected), ITEM_WIDTH, ITEM_HEIGHT, ctr.bgOpt, alpha);
      }

      bool rightFlag = false;
      if (type == TYPE_RIGHT) {
        rightFlag = true;
      }

      bool lineFlag = false;
      if (parent != nullptr && parent->getItemY(1) < getItemY(0)) {
        lineFlag = true;
      }

      if (!rightFlag) {
        drawLineEx(x, y, x, y + height, 1, ctr.bgMenuLine, 255 * 0.5);
      }

      for (int i = 0; i < itemCount; i++) {
        if (i == 0 && lineFlag) {
          drawLineEx(x, getItemY(i) + 1, x + ITEM_WIDTH, getItemY(i) + 0.5, 1, {0, 0, 0});
        }
        else if (!rightFlag) {
          drawLineEx(x, getItemY(i) + 1, x + ITEM_WIDTH, getItemY(i) + 0.5, 1, ctr.bgMenuLine, 255 * 0.5);
        }
        rightFlag = false;
      }

      for (int i = 0; i < itemCount; i++) {
        if (type == TYPE_RIGHT && i == 0) {
          drawNoteLabel(getContent(i), getItemX(i) + 4, getItemY(i) + 5, 14, 74, ctr.bgDark);
        }
        else {
          const colorRGB& col = find_text_color(i);
          drawTextEx(getContent(i), getItemX(i) + 4, getItemY(i) + 5, col);
          if (type == TYPE_SUB) {
            draw_key(i, col, i == selected ? 200 : key_alpha);
          }
        }
      }
    }
  }
}

void menu::findMenuLocation(int& rcX, int& rcY) const {
  // note: this function finds the menu starting point (X, Y) and stores them in
  // rcX / rxY

  int mainXMin = MENU_MARGIN;
  int mainXMax = ctr.getWidth() - MENU_MARGIN;
  int mainYMin = MAIN_MENU_HEIGHT + MENU_MARGIN;
  int mainYMax = ctr.getHeight() - MENU_MARGIN;

  if (ctr.getMouseY() + getHeight() > mainYMax) {
    // the menu would go off the bottom of the screen, set the bounds to end at
    // the bottom margin
    rcY = mainYMax - getHeight();
  }
  else if (ctr.getMouseY() < mainYMin) {
    // menu starts in top margin space, set bound to top margin
    rcY = mainYMin;
  }
  else {
    // the menu can start at the note Y value
    rcY = ctr.getMouseY();
  }

  if (ctr.getMouseX() + getWidth() > mainXMax) {
    // menu would go off the side of the screen, set it to end at right margin
    rcX = mainXMax - getWidth();
  }
  else if (ctr.getMouseX() < mainXMin) {
    // menu starts in left margin space, make it start at left margin
    rcX = mainXMin;
  }
  else {
    // the menu can start at the note Y value
    rcX = ctr.getMouseX();
  }
}
void menu::findColorSelectLocation(int& cpX, int& cpY, int rcX, int rcY) const {
  cpX = rcX;
  cpY = rcY;

  int mainXMin = MENU_MARGIN;
  int mainXMax = ctr.getWidth() - MENU_MARGIN;
  int mainYMin = MAIN_MENU_HEIGHT + MENU_MARGIN;
  int mainYMax = ctr.getHeight() - MENU_MARGIN;

  int cX = cpX + width / 2;
  int cY = cpY + height / 2;
  int sX = COLOR_WIDTH + width;
  int sY = COLOR_WIDTH + height;

  cpX = cX - COLOR_WIDTH / 2;
  cpY = cY - COLOR_HEIGHT / 2;

  bool isXMax = cpX + sX > mainXMax;
  bool isXMin = cpX - sX < mainXMin;
  bool isYMax = cpY + sY > mainYMax;
  bool isYMin = cpY - sY < mainYMin;

  double ratio = static_cast<double>(width) / height;

  if (isXMax + isXMin + isYMax + isYMin <= 1) {
    if (isXMax) {
      cpX -= sX;
    }
    else if (isXMin) {
      cpX += sX;
    }

    if (isYMax) {
      cpY -= sY;
    }
    else if (isYMin) {
      cpY += sY;
    }
    else if (cpX > ctr.getWidth() / 2) {
      cpX -= sX;
    }
    else {
      cpX += sX;
    }
  }
  else if (isXMin && isYMin) {
    // top left corner
    cpY += sX / ratio + height;
    cpX += sX;
  }
  else if (isXMin && isYMax) {
    // bottom left corner
    cpY -= sX / ratio + height;
    cpX += sX;
  }
  else if (isXMax && isYMin) {
    // top right corner
    cpY += sX / ratio + height;
    cpX -= sX;
  }
  else if (isXMax && isYMax) {
    // bottom right corner
    cpY -= sX / ratio + height;
    cpX -= sX;
  }

  cpX = std::clamp(cpX, mainXMin, mainXMax - COLOR_WIDTH);
  cpY = std::clamp(cpY, mainYMin, mainYMax - COLOR_HEIGHT);
}
