#include "buffer.h"

#include <cctype>
#include <limits>

#include "build_target.h"
#include "log.h"
#include "misc.h"
#include "wrap.h"

ACTION bufferController::process() {
  ACTION result = ACTION::NONE;
  if (isKeyPressed(SDL_SCANCODE_RETURN)) {
    result = pending_action(true);
    if (result != ACTION::NONE) {
      return result;
    }
  }
  else {
    int key = ctr.window.next_char();
    if (isKeyPressed(SDL_SCANCODE_BACKSPACE) && !empty()) {
      buf.pop_back();
    }
    while (key) {
      // logQ("f",static_cast<char>(key));
      const bool digit = key >= '0' && key <= '9';
      if (digit && ctr.menu.takes_digits()) {
        key = ctr.window.next_char();
        continue;
      }
      if (digit && ctr.dialog.get_status(DIALOG::PREFERENCES) && !takes_digits()) {
        ctr.dialog.show_page(key - '0');
      }
      else if (key != ' ' || entry_in_progress()) {
        if (isKeyPressed(SDL_SCANCODE_BACKSPACE) && !empty()) {
          buf.pop_back();
        }
        else {
          buf.push_back(key);

          result = pending_action();
          if (result != ACTION::NONE) {
            break;
          }
        }
      }
      key = ctr.window.next_char();
    }
  }
  return result;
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
          if (result < W_HEIGHT - ctr.menuHeight) {
            logW(LL_WARN, "invalid window height -", result,
                 "(min:", to_string(W_HEIGHT - ctr.menuHeight) + ")");
          }
          ctr.pendingActionValue = max(result, W_HEIGHT);
          return ACTION::RESIZE_WINDOW_HEIGHT;
        }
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

bool bufferController::all_hex(const string& ref_str) const {
  return ref_str.find_first_not_of("0123456789abcdefABCDEF") == ref_str.npos;
}
