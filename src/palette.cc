#include "palette.h"

#include <algorithm>
#include <cmath>

#include "define.h"
#include "wrap.h"

using std::max;
using std::min;

namespace {

// below this, a color passes for grey
constexpr double min_chroma = 10;

double find_chroma(const colorLAB& col) { return std::hypot(col.a, col.b); }

double find_hue(const colorLAB& col) { return std::atan2(col.b, col.a); }

double find_hue_gap(double hue_a, double hue_b) { return std::abs(std::remainder(hue_a - hue_b, 2 * M_PI)); }

// lightness counts more than color, as it does for the eye on something as small as a note
double find_contrast(const colorLAB& a, const colorLAB& b) {
  const double l = a.l - b.l;
  const double color_a = a.a - b.a;
  const double color_b = a.b - b.b;
  return std::sqrt(l * l + 0.2 * (color_a * color_a + color_b * color_b));
}

bool is_displayable(const colorLAB& col) {
  const colorRGB rgb(col);
  const auto in_range = [](double value) { return value > -0.5 && value < 255.5; };
  return in_range(rgb.r) && in_range(rgb.g) && in_range(rgb.b);
}

colorRGB to_rgb(const colorLAB& col) {
  const colorRGB rgb(col);
  const auto limit = [](double value) { return std::clamp(value, 0.0, 255.0); };
  return {limit(rgb.r), limit(rgb.g), limit(rgb.b)};
}

}  // namespace

image_palette::image_palette(const vector<colorRGB>& image, vector<palette_background> background,
                             double min_brightness)
    : rng(std::random_device{}()), background(std::move(background)) {
  constexpr size_t max_points = 512;
  std::ranges::shuffle(this->background, rng);
  this->background.resize(min(this->background.size(), max_points));
  find_groups(image);

  double best_score = -1;
  const auto try_notes = [&](bool light, double level) {
    vector<shade> found = make_note_shades(light);
    vector<double> readable;
    for (const shade& s : found) {
      readable.push_back(s.readability);
    }
    std::ranges::sort(readable);
    const double typical = readable[readable.size() / 2];
    const double near_best = readable[readable.size() * 9 / 10];
    // darkening has to be worth it
    const double score = (typical + near_best) / 2 - 0.15 * (1 - level);
    if (score > best_score) {
      best_score = score;
      brightness = level;
      light_notes = light;
      shades = std::move(found);
    }
  };

  for (const double level : {1.0, 0.9, 0.8, 0.7}) {
    if (level < 1 && level < min_brightness) {
      break;
    }
    set_brightness(level);
    try_notes(true, level);
    if (level == 1) {
      try_notes(false, level);
    }
  }
  set_brightness(brightness);
}

void image_palette::find_groups(const vector<colorRGB>& image) {
  constexpr int max_points = 1024;
  constexpr int group_count = 16;
  constexpr int iterations = 8;

  vector<colorLAB> points;
  const int stride = max(1, static_cast<int>(image.size()) / max_points);
  for (size_t i = 0; i < image.size(); i += stride) {
    points.push_back(colorLAB(image[i]));
  }
  if (points.empty()) {
    points.push_back(colorLAB(50, 0, 0));
  }

  // k-means++, where centers start far apart
  vector<colorLAB> centers = {points[rng() % points.size()]};
  vector<double> distance(points.size(), 1e9);
  while (centers.size() < group_count) {
    double total = 0;
    for (size_t i = 0; i < points.size(); i++) {
      const double gap = deltaE(points[i], centers.back());
      distance[i] = min(distance[i], gap * gap);
      total += distance[i];
    }
    if (total <= 0) {
      break;
    }
    double target = std::uniform_real_distribution<double>(0, total)(rng);
    size_t next = 0;
    while (next + 1 < points.size() && target >= distance[next]) {
      target -= distance[next];
      next++;
    }
    centers.push_back(points[next]);
  }

  vector<int> sizes;
  for (int it = 0; it < iterations; it++) {
    vector<colorLAB> sums(centers.size());
    sizes.assign(centers.size(), 0);
    for (const colorLAB& point : points) {
      const auto nearest = std::ranges::min_element(
          centers, {}, [&](const colorLAB& center) { return static_cast<double>(deltaE(point, center)); });
      const int index = nearest - centers.begin();
      sums[index].l += point.l;
      sums[index].a += point.a;
      sums[index].b += point.b;
      sizes[index]++;
    }
    for (size_t i = 0; i < centers.size(); i++) {
      if (sizes[i] > 0) {
        centers[i] = colorLAB(sums[i].l / sizes[i], sums[i].a / sizes[i], sums[i].b / sizes[i]);
      }
    }
  }

  // hues that color only a few spots of the image are left out
  constexpr double min_cover = 0.09;
  constexpr double max_hue_gap = 15 * M_PI / 180;
  for (size_t i = 0; i < centers.size(); i++) {
    if (sizes[i] == 0) {
      continue;
    }
    colorLAB center = centers[i];
    if (find_chroma(center) < min_chroma) {
      // a faint tint would stand out at another lightness
      center.a *= 0.4;
      center.b *= 0.4;
    }
    else {
      const double hue = find_hue(center);
      const int cover = std::ranges::count_if(points, [&](const colorLAB& point) {
        return find_chroma(point) > min_chroma && find_hue_gap(find_hue(point), hue) < max_hue_gap;
      });
      if (cover < min_cover * points.size()) {
        continue;
      }
    }
    groups.push_back({center, static_cast<double>(sizes[i]) / points.size()});
  }
  if (groups.empty()) {
    groups.push_back({colorLAB(50, 0, 0), 1});
  }
}

void image_palette::set_brightness(double level) {
  behind.clear();
  for (const auto& [color, from_image] : background) {
    const double scale = from_image ? level : 1;
    behind.push_back(colorLAB(colorRGB(color.r * scale, color.g * scale, color.b * scale)));
  }
}

double image_palette::find_readability(const colorLAB& col) const {
  if (behind.empty()) {
    return 1;
  }
  // more contrast than this doesn't help
  constexpr double full_contrast = 40;
  vector<double> contrasts;
  double sum = 0;
  for (const colorLAB& other : behind) {
    contrasts.push_back(min(find_contrast(col, other) / full_contrast, 1.0));
    sum += contrasts.back();
  }
  // half of it is for the tenth of the background it is hardest to read on
  const auto low = contrasts.begin() + contrasts.size() / 10;
  std::nth_element(contrasts.begin(), low, contrasts.end());
  return 0.5 * sum / contrasts.size() + 0.5 * *low;
}

vector<image_palette::shade> image_palette::make_shades(int group, double first_l, double last_l,
                                                        const vector<double>& chroma_scales) const {
  constexpr double step = 4;
  const colorLAB& base = groups[group].color;
  const bool grey = find_chroma(base) < min_chroma;

  double max_weight = 0;
  for (const hue_group& g : groups) {
    max_weight = max(max_weight, g.weight);
  }

  vector<shade> result;
  for (double l = first_l; l <= last_l; l += step) {
    for (const double scale : chroma_scales) {
      if (grey && scale != 1) {
        continue;
      }
      colorLAB col(l, base.a * scale, base.b * scale);
      for (int i = 0; i < 60 && !is_displayable(col); i++) {
        col.a *= 0.95;
        col.b *= 0.95;
      }
      const double likeness =
          0.3 * std::sqrt(groups[group].weight / max_weight) - 0.3 * std::abs(base.l - l) / 50;
      result.push_back({col, group, find_readability(col), likeness});
    }
  }
  return result;
}

vector<image_palette::shade> image_palette::make_note_shades(bool light) const {
  vector<shade> result;
  for (size_t group = 0; group < groups.size(); group++) {
    // leaves room for sounding notes to be brighter
    const auto found = make_shades(group, light ? 58 : 14, light ? 90 : 46, {0.6, 1.0, 1.3});
    result.insert(result.end(), found.begin(), found.end());
  }
  return result;
}

vector<image_palette::shade> image_palette::pick_shades(int n) {
  const double wanted_gap = n <= 3 ? 18 : n <= 5 ? 14 : 9;
  double best_readability = 0;
  std::uniform_real_distribution<double> jitter(0, 0.1);
  vector<double> appeal;
  for (const shade& s : shades) {
    best_readability = max(best_readability, s.readability);
    appeal.push_back(0.5 * s.readability + s.likeness + jitter(rng));
  }

  vector<shade> picked;
  // less readable ones are only let in when the colors would be too similar
  for (const double min_ratio : {0.9, 0.84, 0.78, 0.72, 0.66, 0.6}) {
    picked.clear();
    double smallest_gap = 1e9;
    vector<double> gaps(shades.size(), 1e9);
    while (static_cast<int>(picked.size()) < n) {
      int best = -1;
      double best_value = -1e9;
      for (size_t i = 0; i < shades.size(); i++) {
        if (shades[i].readability < min_ratio * best_readability) {
          continue;
        }
        const double value = 2 * min(gaps[i] / 25, 1.0) + appeal[i];
        if (value > best_value) {
          best_value = value;
          best = i;
        }
      }
      if (!picked.empty()) {
        smallest_gap = min(smallest_gap, gaps[best]);
      }
      picked.push_back(shades[best]);
      for (size_t i = 0; i < shades.size(); i++) {
        gaps[i] = min(gaps[i], static_cast<double>(deltaE(shades[i].color, picked.back().color)));
      }
    }
    if (smallest_gap >= wanted_gap) {
      break;
    }
  }
  return picked;
}

colorLAB image_palette::find_on_color(const shade& off, const vector<colorLAB>& others) const {
  colorLAB best = off.color;
  double best_value = -1e9;
  for (const shade& s :
       make_shades(off.group, light_notes ? 54 : 10, light_notes ? 98 : 66, {0.6, 1.0, 1.3, 1.7})) {
    double nearest = 1e9;
    for (const colorLAB& other : others) {
      nearest = min(nearest, static_cast<double>(deltaE(s.color, other)));
    }
    const double value = 1.5 * min(static_cast<double>(deltaE(s.color, off.color)) / 20, 1.0) +
                         1.2 * min(nearest / 12, 1.0) + s.readability + (s.color.l > off.color.l ? 0.3 : 0);
    if (value > best_value) {
      best_value = value;
      best = s.color;
    }
  }
  return best;
}

void image_palette::make_colors(int n, vector<colorRGB>& on, vector<colorRGB>& off) {
  // no more than this can be told apart
  constexpr int max_distinct = 64;
  vector<shade> picked = pick_shades(std::clamp(n, 1, max_distinct));

  for (size_t i = 1; i < picked.size(); i++) {
    const auto farthest =
        std::max_element(picked.begin() + i, picked.end(), [&](const shade& a, const shade& b) {
          return deltaE(picked[i - 1].color, a.color) < deltaE(picked[i - 1].color, b.color);
        });
    std::iter_swap(picked.begin() + i, farthest);
  }

  on.clear();
  off.clear();
  vector<colorLAB> used;
  for (const shade& s : picked) {
    used.push_back(s.color);
    off.push_back(to_rgb(s.color));
  }
  for (const shade& s : picked) {
    used.push_back(find_on_color(s, used));
    on.push_back(to_rgb(used.back()));
  }
  for (int i = picked.size(); i < n; i++) {
    on.push_back(colorRGB(on[i % max_distinct]));
    off.push_back(colorRGB(off[i % max_distinct]));
  }
}
