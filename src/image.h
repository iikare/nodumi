#pragma once

#include <string>
#include <vector>

#include "box.h"
#include "build_target.h"
#include "color.h"
#include "colorgen.h"

using std::ifstream;
using std::max;
using std::min;
using std::string;
using std::stringstream;
using std::vector;

// rgba, top row first
struct image_data {
  int width = 0;
  int height = 0;
  vector<unsigned char> pixels;
};

bool decode_image(const unsigned char* data, int size, image_data& result);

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
        format(IMAGE_NONE),
        buf() {};

  // false if it can't be read, which leaves the current image in place
  bool load(const string& path);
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
  void createRawData();
  bool load(const string& bytes, int fmt);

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
  stringstream buf;
};
