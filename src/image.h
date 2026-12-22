#pragma once

#include <atomic>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "box.h"
#include "build_target.h"
#include "color.h"
#include "colorgen.h"

using std::ifstream;
using std::max;
using std::min;
using std::string;
using std::vector;

// rgba, top row first
struct image_data {
  int width = 0;
  int height = 0;
  std::unique_ptr<unsigned char, decltype(&std::free)> pixels = {nullptr, &std::free};
};

bool decode_image(const unsigned char* data, int size, image_data& result);

enum class IMAGE_LOAD {
  NONE,
  OPENED,
  FAILED,
};

struct image_placement {
  vec2 position;
  double scale;
  double default_scale;
};

class imageController {
 public:
  imageController()
      : image(),
        imageTex(),
        isLoaded(false),
        canMove(false),
        position({0, 0}),
        base({0, 0}),
        offset({0, 0}),
        scale(1),
        defaultScale(1),
        meanV(0),
        numColors(0),
        rawPixelData(),
        format(IMAGE_NONE) {};

  // reads an image in the background, the current one stays until it is ready
  void start_load(const string& path);
  // for the image of an MKI file
  void start_load(string bytes, int fmt, const image_placement& placement);
  // shows the image once it is ready, and reports the outcome for one started from a path
  IMAGE_LOAD update();
  // waits for an image that isn't ready
  void finish_load();
  bool is_loading() const { return pending != nullptr; }
  // path of the last image started
  const string& get_load_path() const { return load_path; }
  // also drops an image that isn't ready
  void unloadData();

  void render();
  void changeScale(double scaleOffset);

  void fitWidth();
  void fitHeight();

  vector<kMeansPoint> getRawData();
  double getMeanValue();
  int getNumColors();

  bool exists() const { return isLoaded; }
  bool movable() { return canMove; }

  int getX() { return position.x + offset.x; }
  int getY() { return position.y + offset.y; }
  int getWidth() { return isLoaded ? image.width * scale : -1; }
  int getHeight() { return isLoaded ? image.height * scale : -1; }

  void updatePosition();
  void updateBasePosition();
  void finalizePosition();

  friend class controller;

 private:
  // colors sampled from all over an image
  struct color_sample {
    vector<kMeansPoint> points;
    double mean_value = 0;
    int unique_count = 0;
  };
  static color_sample sample_colors(const image_data& data);

  // only the worker uses the results until done is set
  struct load_job {
    string bytes;
    int format = IMAGE_NONE;
    bool from_path = false;
    image_placement placement = {};

    bool readable = false;
    image_data image;
    color_sample colors;

    std::atomic<bool> done = false;
    std::thread worker;
  };
  static void decode(load_job& job);

  void cancel_load();
  void show(load_job& job);
  void clear_image();

  std::unique_ptr<load_job> pending;
  // not reported yet
  IMAGE_LOAD outcome = IMAGE_LOAD::NONE;
  string load_path;

  // only the size stays after the pixels are sent to the texture
  image_data image;
  texture imageTex;

  bool isLoaded;
  bool canMove;
  bool bypassScale = false;

  // must be floating-point for scale-in-place to work
  vec2 position;
  point base;
  point offset;
  double scale;
  double defaultScale;
  double meanV;
  int numColors;

  vector<kMeansPoint> rawPixelData;

  int format;
  // the image file, for saving
  string file_bytes;
};
