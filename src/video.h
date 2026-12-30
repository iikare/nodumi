#pragma once

#include <SDL3/SDL.h>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "gfx.h"

using std::string;
using std::vector;

// sends frames to ffmpeg, which writes them to a video file
class video_export {
 public:
  static constexpr int default_fps = 60;

  // whether the NVIDIA encoder library is installed
  static bool has_gpu_encoder();

  // frames are the bottom left part of a target, at this size without an odd last column or row
  // use_gpu falls back to the CPU
  bool start(const string& path, int w, int h, int fps, bool use_gpu);
  // waits only when ffmpeg is several frames behind
  void add_frame(const render_target& target);
  // ends the video; file is completed in the background
  void finish();
  // reports the outcome once the file is complete
  void update();
  // waits until the file is complete
  void close();

  bool is_recording() const { return recording; }
  bool is_active() const { return process != nullptr; }
  bool has_failed() const { return failed; }

 private:
  void send_frame();
  void write_frames();

  string path;
  bool recording = false;

  // a frame in the format of the encoder
  render_target planes;
  int frame_height = 0;
  frame_reader reader;
  SDL_Process* process = nullptr;
  std::thread writer;

  // guards the queues and all_sent
  std::mutex lock;
  std::condition_variable frame_added;
  std::condition_variable frame_taken;
  std::deque<vector<unsigned char>> frames;
  // buffers to reuse
  vector<vector<unsigned char>> spare;
  bool all_sent = false;

  std::atomic<bool> failed = false;
  std::atomic<bool> done = false;
};
