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
  return std::sqrt(l * l + 0.1 * (color_a * color_a + color_b * color_b));
}

bool is_displayable(const colorLAB& col) {
  const colorRGB rgb(col);
  const auto in_range = [](double value) { return value > -0.5 && value < 255.5; };
  return in_range(rgb.r) && in_range(rgb.g) && in_range(rgb.b);
}

// loses chroma until it can be displayed
colorLAB fit_color(double l, double a, double b) {
  colorLAB col(l, a, b);
  for (int i = 0; i < 60 && !is_displayable(col); i++) {
    col.a *= 0.95;
    col.b *= 0.95;
  }
  return col;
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

  std::uniform_real_distribution<double> hue_jitter(0, 0.5);
  for (size_t i = 0; i < groups.size(); i++) {
    hue_appeal.push_back(hue_jitter(rng));
  }

  // the best brightness of the image for each style
  struct choice {
    double score;
    double level;
    vector<shade> shades;
  };
  // no need to darken the image further above this
  constexpr double enough = 0.85;
  vector<choice> choices;
  for (const note_style& style : styles) {
    choice best = {-1, 1, {}};
    for (const double level : {1.0, 0.9, 0.8, 0.7}) {
      // darkening only helps light notes
      if (level < 1 && (level < min_brightness || style.is_dark())) {
        break;
      }
      set_brightness(level);
      vector<shade> found = make_shades(style);
      if (found.empty()) {
        continue;
      }
      const vector<shade> pair = pick_shades(found, 2);
      const double readability = min(pair[0].readability, pair[1].readability);
      const double score = readability - 0.1 * (1 - level);
      if (score > best.score) {
        best = {score, level, std::move(found)};
      }
      if (readability > enough) {
        break;
      }
    }
    if (!best.shades.empty()) {
      choices.push_back(std::move(best));
    }
  }

  if (choices.empty()) {
    groups = {{colorLAB(50, 0, 0), 1}};
    hue_appeal = {0};
    set_brightness(1);
    choices.push_back({0, 1, make_shades(styles[0])});
  }

  // styles that are nearly as readable as the best one get their turn as well
  constexpr double tolerance = 0.06;
  constexpr double max_loss = 0.1;
  const double best_score = std::ranges::max(choices, {}, &choice::score).score;
  vector<double> odds;
  for (const choice& c : choices) {
    const double loss = best_score - c.score;
    odds.push_back(loss < max_loss ? std::exp(-loss / tolerance) : 0);
  }
  choice& chosen = choices[std::discrete_distribution<int>(odds.begin(), odds.end())(rng)];
  brightness = chosen.level;
  shades = std::move(chosen.shades);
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

  const int colorful =
      std::ranges::count_if(points, [](const colorLAB& point) { return find_chroma(point) > min_chroma; });
  colorful_share = static_cast<double>(colorful) / points.size();

  // hues that color only a few spots of the image are left out
  constexpr double min_cover = 0.09;
  // greys are left out of images with more color than this
  constexpr double max_colorful = 0.75;
  constexpr double max_hue_gap = 15 * M_PI / 180;
  for (size_t i = 0; i < centers.size(); i++) {
    if (sizes[i] == 0) {
      continue;
    }
    colorLAB center = centers[i];
    if (find_chroma(center) < min_chroma) {
      if (colorful_share > max_colorful) {
        continue;
      }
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
  constexpr double min_contrast = 15;
  constexpr double full_contrast = 35;
  double sum = 0;
  for (const colorLAB& other : behind) {
    const double contrast = find_contrast(col, other);
    sum += std::clamp((contrast - min_contrast) / (full_contrast - min_contrast), 0.0, 1.0);
  }
  return sum / behind.size();
}

bool image_palette::find_on_color(const colorLAB& off, double shift, colorLAB& on) {
  constexpr double min_kept_chroma = 0.85;
  const double chroma = find_chroma(off);
  for (const double scale : {1.0, 0.9, 0.8}) {
    on = fit_color(off.l + shift * scale, off.a * on_chroma, off.b * on_chroma);
    if (chroma < min_chroma || find_chroma(on) >= min_kept_chroma * chroma) {
      return true;
    }
  }
  return false;
}

vector<image_palette::shade> image_palette::make_shades(const note_style& style) const {
  constexpr double step = 4;
  double max_weight = 0;
  for (const hue_group& group : groups) {
    max_weight = max(max_weight, group.weight);
  }

  vector<shade> result;
  for (size_t i = 0; i < groups.size(); i++) {
    const auto& [base, weight] = groups[i];
    const bool grey = find_chroma(base) < min_chroma;
    for (double l = style.first_l; l <= style.last_l; l += step) {
      for (const double scale : {0.7, 1.0, 1.3}) {
        if (grey && scale != 1) {
          continue;
        }
        const colorLAB off = fit_color(l, base.a * scale, base.b * scale);
        // some hues can't be seen at every lightness
        if (!grey && find_chroma(off) < 0.7 * min(find_chroma(base), 40.0)) {
          continue;
        }
        colorLAB on;
        if (!find_on_color(off, style.on_shift, on)) {
          continue;
        }
        // greys are for images that are mostly grey
        const double vividness = colorful_share * min(find_chroma(off) / 40, 1.0);
        const double likeness = std::sqrt(weight / max_weight) - std::abs(base.l - l) / 50;
        result.push_back({off, on, static_cast<int>(i),
                          0.7 * find_readability(off) + 0.3 * find_readability(on),
                          0.2 * likeness + 0.6 * vividness});
      }
    }
  }
  return result;
}

double image_palette::find_gap(const shade& a, const shade& b) {
  const double same = min(deltaE(a.off, b.off), deltaE(a.on, b.on));
  // a sounding note of one color must not pass for a resting one of the other
  const double crossed = min(deltaE(a.off, b.on), deltaE(a.on, b.off));
  return min(same, 1.3 * crossed);
}

vector<image_palette::shade> image_palette::pick_shades(const vector<shade>& shades, int n) {
  const double wanted_gap = n <= 3 ? 18 : n <= 5 ? 14 : 9;
  // with many colors, telling them apart comes first
  const double appeal_scale = n <= 3 ? 1 : n <= 5 ? 0.7 : 0.3;

  std::uniform_real_distribution<double> shade_jitter(0, 0.1);
  double best_readability = 0;
  vector<double> appeal;
  for (const shade& s : shades) {
    best_readability = max(best_readability, s.readability);
    appeal.push_back(appeal_scale *
                     (0.5 * s.readability + s.appeal + hue_appeal[s.group] + shade_jitter(rng)));
  }

  vector<shade> picked;
  // less readable ones are only let in when the colors would be too similar
  for (const double min_ratio : {0.86, 0.8, 0.74, 0.68, 0.6}) {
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
        const double value = 2 * min(gaps[i] / 18, 1.0) + appeal[i];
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
        gaps[i] = min(gaps[i], find_gap(shades[i], picked.back()));
      }
    }
    if (smallest_gap >= wanted_gap) {
      break;
    }
  }
  return picked;
}

void image_palette::make_colors(int n, vector<colorRGB>& on, vector<colorRGB>& off) {
  // no more than this can be told apart
  constexpr int max_distinct = 64;
  vector<shade> picked = pick_shades(shades, std::clamp(n, 1, max_distinct));
  std::ranges::shuffle(picked, rng);

  for (size_t i = 1; i < picked.size(); i++) {
    const auto farthest =
        std::max_element(picked.begin() + i, picked.end(), [&](const shade& a, const shade& b) {
          return find_gap(picked[i - 1], a) < find_gap(picked[i - 1], b);
        });
    std::iter_swap(picked.begin() + i, farthest);
  }

  on.clear();
  off.clear();
  for (int i = 0; i < n; i++) {
    const shade& s = picked[i % picked.size()];
    on.push_back(to_rgb(s.on));
    off.push_back(to_rgb(s.off));
  }
}
