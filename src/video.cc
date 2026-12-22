#include "video.h"

#include "log.h"

#if defined(TARGET_WIN)
  #include <windows.h>
#else
  #include <fcntl.h>
#endif

namespace {

constexpr unsigned int max_queued = 4;

// SDL opens the pipe non-blocking, which would need polling for each part of a frame
void set_blocking(SDL_IOStream* stream) {
  const SDL_PropertiesID props = SDL_GetIOProperties(stream);
#if defined(TARGET_WIN)
  HANDLE handle = SDL_GetPointerProperty(props, SDL_PROP_IOSTREAM_WINDOWS_HANDLE_POINTER, nullptr);
  DWORD mode = PIPE_WAIT;
  SetNamedPipeHandleState(handle, &mode, nullptr, nullptr);
#else
  const int fd = SDL_GetNumberProperty(props, SDL_PROP_IOSTREAM_FILE_DESCRIPTOR_NUMBER, -1);
  fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) & ~O_NONBLOCK);
#endif
}

bool write_all(SDL_IOStream* stream, const vector<unsigned char>& data) {
  size_t sent = 0;
  while (sent < data.size()) {
    const size_t written = SDL_WriteIO(stream, data.data() + sent, data.size() - sent);
    if (written == 0 && SDL_GetIOStatus(stream) != SDL_IO_STATUS_NOT_READY) {
      return false;
    }
    sent += written;
  }
  return true;
}

}  // namespace

bool video_export::start(const string& path, int w, int h) {
  if (is_active()) {
    logW(LL_WARN, "previous video is still being written:", this->path);
    return false;
  }

  const string size = std::to_string(w) + "x" + std::to_string(h);
  const string rate = std::to_string(fps);
  // rows arrive bottom up, and yuv420p needs even sizes
  const string filter =
      "vflip,crop=trunc(iw/2)*2:trunc(ih/2)*2,scale=out_color_matrix=bt709:out_range=tv,format=yuv420p";
  // clang-format off
  const char* args[] = {
      "ffmpeg", "-y", "-loglevel", "error",
      "-f", "rawvideo", "-pixel_format", "rgb0", "-video_size", size.c_str(), "-framerate", rate.c_str(), "-i", "pipe:0",
      "-vf", filter.c_str(), "-c:v", "libx264", "-crf", "18",
      "-colorspace", "bt709", "-color_primaries", "bt709", "-color_trc", "bt709",
      "-movflags", "+faststart", path.c_str(), nullptr};
  // clang-format on

  const SDL_PropertiesID props = SDL_CreateProperties();
  SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, args);
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_APP);
  process = SDL_CreateProcessWithProperties(props);
  SDL_DestroyProperties(props);
  if (process == nullptr) {
    logW(LL_WARN, "unable to start ffmpeg, which video export needs:", SDL_GetError());
    return false;
  }

  this->path = path;
  all_sent = false;
  failed = false;
  done = false;
  recording = true;
  reader.init(w, h);
  writer = std::thread(&video_export::write_frames, this);
  logW(LL_INFO, "export video:", path);
  return true;
}

void video_export::add_frame(const render_target& target) {
  if (!recording) {
    return;
  }
  if (reader.is_full()) {
    send_frame();
  }
  reader.queue(target);
}

void video_export::send_frame() {
  vector<unsigned char> frame;
  {
    std::unique_lock<std::mutex> guard(lock);
    frame_taken.wait(guard, [&] { return frames.size() < max_queued; });
    if (!spare.empty()) {
      frame.swap(spare.back());
      spare.pop_back();
    }
  }
  reader.take(frame);
  {
    std::lock_guard<std::mutex> guard(lock);
    frames.push_back(std::move(frame));
  }
  frame_added.notify_one();
}

void video_export::finish() {
  if (!recording) {
    return;
  }
  recording = false;
  while (!reader.is_empty()) {
    send_frame();
  }
  reader.unload();
  {
    std::lock_guard<std::mutex> guard(lock);
    all_sent = true;
  }
  frame_added.notify_one();
}

void video_export::update() {
  if (!is_active() || !done) {
    return;
  }
  writer.join();
  SDL_DestroyProcess(process);
  process = nullptr;
  spare.clear();
  if (failed) {
    logW(LL_WARN, "unable to write video:", path);
  }
  else {
    logW(LL_INFO, "video complete:", path);
  }
}

void video_export::close() {
  finish();
  while (is_active()) {
    SDL_Delay(1);
    update();
  }
}

void video_export::write_frames() {
  SDL_IOStream* input = SDL_GetProcessInput(process);
  set_blocking(input);

  while (true) {
    vector<unsigned char> frame;
    {
      std::unique_lock<std::mutex> guard(lock);
      frame_added.wait(guard, [&] { return !frames.empty() || all_sent; });
      if (frames.empty()) {
        break;
      }
      frame = std::move(frames.front());
      frames.pop_front();
    }
    frame_taken.notify_one();

    // after a failure the queue is still emptied, as the main thread may be waiting for room in it
    if (!failed && !write_all(input, frame)) {
      failed = true;
    }
    std::lock_guard<std::mutex> guard(lock);
    spare.push_back(std::move(frame));
  }

  // ffmpeg completes the file once its input ends
  SDL_CloseIO(input);
  int exit_code = 0;
  if (!SDL_WaitProcess(process, true, &exit_code) || exit_code != 0) {
    failed = true;
  }
  // SDL only frees its error text in threads it started
  SDL_CleanupTLS();
  done = true;
}
