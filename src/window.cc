#include "window.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "data.h"
#include "log.h"

bool window_controller::init(const string& title, int w, int h, bool hidden) {
  // leave ctrl-c to the default handler
  SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
  SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
  SDL_SetHint(SDL_HINT_VIDEO_X11_NET_WM_BYPASS_COMPOSITOR, "0");
  // the click that focuses the window counts as a click
  SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");

  if (hidden) {
    // offscreen works without a display
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "x11,wayland,windows,cocoa,offscreen");
  }
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    logW(LL_CRIT, "unable to initialize SDL:", SDL_GetError());
    return false;
  }

  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
  SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);

  const SDL_WindowFlags shown = hidden ? SDL_WINDOW_HIDDEN : SDL_WINDOW_RESIZABLE;
  window = SDL_CreateWindow(title.c_str(), w, h, SDL_WINDOW_OPENGL | shown);
  if (window == nullptr) {
    logW(LL_CRIT, "unable to create window:", SDL_GetError());
    return false;
  }
  if (!hidden) {
    SDL_SetWindowMinimumSize(window, W_WIDTH, W_HEIGHT);
  }

  // 4.3 has compute shaders, which particles need
  for (const int major : {4, 3}) {
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, major);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    context = SDL_GL_CreateContext(window);
    if (context != nullptr) {
      break;
    }
  }
  if (context == nullptr) {
    logW(LL_CRIT, "unable to create gl 3.3 context:", SDL_GetError());
    return false;
  }

  if (hidden) {
    // the window itself can be limited to the size of the display
    width = w;
    height = h;
    lock_input(true);
  }
  else {
    SDL_GetWindowSize(window, &width, &height);
  }
  update_refresh_rate();
  limit_fps(true);
  // typed commands are read as text
  SDL_StartTextInput(window);

  frame_start = SDL_GetTicksNS();
  read_events();
  return true;
}

void window_controller::close() {
  if (context != nullptr) {
    SDL_GL_DestroyContext(context);
    context = nullptr;
  }
  if (window != nullptr) {
    SDL_DestroyWindow(window);
    window = nullptr;
  }
  SDL_Quit();
}

void window_controller::set_size(int w, int h) {
  if (is_fullscreen()) {
    return;
  }
  // the new size arrives as an event, as it can be refused
  SDL_SetWindowSize(window, w, h);
}

void window_controller::set_fullscreen(bool state) {
  if (!SDL_SetWindowFullscreen(window, state)) {
    logW(LL_WARN, "unable to change to or from fullscreen:", SDL_GetError());
  }
}

bool window_controller::is_fullscreen() const {
  return (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
}

void window_controller::hold_fullscreen() { fullscreen_held = is_fullscreen() || is_restoring(); }

void window_controller::restore_fullscreen() {
  if (!fullscreen_held) {
    return;
  }
  constexpr Uint64 max_wait = 2 * SDL_NS_PER_SECOND;
  fullscreen_held = false;
  restore_requested = false;
  restore_end = SDL_GetTicksNS() + max_wait;
}

void window_controller::update_restore() {
  if (restore_end == 0) {
    return;
  }
  SDL_Rect bounds = {};
  SDL_GetDisplayBounds(SDL_GetDisplayForWindow(window), &bounds);
  const bool restored = is_fullscreen() && width == bounds.w && height == bounds.h;
  if (restored || SDL_GetTicksNS() > restore_end) {
    restore_end = 0;
  }
  else if (!is_fullscreen() && !restore_requested) {
    restore_requested = true;
    set_fullscreen(true);
  }
}

void window_controller::set_icon(int w, int h, unsigned char* pixels) {
  SDL_Surface* icon = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_RGBA32, pixels, w * 4);
  SDL_SetWindowIcon(window, icon);
  SDL_DestroySurface(icon);
}

void window_controller::wake() {
  SDL_Event event = {};
  event.type = SDL_EVENT_USER;
  SDL_PushEvent(&event);
}

void window_controller::set_title(const string& title) { SDL_SetWindowTitle(window, title.c_str()); }

void window_controller::show_error(const string& message) {
  hold_fullscreen();
  if (!SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, SDL_GetWindowTitle(window), message.c_str(), window)) {
    logW(LL_WARN, "unable to show message box:", SDL_GetError());
  }
  restore_fullscreen();
}

bool window_controller::ask(const string& question, const string& action) {
  constexpr int cancel_id = 0;
  constexpr int action_id = 1;
  const SDL_MessageBoxButtonData buttons[] = {
      {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, cancel_id,
       "Cancel"},
      {0, action_id, action.c_str()}};
  SDL_MessageBoxData box = {};
  box.flags = SDL_MESSAGEBOX_WARNING;
  box.window = window;
  box.title = SDL_GetWindowTitle(window);
  box.message = question.c_str();
  box.numbuttons = std::size(buttons);
  box.buttons = buttons;

  hold_fullscreen();
  int chosen = cancel_id;
  if (!SDL_ShowMessageBox(&box, &chosen)) {
    logW(LL_WARN, "unable to show message box:", SDL_GetError());
    chosen = cancel_id;
  }
  restore_fullscreen();
  return chosen == action_id;
}

void window_controller::set_cursor(SDL_SystemCursor shape) {
  if (shape == cursor) {
    return;
  }
  cursor = shape;
  if (cursors[shape] == nullptr) {
    cursors[shape] = SDL_CreateSystemCursor(shape);
  }
  SDL_SetCursor(cursors[shape]);
}

void window_controller::resize_to(int w, int h) {
  // a minimized window can report no size
  if (w <= 0 || h <= 0) {
    return;
  }
  width = w;
  height = h;
  resized = true;
}

void window_controller::set_hidden_rows(int rows) {
  height += rows - hidden_rows;
  hidden_rows = rows;
}

void window_controller::lock_input(bool state) {
  input_locked = state;
  if (input_locked) {
    drop_input();
  }
  else {
    int w = 0;
    int h = 0;
    SDL_GetWindowSize(window, &w, &h);
    if (w != width || h != height) {
      resize_to(w, h);
    }
  }
}

double window_controller::get_time_since_input() const {
  return (SDL_GetTicksNS() - last_input) / static_cast<double>(SDL_NS_PER_SECOND);
}

void window_controller::limit_fps(bool state) {
  fps_limited = state;
  // a late frame is shown at once where the driver can
  if (!state || !SDL_GL_SetSwapInterval(-1)) {
    SDL_GL_SetSwapInterval(state ? 1 : 0);
  }
}

void window_controller::update_refresh_rate() {
  const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
  const float rate = mode != nullptr && mode->refresh_rate > 0 ? mode->refresh_rate : 60.0f;
  frame_ns = static_cast<Uint64>(SDL_NS_PER_SECOND / rate);
}

void window_controller::end_frame() {
  SDL_GL_SwapWindow(window);

  // a frame far shorter than the refresh interval means vsync isn't in effect
  const Uint64 spent = SDL_GetTicksNS() - frame_start;
  if (idle) {
    constexpr int max_wait_ms = 500;
    SDL_WaitEventTimeout(nullptr, max_wait_ms);
    // the wait isn't part of the frame
    frame_start = SDL_GetTicksNS() - std::max(spent, frame_ns);
  }
  else if (fps_limited && spent < frame_ns * 3 / 4) {
    SDL_DelayPrecise(frame_ns - spent);
  }
  count_frame();
  read_events();
}

double window_controller::find_steady_time(double measured) {
  if (idle || !fps_limited) {
    time_debt = 0;
    return measured;
  }
  // frames stay on screen for whole refresh intervals, so the rest is noise in the measurement
  constexpr double max_noise = 0.75;
  constexpr double payback = 0.05;
  const double interval = frame_ns / static_cast<double>(SDL_NS_PER_SECOND);
  time_debt += measured;
  const double count = time_debt / interval;
  const double steady = interval * (std::abs(count - 1) < max_noise ? 1 : std::round(count));
  time_debt -= steady;
  // evens out over time with a display that isn't at exactly its reported rate
  const double extra = payback * time_debt;
  time_debt -= extra;
  return std::max(steady + extra, 0.0);
}

void window_controller::count_frame() {
  const Uint64 now = SDL_GetTicksNS();
  const double measured = (now - frame_start) / static_cast<double>(SDL_NS_PER_SECOND);
  frame_time = find_steady_time(measured);
  frame_start = now;

  constexpr double fps_interval = 0.5;
  fps_frames++;
  fps_seconds += measured;
  if (fps_seconds >= fps_interval) {
    fps = SDL_lround(fps_frames / fps_seconds);
    fps_frames = 0;
    fps_seconds = 0;
  }
}

void window_controller::read_events() {
  std::fill(std::begin(keys_pressed), std::end(keys_pressed), false);
  std::fill(std::begin(key_presses), std::end(key_presses), 0);
  buttons_pressed = 0;
  buttons_released = 0;
  wheel = 0;
  resized = false;
  chars.clear();
  next_char_idx = 0;

  SDL_Event event;
  while (SDL_PollEvent(&event)) {
    last_input = SDL_GetTicksNS();
    handle_event(event);
  }
  update_restore();

  const bool* key_state = SDL_GetKeyboardState(nullptr);
  std::copy_n(key_state, static_cast<int>(SDL_SCANCODE_COUNT), keys_down);
  buttons_down = SDL_GetMouseState(&mouse_x, &mouse_y);
  mouse_inside = SDL_GetMouseFocus() == window && SDL_GetKeyboardFocus() == window;

  if (buttons_down != 0 ||
      std::find(std::begin(keys_down), std::end(keys_down), true) != std::end(keys_down)) {
    last_input = SDL_GetTicksNS();
  }
  if (input_locked) {
    drop_input();
  }
}

void window_controller::drop_input() {
  const bool escape = keys_pressed[SDL_SCANCODE_ESCAPE];
  std::fill(std::begin(keys_pressed), std::end(keys_pressed), false);
  std::fill(std::begin(key_presses), std::end(key_presses), 0);
  std::fill(std::begin(keys_down), std::end(keys_down), false);
  keys_pressed[SDL_SCANCODE_ESCAPE] = escape;
  buttons_pressed = 0;
  buttons_released = 0;
  buttons_down = 0;
  wheel = 0;
  mouse_inside = false;
  chars.clear();
  dropped.clear();
  drop_complete = false;
  drag_over = false;
}

void window_controller::handle_event(const SDL_Event& event) {
  switch (event.type) {
    case SDL_EVENT_QUIT:
      close_requested = true;
      break;
    case SDL_EVENT_WINDOW_RESIZED:
      if (!input_locked) {
        resize_to(event.window.data1, event.window.data2);
      }
      break;
    case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
    case SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED:
      update_refresh_rate();
      break;
    case SDL_EVENT_KEY_DOWN:
      key_presses[event.key.scancode]++;
      if (event.key.repeat) {
        break;
      }
      if (event.key.scancode == SDL_SCANCODE_F7) {
        close_requested = true;
      }
      keys_pressed[event.key.scancode] = true;
      break;
    case SDL_EVENT_TEXT_INPUT: {
      // some shortcuts also arrive as text
      if ((SDL_GetModState() & (SDL_KMOD_CTRL | SDL_KMOD_ALT)) != 0) {
        break;
      }
      const char* text = event.text.text;
      while (const Uint32 codepoint = SDL_StepUTF8(&text, nullptr)) {
        chars.push_back(codepoint);
      }
    } break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
      buttons_pressed |= SDL_BUTTON_MASK(event.button.button);
      break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
      buttons_released |= SDL_BUTTON_MASK(event.button.button);
      break;
    case SDL_EVENT_MOUSE_WHEEL:
      wheel += event.wheel.y;
      break;
    case SDL_EVENT_PINCH_UPDATE:
      if (event.pinch.scale > 0) {
        wheel += std::log(event.pinch.scale) / std::log(notch_scale);
      }
      break;
    case SDL_EVENT_DROP_BEGIN:
    case SDL_EVENT_DROP_POSITION:
      drag_over = true;
      break;
    case SDL_EVENT_DROP_FILE:
      dropped.push_back(event.drop.data);
      break;
    case SDL_EVENT_DROP_COMPLETE:
      drop_complete = true;
      drag_over = false;
      break;
    default:
      break;
  }
}

int window_controller::next_char() {
  if (next_char_idx >= chars.size()) {
    return 0;
  }
  return chars[next_char_idx++];
}

point window_controller::get_mouse() const {
  if (!mouse_inside) {
    return {-1, -1};
  }
  return {static_cast<int>(mouse_x), static_cast<int>(mouse_y)};
}

vector<string> window_controller::take_dropped() {
  if (!drop_complete) {
    return {};
  }
  drop_complete = false;
  vector<string> files;
  files.swap(dropped);
  return files;
}
