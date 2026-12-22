#pragma once

#include <SDL3/SDL.h>

#include <mutex>
#include <string>

using std::string;

class ioController {
 public:
  ioController() = delete;
  // pattern lists extensions, separated by semicolons
  ioController(SDL_FileDialogType type, const char* name, const char* pattern)
      : type(type), filter{name, pattern} {}

  // the answer turns pending in a later update
  void dialog(const string& file_name = "");
  // takes over the path once a dialog is answered
  void update();
  void reset();
  void resetPending();
  void setPending(const string& path);
  void setPath(const string& path);

  bool is_open() const { return dialog_open; }
  bool pending() const { return pending_item; }
  string getPath() const { return path; }

 private:
  // can be called from another thread
  static void SDLCALL on_result(void* userdata, const char* const* files, int filter);

  SDL_FileDialogType type;
  SDL_DialogFileFilter filter;

  bool pending_item = false;
  string path;
  string working_dir;

  bool dialog_open = false;

  // guards what on_result writes
  std::mutex lock;
  bool answered = false;
  string result;
  string error;
};
