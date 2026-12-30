#pragma once

#include <SDL3/SDL.h>

#include <string>
#include <vector>

#include "box.h"

using std::string;
using std::vector;

// the window, its gl context, frame timing, and the input that arrived since the last frame
class window_controller {
 public:
  // a hidden window ignores input and works without a display
  bool init(const string& title, int w, int h, bool hidden = false);
  void close();

  // shows the frame, waits for the next one, and reads its input
  void end_frame();

  SDL_Window* get_window() { return window; }
  int get_width() const { return width; }
  int get_height() const { return height; }
  void set_size(int w, int h);
  // borderless, at the size of the display the window is on
  void set_fullscreen(bool state);
  bool is_fullscreen() const;
  // some window managers end fullscreen when a dialog opens, so call these before and after one
  void hold_fullscreen();
  void restore_fullscreen();
  // whether the window is on its way back to fullscreen, for two seconds at most
  bool is_restoring() const { return restore_end != 0; }
  void set_icon(int w, int h, unsigned char* pixels);
  void set_title(const string& title);
  // waits until it is dismissed
  void show_error(const string& message);
  // whether the button named by action was chosen over cancelling
  bool ask(const string& question, const string& action);
  void limit_fps(bool state);
  // waits for input between frames, up to half a second
  void set_idle(bool state) { idle = state; }
  // ends the wait, from any thread
  void wake();
  // makes every frame count as this many seconds, 0 for real time
  void set_fixed_step(double seconds) { fixed_step = seconds; }
  // ignores input except Esc and closing, and holds the size the program sees
  void lock_input(bool state);
  // adds rows above the window to the size the program sees, while input is locked
  void set_hidden_rows(int rows);
  int get_hidden_rows() const { return hidden_rows; }
  void set_cursor(SDL_SystemCursor shape);

  // how much one notch zooms the notes; 2 notches or 6 fine ones double it, which keeps scrolling even
  static constexpr double notch_scale = 1.4142135623730951;
  static constexpr double fine_notch_scale = 1.122462048309373;

  bool should_close() const { return close_requested; }
  bool is_resized() const { return resized; }

  // seconds
  double get_time() const { return SDL_GetTicksNS() / static_cast<double>(SDL_NS_PER_SECOND); }
  double get_frame_time() const { return fixed_step > 0 ? fixed_step : frame_time; }
  double get_time_since_input() const;
  int get_fps() const { return fps; }

  // pressed only in the frame the key went down, without repeats
  bool is_key_pressed(SDL_Scancode key) const { return keys_pressed[key]; }
  bool is_key_down(SDL_Scancode key) const { return keys_down[key]; }
  // presses since the last frame, with the repeats of a held key
  int count_key_presses(SDL_Scancode key) const { return key_presses[key]; }
  // next typed character, 0 if none are left
  int next_char();

  bool is_button_pressed(int button) const { return buttons_pressed & SDL_BUTTON_MASK(button); }
  bool is_button_released(int button) const { return buttons_released & SDL_BUTTON_MASK(button); }
  bool is_button_down(int button) const { return buttons_down & SDL_BUTTON_MASK(button); }
  // notches scrolled, in fractions on a touchpad, where a pinch counts too
  float get_wheel() const { return wheel; }
  // off screen while the pointer is outside or the window is unfocused
  point get_mouse() const;

  bool is_drag_over() const { return drag_over; }
  // files of a finished drop, once
  vector<string> take_dropped();

 private:
  void read_events();
  void handle_event(const SDL_Event& event);
  void update_refresh_rate();
  void count_frame();
  double find_steady_time(double measured);
  void drop_input();
  void resize_to(int w, int h);
  void update_restore();

  SDL_Window* window = nullptr;
  SDL_GLContext context = nullptr;
  SDL_Cursor* cursors[SDL_SYSTEM_CURSOR_COUNT] = {};
  SDL_SystemCursor cursor = SDL_SYSTEM_CURSOR_DEFAULT;

  int width = 0;
  int height = 0;
  int hidden_rows = 0;
  bool resized = false;
  bool mouse_inside = false;
  bool close_requested = false;

  bool fps_limited = true;
  bool idle = false;
  bool input_locked = false;
  bool fullscreen_held = false;
  bool restore_requested = false;
  // 0 when not restoring
  Uint64 restore_end = 0;
  double fixed_step = 0;
  Uint64 last_input = 0;
  Uint64 frame_ns = 0;
  Uint64 frame_start = 0;
  double frame_time = 0;
  // seconds measured but not yet given out as frame time
  double time_debt = 0;
  int fps = 0;
  int fps_frames = 0;
  double fps_seconds = 0;

  bool keys_pressed[SDL_SCANCODE_COUNT] = {};
  bool keys_down[SDL_SCANCODE_COUNT] = {};
  int key_presses[SDL_SCANCODE_COUNT] = {};
  vector<int> chars;
  unsigned int next_char_idx = 0;

  SDL_MouseButtonFlags buttons_pressed = 0;
  SDL_MouseButtonFlags buttons_released = 0;
  SDL_MouseButtonFlags buttons_down = 0;
  float wheel = 0;
  float mouse_x = 0;
  float mouse_y = 0;

  vector<string> dropped;
  bool drop_complete = false;
  bool drag_over = false;
};
