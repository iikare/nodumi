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
#include "enum.h"
#include "palette.h"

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
  // size of the window it was placed in, and where the notes started
  point window = {0, 0};
  int top = 0;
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
        colors(),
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
  // in the middle below sheet music, either covering the area or as a whole
  void fit_window(bool cover);
  void show_own_size();
  // moves one edge to the same edge of the area below sheet music, or the image to its middle
  void align(IMAGE_ALIGN side);
  // at a scale of its own size, with the top left corner at a place in the window
  void place(double scale, const point& corner);
  // for a new window size, keeps the same part of the image behind the notes
  void follow_window();
  // for when sheet music is shown or hidden, which leaves the image where it is
  void follow_bars();

  // colors sampled evenly from the whole image
  const vector<colorRGB>& get_colors() const { return colors; }
  // what is behind the notes, with the image darkened to a brightness and paper where it doesn't reach
  // shown_colors has a color for each of get_colors
  vector<palette_background> find_background(const vector<colorRGB>& shown_colors, const colorRGB& paper,
                                             double brightness) const;

  bool exists() const { return isLoaded; }
  bool movable() { return canMove; }

  point get_own_size() const { return {image.width, image.height}; }
  double get_scale() const { return scale; }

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
    vector<colorRGB> points;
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

  // where the image can be seen
  rect find_area() const;
  void place_in_middle(double new_scale);
  void cancel_load();
  void show(load_job& job);
  // to be called after each change made to the placement
  void keep_place();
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
  // as last set, other window sizes are worked out from it
  image_placement placed = {};
  double meanV;
  int numColors;

  vector<colorRGB> colors;

  int format;
  // the image file, for saving
  string file_bytes;
};
