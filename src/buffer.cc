#include "buffer.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <limits>
#include <string_view>

#include "build_target.h"
#include "log.h"
#include "misc.h"
#include "wrap.h"

using std::string_view;

namespace {

// confirmed with Enter; :d, :rw, :rh, and :z also take a number
constexpr string_view commands[] = {":q", ":qi", ":qa",  ":o",   ":oi", ":r",  ":p",  ":s", ":f",
                                    ":n", ":l",  ":ifw", ":ifh", ":d",  ":rw", ":rh", ":z"};

}  // namespace

ACTION bufferController::process() {
  if (ctr.menu.takes_keys()) {
    return ACTION::NONE;
  }
  if (isKeyPressed(SDL_SCANCODE_RETURN)) {
    return pending_action(true);
  }
  for (int i = ctr.window.count_key_presses(SDL_SCANCODE_BACKSPACE); i > 0 && !empty(); --i) {
    buf.pop_back();
  }
  while (const int key = ctr.window.next_char()) {
    const bool digit = key >= '0' && key <= '9';
    if (digit && ctr.dialog.has_pages() && !takes_digits()) {
      ctr.dialog.show_page(key - '0');
      continue;
    }
    if (add(key)) {
      const ACTION result = pending_action();
      if (result != ACTION::NONE) {
        return result;
      }
    }
  }
  return ACTION::NONE;
}

bool bufferController::add(int key) {
  if (key > '~') {
    return false;
  }
  const char typed = key;
  if (!is_start(read() + typed)) {
    // a new input replaces an unfinished count, but not a command or color
    if (takes_digits() || !is_start(string(1, typed))) {
      return false;
    }
    clear();
  }
  buf.push_back(typed);
  return true;
}

bool bufferController::is_start(const string& text) const {
  const auto ends_in_number = [&](size_t start) {
    return text.size() == start || (text[start] != '0' && all_num(text.substr(start)));
  };
  if (text[0] == '#') {
    constexpr unsigned int color_size = 7;
    return text.size() <= color_size && all_hex(text.substr(1));
  }
  if (text[0] == ':') {
    if (std::ranges::any_of(commands, [&](string_view command) { return command.starts_with(text); })) {
      return true;
    }
    constexpr unsigned int max_mode_size = 4;
    constexpr unsigned int max_zoom_size = 12;
    return (text.starts_with(":d") && text.size() <= max_mode_size && ends_in_number(2)) ||
           ((text.starts_with(":rw") || text.starts_with(":rh")) && ends_in_number(3)) ||
           (text.starts_with(":z") && text.size() <= max_zoom_size && is_decimal(text.substr(2)));
  }
  if (any_of(text, "g", "gg", "0", "G", "$", "w", "b", "f")) {
    return true;
  }
  const size_t count_size = text.size() - (any_of(text.back(), 'G', 'w', 'b') ? 1 : 0);
  return text[0] != '0' && all_num(text.substr(0, count_size));
}

ACTION bufferController::pending_action(bool apply_enter) {
  string sbuf = read();

  if (any_of(sbuf, "gg", "0")) {
    clear();
    return ACTION::NAV_HOME;
  }
  if (any_of(sbuf, "G", "$")) {
    clear();
    return ACTION::NAV_END;
  }
  if (sbuf == "w") {
    clear();
    return ACTION::NAV_NEXT_MEASURE;
  }
  if (sbuf == "b") {
    clear();
    return ACTION::NAV_PREV_MEASURE;
  }
  if (sbuf == "f") {
    clear();
    return ACTION::FLIP_DIRECTION;
  }

  if (apply_enter) {
    clear();
    if (sbuf == ":q") {
      return ACTION::CLOSE;
    }
    if (sbuf == ":qi") {
      return ACTION::CLOSE_IMAGE;
    }
    if (sbuf == ":qa") {
      return ACTION::EXIT;
    }
    if (sbuf == ":o") {
      return ACTION::OPEN;
    }
    if (sbuf == ":oi") {
      return ACTION::OPEN_IMAGE;
    }
    if (sbuf == ":r") {
      return ACTION::RELOAD;
    }
    if (sbuf == ":p") {
      return ACTION::PREFERENCES;
    }
    if (sbuf == ":s") {
      return ACTION::SHEET;
    }
    if (sbuf == ":f") {
      return ACTION::FILE_INFO;
    }
    if (sbuf == ":n") {
      return ACTION::INFO;
    }
    if (sbuf == ":l") {
      return ACTION::LIVEPLAY;
    }
    if (sbuf == ":ifw") {
      return ACTION::FIT_IMAGE_WIDTH;
    }
    if (sbuf == ":ifh") {
      return ACTION::FIT_IMAGE_HEIGHT;
    }
    if (sbuf.substr(0, 2) == ":d") {
      if (sbuf.size() > 2 && all_num(sbuf.substr(2))) {
        string disp_num = sbuf.substr(2);
        constexpr int max_digits = 2;
        if (disp_num.size() <= max_digits) {
          int disp_val = stoi(disp_num);
          if (disp_val != 0) {
            set_pending(min(DISPLAY_NONE - 1, disp_val - 1));
            return ACTION::CHANGE_MODE;
          }
        }
      }
    }
    if (sbuf.substr(0, 2) == ":r") {
      if (sbuf.size() > 3 && any_of(sbuf[2], 'w', 'h') && all_num(sbuf.substr(3))) {
        // more digits than this are past any size limit
        constexpr int max_digits = 9;
        constexpr int max_size = 16384;
        const string digits = sbuf.substr(3);
        const int result = digits.size() > max_digits ? max_size : min(stoi(digits), max_size);
        if (sbuf[2] == 'w') {
          if (result < W_WIDTH) {
            logW(LL_WARN, "invalid window width -", result, "(min:", to_string(W_WIDTH) + ")");
          }
          ctr.pendingActionValue = max(result, W_WIDTH);
          return ACTION::RESIZE_WINDOW_WIDTH;
        }
        if (sbuf[2] == 'h') {
          if (result < W_HEIGHT) {
            logW(LL_WARN, "invalid window height -", result, "(min:", to_string(W_HEIGHT) + ")");
          }
          ctr.pendingActionValue = max(result, W_HEIGHT);
          return ACTION::RESIZE_WINDOW_HEIGHT;
        }
      }
    }
    if (sbuf.starts_with(":z") && is_decimal(sbuf.substr(2))) {
      const string number = sbuf.substr(2);
      double zoom = 0;
      std::from_chars(number.data(), number.data() + number.size(), zoom);
      if (zoom > 0) {
        ctr.pending_zoom = zoom;
        return ACTION::NAV_SET_ZOOM;
      }
    }
    if (sbuf.size() == 7 && sbuf[0] == '#') {
      if (all_hex(sbuf.substr(1))) {
        ctr.pendingColorValue = sbuf;
        return ACTION::SET_COLOR;
      }
    }
  }

  if (sbuf.length() > 1 && sbuf[0] != '#' && !any_of(sbuf, ":rw", ":ifw") &&
      any_of(sbuf.back(), 'G', 'w', 'b')) {
    clear();
    if (all_num(sbuf.substr(0, sbuf.size() - 1))) {
      if (sbuf.size() < 11) {
        set_pending(stoi(sbuf.substr(0, sbuf.size() - 1)));
      }
      else {
        set_pending(std::numeric_limits<int>::max());
      }
      switch (sbuf.back()) {
        case 'G':
          return ACTION::NAV_SET_MEASURE;
        case 'w':
          return ACTION::NAV_NEXT_MEASURE;
        case 'b':
          return ACTION::NAV_PREV_MEASURE;
      }
    }
  }

  return ACTION::NONE;
}

bool bufferController::all_num(const string& ref_str) const {
  return ref_str.find_first_not_of("0123456789") == ref_str.npos;
}

bool bufferController::is_decimal(const string& ref_str) const {
  return ref_str.find_first_not_of("0123456789.") == ref_str.npos && std::ranges::count(ref_str, '.') <= 1;
}

bool bufferController::all_hex(const string& ref_str) const {
  return ref_str.find_first_not_of("0123456789abcdefABCDEF") == ref_str.npos;
}
