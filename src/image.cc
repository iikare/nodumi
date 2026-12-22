#include "image.h"

#include <stb_image.h>
#include <stb_image_write.h>

#include <algorithm>
#include <cstring>

#include "define.h"
#include "enum.h"
#include "log.h"
#include "wrap.h"

using std::max;
using std::min;

bool decode_image(const unsigned char* data, int size, image_data& result) {
  constexpr int channels = 4;
  unsigned char* pixels = stbi_load_from_memory(data, size, &result.width, &result.height, nullptr, channels);
  if (pixels == nullptr) {
    logW(LL_WARN, "unable to read image:", stbi_failure_reason());
    return false;
  }
  result.pixels.assign(pixels, pixels + result.width * result.height * channels);
  stbi_image_free(pixels);
  return true;
}

bool save_png(const string& path, int width, int height, const vector<unsigned char>& pixels) {
  constexpr int channels = 3;
  return stbi_write_png(path.c_str(), width, height, channels, pixels.data(), width * channels) != 0;
}

void imageController::load(const string& path) {
  logW(LL_INFO, "load image:", path);

  unloadData();

  if (!isValidPath(path, PATH_IMAGE)) {
    logW(LL_WARN, "invalid path:", path);
    return;
  }

  // file is known to work
  ifstream imageData(path, std::ios::binary);

  string ext = getExtension(path);

  if (any_of(ext, "jpg", "jpeg")) {
    format = IMAGE_JPG;
  }
  else if (ext == "png") {
    format = IMAGE_PNG;
  }
  else {
    logW(LL_WARN, "unknown format", ext);
    format = IMAGE_NONE;
  }

  buf.str("");
  buf.clear();
  buf << imageData.rdbuf();
  imageData.close();

  process();
}

void imageController::load(stringstream& byteData, int fmt) {
  unloadData();

  buf.str("");
  buf.clear();
  buf.write(byteData.str().c_str(), byteData.str().size());

  switch (fmt) {
    case IMAGE_PNG:
    case IMAGE_JPG:
      format = fmt;
      break;
    default:
      logW(LL_WARN, "wrong image format:", fmt);
      return;
  }

  process();
}

void imageController::process() {
  const string bytes = buf.str();
  if (!decode_image(reinterpret_cast<const unsigned char*>(bytes.data()), bytes.size(), image)) {
    format = IMAGE_NONE;
    buf.str("");
    return;
  }

  // find default scale
  if (image.width > ctr.getWidth() || image.height > ctr.getHeight()) {
    scale = 1.0 / max((double)image.width / ctr.getWidth(), (double)image.height / ctr.getHeight());
    defaultScale = scale;
  }

  meanV = 0;
  numColors = 0;

  ctr.renderSheet ? position = {0, static_cast<float>(ctr.topHeight)} : position = {0, 0};

  imageTex = ctr.gfx.load_texture(image.width, image.height, image.pixels.data());

  isLoaded = true;

  createRawData();
}

void imageController::unloadData() {
  if (isLoaded) {
    image = {};
    ctr.gfx.unload_texture(imageTex);

    position = {0, 0};
    offset = {0, 0};
    base = {0, 0};
    scale = 1;
    defaultScale = 1;

    meanV = 0;
    numColors = 0;

    isLoaded = false;
    rawPixelData.clear();

    format = IMAGE_NONE;
    buf.str("");
    buf.clear();
  }
}

void imageController::render() {
  if (isLoaded) {
    ctr.beginShaderMode("SH_LEVEL");
    drawTextureEx(imageTex, vec2{(float)position.x + (float)offset.x, (float)position.y + (float)offset.y},
                  scale);
    ctr.endShaderMode();
  }
}

void imageController::updatePosition() {
  if (canMove) {
    double xBounds = min(max(0, getMousePosition().x), ctr.getWidth());
    double yBounds = min(max(ctr.topHeight, getMousePosition().y), ctr.getHeight());

    offset.x = xBounds - base.x;
    offset.y = yBounds - base.y;

    // offset.x = min(max(0, (int)getMousePosition().x - base.x),
    // ctr.getWidth()); offset.y = min(max(ctr.barHeight,
    // (int)getMousePosition().y - base.y), ctr.getHeight());
  }
}

void imageController::updateBasePosition() {
  canMove = true;

  base.x = getMousePosition().x;
  base.y = getMousePosition().y;
}

void imageController::finalizePosition() {
  if (canMove) {
    canMove = false;
    position.x += offset.x;
    position.y += offset.y;
    offset = {0, 0};
  }
}

void imageController::fitWidth() {
  bypassScale = true;
  double newScale = static_cast<double>(ctr.getWidth()) / getWidth();
  changeScale(newScale);
  position.x = 0;
}

void imageController::fitHeight() {
  bypassScale = true;
  double newScale = static_cast<double>(ctr.getHeight() - ctr.barHeight) / getHeight();
  changeScale(newScale);
  position.y = ctr.barHeight;
}

void imageController::changeScale(double scaleOffset) {
  double oldScale = scale;
  double oldWidth = getWidth();
  double oldHeight = getHeight();

  if (bypassScale) {
    bypassScale = false;
    scale = scale * scaleOffset;
  }
  else {
    scale = min(max(0.1 * defaultScale, scale + scaleOffset * scale / defaultScale), 10.0 * defaultScale);
  }

  double diffScale = scale - oldScale;

  double expX = diffScale * image.width;
  double expY = diffScale * image.height;
  double ratioX = (ctr.getMouseX() - position.x) / oldWidth;
  double ratioY = (ctr.getMouseY() - position.y) / oldHeight;

  // logQ("xy", ratioX, ratioY, expX, expY);

  // if (isKeyDown(SDL_SCANCODE_F)) {scale = oldScale; }
  // else {
  position.x -= ratioX * expX;
  position.y -= ratioY * expY;
  //}
}

vector<kMeansPoint> imageController::getRawData() { return rawPixelData; }

void imageController::createRawData() {
  rawPixelData.clear();

  // a small copy of nearest pixels is enough for the colors
  constexpr int baseWidth = 100;
  const int copy_height = baseWidth * (double)image.width / image.height;
  const auto nearest = [](int pos, int size, int copy_size) {
    const int64_t step = (static_cast<int64_t>(size) << 16) / copy_size + 1;
    return min(static_cast<int>(pos * step >> 16), size - 1);
  };

  vector<colorRGB> uniqueColors;

  auto exitCond = [&] {
    meanV /= (baseWidth * copy_height);
    numColors = uniqueColors.size();
    // logQ("numC", numColors);
  };

  if (isLoaded) {
    // use original image values to prevent effects from scaling
    for (int x = 0; x < baseWidth; ++x) {
      for (int y = 0; y < copy_height; ++y) {
        if (uniqueColors.size() >= MAX_UNIQUE_COLORS) {
          exitCond();
          return;
        }
        const int source_x = nearest(x, image.width, baseWidth);
        const int source_y = nearest(y, image.height, copy_height);
        const unsigned char* pixel =
            &image.pixels[4 * (static_cast<size_t>(source_y) * image.width + source_x)];
        const colorRGB tmpColor = {(double)pixel[0], (double)pixel[1], (double)pixel[2]};
        meanV += tmpColor.getHSV().v;
        rawPixelData.push_back(kMeansPoint(tmpColor));

        if (uniqueColors.size() < MAX_UNIQUE_COLORS &&
            find(uniqueColors.begin(), uniqueColors.end(), tmpColor) == uniqueColors.end()) {
          uniqueColors.push_back(tmpColor);
        }
      }
    }
  }

  exitCond();
}

double imageController::getMeanValue() { return meanV; }

int imageController::getNumColors() { return numColors; }
