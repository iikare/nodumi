#include "image.h"

#include <stb_image.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_set>
#include <utility>

#include "define.h"
#include "enum.h"
#include "log.h"
#include "wrap.h"

using std::max;
using std::min;

namespace {

// position of a color sample in the image, from 0 to 1
pair<double, double> find_sample(int index) {
  // steps of the R2 sequence, which spreads any number of points evenly
  constexpr double step_x = 0.7548776662466927;
  constexpr double step_y = 0.5698402909980532;
  double whole = 0;
  return {std::modf(0.5 + index * step_x, &whole), std::modf(0.5 + index * step_y, &whole)};
}

}  // namespace

bool decode_image(const unsigned char* data, int size, image_data& result) {
  constexpr int channels = 4;
  result.pixels.reset(stbi_load_from_memory(data, size, &result.width, &result.height, nullptr, channels));
  if (result.pixels == nullptr) {
    logW(LL_WARN, "unable to read image:", stbi_failure_reason());
    return false;
  }
  return true;
}

void imageController::start_load(const string& path) {
  cancel_load();
  logW(LL_INFO, "load image:", path);
  load_path = path;

  pending = std::make_unique<load_job>();
  pending->from_path = true;
  pending->format = getExtension(path) == "png" ? IMAGE_PNG : IMAGE_JPG;
  pending->worker = std::thread([&job = *pending, path] {
    if (isValidPath(path, PATH_IMAGE)) {
      job.bytes = read_file(path);
      decode(job);
    }
    job.done = true;
  });
}

void imageController::start_load(string bytes, int fmt, const image_placement& placement) {
  cancel_load();
  if (!any_of(fmt, IMAGE_PNG, IMAGE_JPG)) {
    logW(LL_WARN, "wrong image format:", fmt);
    return;
  }

  pending = std::make_unique<load_job>();
  pending->bytes = std::move(bytes);
  pending->format = fmt;
  pending->placement = placement;
  pending->worker = std::thread([&job = *pending] {
    decode(job);
    job.done = true;
  });
}

void imageController::decode(load_job& job) {
  job.readable =
      decode_image(reinterpret_cast<const unsigned char*>(job.bytes.data()), job.bytes.size(), job.image);
  if (job.readable) {
    job.colors = sample_colors(job.image);
  }
}

IMAGE_LOAD imageController::update() {
  if (pending != nullptr && pending->done) {
    finish_load();
  }
  return std::exchange(outcome, IMAGE_LOAD::NONE);
}

void imageController::finish_load() {
  if (pending == nullptr) {
    return;
  }
  pending->worker.join();
  const std::unique_ptr<load_job> job = std::move(pending);
  if (job->readable) {
    show(*job);
  }
  if (job->from_path) {
    outcome = job->readable ? IMAGE_LOAD::OPENED : IMAGE_LOAD::FAILED;
  }
}

void imageController::cancel_load() {
  if (pending != nullptr) {
    pending->worker.join();
    pending.reset();
  }
}

void imageController::show(load_job& job) {
  clear_image();
  image = std::move(job.image);
  format = job.format;
  file_bytes = std::move(job.bytes);
  colors = std::move(job.colors.points);
  meanV = job.colors.mean_value;
  numColors = job.colors.unique_count;

  imageTex = ctr.gfx.load_texture(image.width, image.height, image.pixels.get());
  image.pixels.reset();
  isLoaded = true;

  // a damaged file can have any size
  constexpr double max_size = 1 << 24;
  const auto is_valid = [&](double value) {
    return value > 0 && value * max(image.width, image.height) < max_size;
  };
  if (!job.from_path && is_valid(job.placement.scale) && is_valid(job.placement.default_scale)) {
    position = job.placement.position;
    scale = job.placement.scale;
    defaultScale = job.placement.default_scale;
    return;
  }

  // find default scale
  if (image.width > ctr.getWidth() || image.height > ctr.getHeight()) {
    scale = 1.0 / max((double)image.width / ctr.getWidth(), (double)image.height / ctr.getHeight());
    defaultScale = scale;
  }
  ctr.renderSheet ? position = {0, static_cast<float>(ctr.topHeight)} : position = {0, 0};
}

void imageController::unloadData() {
  cancel_load();
  clear_image();
}

void imageController::clear_image() {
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
    colors.clear();

    format = IMAGE_NONE;
    file_bytes.clear();
  }
}

void imageController::render() {
  if (isLoaded) {
    // grows with the notes when rows are hidden above the window, from the top center of the note area
    const double note_height = ctr.getHeight() - ctr.barHeight;
    const double growth = note_height / (note_height - ctr.window.get_hidden_rows());
    const double middle = ctr.getWidth() / 2.0;
    const vec2 corner = {static_cast<float>(middle + (position.x + offset.x - middle) * growth),
                         static_cast<float>(ctr.barHeight + (position.y + offset.y - ctr.barHeight) * growth)};

    ctr.beginShaderMode("SH_LEVEL");
    drawTextureEx(imageTex, corner, scale * growth);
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

vector<palette_background> imageController::find_background(const colorRGB& paper,
                                                            const colorRGB& level) const {
  vector<palette_background> result;
  const double left = position.x + offset.x;
  const double top = position.y + offset.y;
  const double width = image.width * scale;
  const double height = image.height * scale;
  const double bottom = ctr.getHeight();
  for (size_t i = 0; i < colors.size(); i++) {
    const auto [ratio_x, ratio_y] = find_sample(i);
    const double x = left + ratio_x * width;
    const double y = top + ratio_y * height;
    if (x >= 0 && x < ctr.getWidth() && y >= ctr.topHeight && y < bottom) {
      const colorRGB& col = colors[i];
      result.push_back({{col.r * level.r, col.g * level.g, col.b * level.b}, true});
    }
  }

  // paper gets as many entries as its share of the screen
  const double shown_width = max(0.0, min<double>(ctr.getWidth(), left + width) - max(0.0, left));
  const double shown_height = max(0.0, min(bottom, top + height) - max<double>(ctr.topHeight, top));
  const double area = max(1.0, ctr.getWidth() * (bottom - ctr.topHeight));
  const double cover = min(1.0, shown_width * shown_height / area);
  if (result.empty() || cover < 0.01) {
    return {{paper, false}};
  }
  result.resize(result.size() / cover, {paper, false});
  return result;
}

imageController::color_sample imageController::sample_colors(const image_data& data) {
  constexpr int sample_count = 4096;

  color_sample result;
  result.points.reserve(sample_count);
  std::unordered_set<int> seen;
  seen.reserve(sample_count);

  for (int i = 0; i < sample_count; i++) {
    const auto [x, y] = find_sample(i);
    const int column = min(static_cast<int>(x * data.width), data.width - 1);
    const int row = min(static_cast<int>(y * data.height), data.height - 1);
    const unsigned char* pixel = data.pixels.get() + 4 * (static_cast<size_t>(row) * data.width + column);

    const colorRGB col = {(double)pixel[0], (double)pixel[1], (double)pixel[2]};
    result.mean_value += col.getHSV().v / sample_count;
    result.points.push_back(col);
    seen.insert(pixel[0] << 16 | pixel[1] << 8 | pixel[2]);
  }
  result.unique_count = seen.size();
  return result;
}
