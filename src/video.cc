#include "video.h"

#include "define.h"
#include "log.h"
#include "wrap.h"

#if defined(TARGET_WIN)
  #include <windows.h>
#else
  #include <fcntl.h>
#endif

namespace {

constexpr unsigned int max_queued = 4;

// SDL opens the pipe as non-blocking and small
void prepare_pipe(SDL_IOStream* stream) {
  const SDL_PropertiesID props = SDL_GetIOProperties(stream);
#if defined(TARGET_WIN)
  HANDLE handle = SDL_GetPointerProperty(props, SDL_PROP_IOSTREAM_WINDOWS_HANDLE_POINTER, nullptr);
  DWORD mode = PIPE_WAIT;
  SetNamedPipeHandleState(handle, &mode, nullptr, nullptr);
#else
  const int fd = SDL_GetNumberProperty(props, SDL_PROP_IOSTREAM_FILE_DESCRIPTOR_NUMBER, -1);
  fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) & ~O_NONBLOCK);
  constexpr int pipe_size = 1 << 20;
  fcntl(fd, F_SETPIPE_SZ, pipe_size);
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

// tries the encoder on one frame of this size
bool try_gpu_encoder(int w, int h) {
  const string source = "color=size=" + std::to_string(w) + "x" + std::to_string(h);
  const char* args[] = {"ffmpeg", "-loglevel", "quiet",      "-f", "lavfi", "-i", source.c_str(), "-frames:v",
                        "1",      "-c:v",      "h264_nvenc", "-f", "null",  "-",  nullptr};
  SDL_Process* probe = SDL_CreateProcess(args, false);
  if (probe == nullptr) {
    return false;
  }
  int exit_code = -1;
  SDL_WaitProcess(probe, true, &exit_code);
  SDL_DestroyProcess(probe);
  return exit_code == 0;
}

}  // namespace

bool video_export::has_gpu_encoder() {
  static const bool found = [] {
#ifdef __WIN32
    SDL_SharedObject* library = SDL_LoadObject("nvEncodeAPI64.dll");
#else
    SDL_SharedObject* library = SDL_LoadObject("libnvidia-encode.so.1");
#endif
    if (library == nullptr) {
      return false;
    }
    SDL_UnloadObject(library);
    return true;
  }();
  return found;
}

bool video_export::start(const string& path, int w, int h, int fps, bool use_gpu) {
  if (is_active()) {
    logW(LL_WARN, "previous video is still being written:", this->path);
    return false;
  }

  // both have to be even
  const int width = w / 2 * 2;
  const int height = h / 2 * 2;
  const string size = std::to_string(width) + "x" + std::to_string(height);
  const string rate = std::to_string(fps);
  use_gpu = use_gpu && has_gpu_encoder();
  if (use_gpu && !try_gpu_encoder(width, height)) {
    logW(LL_WARN, "unable to encode video with the GPU, using the CPU");
    use_gpu = false;
  }
  // clang-format off
  vector<const char*> args = {
      "ffmpeg", "-y", "-loglevel", "error",
      "-f", "rawvideo", "-pixel_format", "nv12", "-video_size", size.c_str(), "-framerate", rate.c_str(), "-i", "pipe:0",
      // colors are converted again unless each frame is tagged
      "-vf", "setparams=range=tv:colorspace=bt709:color_primaries=bt709:color_trc=bt709"};
  const vector<const char*> cpu_args = {"-c:v", "libx264", "-crf", "18"};
  // quality similar to cpu_args
  const vector<const char*> gpu_args = {
      "-c:v", "h264_nvenc", "-preset", "p5", "-tune", "hq", "-rc", "vbr", "-cq", "23", "-b:v", "0",
      "-spatial-aq", "1", "-bf", "3"};
  const vector<const char*> output_args = {
      "-movflags", "+faststart", path.c_str(), nullptr};
  // clang-format on
  args.insert(args.end(), use_gpu ? gpu_args.begin() : cpu_args.begin(),
              use_gpu ? gpu_args.end() : cpu_args.end());
  args.insert(args.end(), output_args.begin(), output_args.end());

  const SDL_PropertiesID props = SDL_CreateProperties();
  SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, args.data());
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
  // chroma has half the rows of luma
  planes = ctr.gfx.load_byte_target(width, height / 2 * 3);
  frame_height = h;
  reader.init(planes.tex.width, planes.tex.height);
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

  const vec2 size = {static_cast<float>(planes.tex.width), static_cast<float>(planes.tex.height / 3 * 2)};
  ctr.setShaderValue("SH_VIDEO", "size", size);
  ctr.setShaderValue("SH_VIDEO", "top", static_cast<float>(frame_height));
  ctr.pushTextureMode("FB_VIDEO", &planes);
  ctr.gfx.begin_replace_blend();
  ctr.beginShaderMode("SH_VIDEO");
  draw_target(target, {0, 0}, planes.tex.width, planes.tex.height);
  ctr.endShaderMode();
  ctr.gfx.end_blend();
  ctr.popTextureMode();
  reader.queue(planes);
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
  ctr.gfx.unload_target(planes);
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
  prepare_pipe(input);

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

    // the queue is emptied even after a failure; the main thread may be waiting for room in it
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
