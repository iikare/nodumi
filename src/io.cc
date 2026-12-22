#include "io.h"

#include "define.h"

void ioController::dialog(const string& file_name) {
  if (ctr.is_dialog_open()) {
    return;
  }
  dialog_open = true;
  ctr.window.hold_fullscreen();

  if (working_dir.empty()) {
    char* cwd = SDL_GetCurrentDirectory();
    working_dir = cwd == nullptr ? "" : cwd;
    SDL_free(cwd);
  }
  const string location_str = working_dir + file_name;
  const char* location = location_str.empty() ? nullptr : location_str.c_str();
  if (type == SDL_FILEDIALOG_SAVEFILE) {
    SDL_ShowSaveFileDialog(on_result, this, ctr.window.get_window(), &filter, 1, location);
  }
  else {
    SDL_ShowOpenFileDialog(on_result, this, ctr.window.get_window(), &filter, 1, location, false);
  }
}

void SDLCALL ioController::on_result(void* userdata, const char* const* files, int) {
  ioController* self = static_cast<ioController*>(userdata);
  std::lock_guard<std::mutex> guard(self->lock);

  // null list is an error, empty list is a cancelled dialog
  self->error = files == nullptr ? SDL_GetError() : "";
  self->result = files != nullptr && files[0] != nullptr ? files[0] : "";
  self->answered = true;
  ctr.window.wake();
}

void ioController::update() {
  std::lock_guard<std::mutex> guard(lock);
  if (!answered) {
    return;
  }
  answered = false;
  dialog_open = false;
  ctr.window.restore_fullscreen();

  if (!error.empty()) {
    logW(LL_WARN, "unable to open file dialog:", error);
  }
  if (!result.empty()) {
    // the trailing slash marks it as a folder
    working_dir = getDirectory(result) + "/";
    setPending(result);
  }
}

void ioController::reset() {
  path = "";
  pending_item = false;
}

void ioController::resetPending() { pending_item = false; }

void ioController::setPending(const string& path) {
  setPath(path);
  pending_item = true;
}

void ioController::setPath(const string& path) { this->path = path; }
