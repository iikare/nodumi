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
// from here on, a vivid color is vivid enough
constexpr double full_chroma = 50;
// deep colors closer than this are too similar
constexpr double least_gap = 18;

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
                             double min_brightness, bool vivid, int track_count, unsigned int seed)
    : rng(seed),
      // one in three, from its own generator so that the other palettes don't depend on it
      deep(std::mt19937(~seed)() % 3 == 1),
      vivid(vivid || deep),
      background(std::move(background)) {
  constexpr size_t max_points = 512;
  std::ranges::shuffle(this->background, rng);
  this->background.resize(min(this->background.size(), max_points));
  if (!this->vivid || !find_vivid_groups(image)) {
    find_groups(image);
  }
  find_gradient_hues(image);

  std::uniform_real_distribution<double> hue_jitter(0, this->vivid ? 0.8 : 0.5);
  for (size_t i = 0; i < groups.size(); i++) {
    hue_appeal.push_back(hue_jitter(rng));
  }

  // the best brightness of the image for each style
  struct choice {
    double score;
    double level;
    const note_style* style;
    vector<shade> shades;
  };
  // no need to darken the image further above this
  constexpr double enough = 0.85;
  constexpr int gradient_sample = 12;
  vector<choice> choices;
  for (const note_style& style : styles) {
    if (style.only_vivid && !this->vivid) {
      continue;
    }
    choice best = {-1, 1, &style, {}};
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
      const vector<shade> sample =
          track_count > max_picked ? make_gradient(style, gradient_sample) : pick_shades(found, 2);
      double readability = 0;
      if (track_count > max_picked) {
        for (const shade& s : sample) {
          readability += s.readability / sample.size();
        }
      }
      else {
        readability = min(sample[0].readability, sample[1].readability);
      }
      double score = readability - 0.1 * (1 - level);
      if (track_count > max_picked) {
        // colorful gradients are easier to tell apart
        score += 0.4 * min(find_length(sample) / 100, 1.0);
      }
      else if (this->vivid) {
        for (const shade& s : sample) {
          score += 0.3 * min(find_chroma(s.off) / full_chroma, 1.0) / sample.size();
        }
        // pale notes get darker when they sound, so they are only for images that need them
        constexpr double min_readability = 0.65;
        score -= (deep ? 3 : 2) * max(min_readability - readability, 0.0);
        if (style.is_pale()) {
          score -= 0.16;
        }
        // two parts must not look like one
        if (deep && track_count > 1) {
          score -= 0.4 * max(1 - find_gap(sample[0], sample[1]) / least_gap, 0.0);
        }
      }
      if (deep) {
        score += style.is_deep() ? 0.06 : 0;
        // gradients have no limit on pale notes otherwise
        score -= style.is_pale() && track_count > max_picked ? 0.1 : 0;
      }
      if (score > best.score) {
        best = {score, level, &style, std::move(found)};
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
    choices.push_back({0, 1, &styles[0], make_shades(styles[0])});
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
  chosen_style = chosen.style;
  set_brightness(brightness);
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

bool image_palette::find_vivid_groups(const vector<colorRGB>& image) {
  constexpr int bin_count = 24;
  constexpr double min_cover = 0.012;
  const double min_lightness = deep ? 12 : 8;
  constexpr double min_seen = 3;
  // relative to lightness, as a faint tint is easier to see on dark colors
  constexpr double min_saturation = 0.15;
  // typical of notes
  constexpr double note_lightness = 65;

  vector<vector<colorLAB>> bins(bin_count);
  for (const colorRGB& color : image) {
    const colorLAB col(color);
    const double chroma = find_chroma(col);
    if (col.l > min_lightness && chroma > max(min_seen, min_saturation * col.l)) {
      const double turn = find_hue(col) / (2 * M_PI) + 1;
      bins[static_cast<int>(turn * bin_count) % bin_count].push_back(col);
    }
  }
  for (const vector<colorLAB>& bin : bins) {
    if (bin.empty() || bin.size() < min_cover * image.size()) {
      continue;
    }
    double l = 0;
    double a = 0;
    double b = 0;
    for (const colorLAB& col : bin) {
      l += col.l / bin.size();
      a += col.a / bin.size();
      b += col.b / bin.size();
    }
    const double chroma = std::hypot(a, b);
    const double scale =
        std::clamp(chroma * note_lightness / l, deep ? 30.0 : 18.0, deep ? 52.0 : 32.0) / chroma;
    groups.push_back({colorLAB(l, a * scale, b * scale), static_cast<double>(bin.size()) / image.size()});
  }
  return !groups.empty();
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

bool image_palette::find_on_color(const colorLAB& off, double shift, colorLAB& on) const {
  constexpr double min_kept_chroma = 0.85;
  // how much more colorful sounding notes are
  const double on_chroma = vivid && !deep ? 1.5 : 1.2;
  if (vivid) {
    shift *= 1.45;
  }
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

  const vector<double> chroma_scales = vivid ? vector{0.8, 1.0, 1.2} : vector{0.7, 1.0, 1.3};
  vector<shade> result;
  for (size_t i = 0; i < groups.size(); i++) {
    const auto& [base, weight] = groups[i];
    const bool grey = find_chroma(base) < min_chroma;
    for (double l = style.first_l; l <= style.last_l; l += step) {
      for (const double scale : chroma_scales) {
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
        double vividness = colorful_share * min(find_chroma(off) / 40, 1.0);
        if (vivid && !grey) {
          vividness = 0.8 * min(find_chroma(off) / find_chroma(base), 1.0);
        }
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
  const double wanted_gap = vivid ? 26 : 18;
  // colors further apart than this are different enough
  const double full_gap = vivid ? 32 : wanted_gap;
  const double readability_share = vivid ? 1 : 0.5;
  std::uniform_real_distribution<double> shade_jitter(0, 0.1);
  double best_readability = 0;
  vector<double> appeal;
  for (const shade& s : shades) {
    best_readability = max(best_readability, s.readability);
    appeal.push_back(readability_share * s.readability + s.appeal + hue_appeal[s.group] + shade_jitter(rng));
  }

  vector<shade> picked;
  double smallest_gap = 0;
  // less readable ones are only let in when the colors would be too similar
  for (const double min_ratio : {0.86, 0.8, 0.74, 0.68, 0.6}) {
    if (vivid && min_ratio < 0.7 && !(deep && smallest_gap < least_gap)) {
      break;
    }
    picked.clear();
    smallest_gap = 1e9;
    vector<double> gaps(shades.size(), 1e9);
    while (static_cast<int>(picked.size()) < n) {
      int best = -1;
      double best_value = -1e9;
      for (size_t i = 0; i < shades.size(); i++) {
        if (shades[i].readability < min_ratio * best_readability) {
          continue;
        }
        const double value = 2 * min(gaps[i] / full_gap, 1.0) + appeal[i];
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

void image_palette::find_gradient_hues(const vector<colorRGB>& image) {
  constexpr int bin_count = 24;
  // fainter than this, a hue can't be seen
  constexpr double min_seen = 3;
  constexpr double min_bin_cover = 0.02;
  // for neighboring bins together
  constexpr double min_run_cover = 0.08;

  vector<vector<colorLAB>> bins(bin_count);
  for (const colorRGB& color : image) {
    const colorLAB col(color);
    if (find_chroma(col) > min_seen) {
      const double turn = find_hue(col) / (2 * M_PI) + 1;
      bins[static_cast<int>(turn * bin_count) % bin_count].push_back(col);
    }
  }
  const auto is_used = [&](int bin) { return bins[bin % bin_count].size() >= min_bin_cover * image.size(); };

  // starts at the largest gap between hues
  int start = 0;
  int largest_gap = 0;
  int gap = 0;
  for (int i = 0; i < 2 * bin_count; i++) {
    if (!is_used(i)) {
      gap++;
      continue;
    }
    if (gap > largest_gap && i >= bin_count) {
      largest_gap = gap;
      start = i % bin_count;
    }
    gap = 0;
  }

  // each palette favors other hues
  std::uniform_real_distribution<double> stretch(0.5, 1.8);
  const double vividness = std::uniform_real_distribution<double>(1.1, 1.5)(rng);
  // colors between distant hues are close to grey
  constexpr double gap_scale = 0.5;
  for (int i = 0; i < bin_count;) {
    int end = i;
    size_t cover = 0;
    while (end < bin_count && is_used(start + end)) {
      cover += bins[(start + end) % bin_count].size();
      end++;
    }
    const bool is_kept = cover >= min_run_cover * image.size();
    for (int j = i; j < end && is_kept; j++) {
      vector<colorLAB>& bin = bins[(start + j) % bin_count];
      double a = 0;
      double b = 0;
      vector<double> chromas;
      for (const colorLAB& col : bin) {
        a += col.a;
        b += col.b;
        chromas.push_back(find_chroma(col));
      }
      // its most vivid part, vivid enough to be recognized
      const auto vivid = chromas.begin() + chromas.size() * 98 / 100;
      std::nth_element(chromas.begin(), vivid, chromas.end());
      const double scale = std::clamp(vividness * *vivid, deep ? 45.0 : 30.0, deep ? 75.0 : 60.0) /
                           max(std::hypot(a, b), 1e-6);
      const bool after_gap = j == i && !gradient_hues.empty();
      gradient_hues.push_back({a * scale, b * scale, stretch(rng) * (after_gap ? gap_scale : 1)});
    }
    i = max(end, i + 1);
  }

  if (gradient_hues.size() < 2) {
    // from grey to the only hue
    gradient_hues.insert(gradient_hues.begin(), {0, 0, 1});
  }
  if (rng() % 2 == 0) {
    std::ranges::reverse(gradient_hues);
    // each stretch is stored with the later hue
    for (size_t i = gradient_hues.size() - 1; i > 0; i--) {
      gradient_hues[i].stretch = gradient_hues[i - 1].stretch;
    }
  }
}

vector<image_palette::shade> image_palette::make_gradient(const note_style& style, int n) const {
  constexpr int steps = 128;

  vector<double> stops = {0};
  for (size_t i = 1; i < gradient_hues.size(); i++) {
    const auto& [a, b, stretch] = gradient_hues[i];
    const double length = std::hypot(a - gradient_hues[i - 1].a, b - gradient_hues[i - 1].b);
    stops.push_back(stops.back() + max(length * stretch, 1e-3));
  }

  vector<shade> path;
  vector<double> distance;
  size_t next = 1;
  for (int i = 0; i <= steps; i++) {
    const double ratio = static_cast<double>(i) / steps;
    const double at = ratio * stops.back();
    while (next + 1 < stops.size() && stops[next] < at) {
      next++;
    }
    double a = gradient_hues[0].a;
    double b = gradient_hues[0].b;
    if (next < stops.size()) {
      const double part = std::clamp((at - stops[next - 1]) / (stops[next] - stops[next - 1]), 0.0, 1.0);
      a = std::lerp(gradient_hues[next - 1].a, gradient_hues[next].a, part);
      b = std::lerp(gradient_hues[next - 1].b, gradient_hues[next].b, part);
    }
    shade s = {};
    // higher tracks are lighter
    const double l = std::lerp(style.first_l, style.last_l, ratio);
    for (double drop = 0; drop <= 12; drop += 2) {
      s.off = fit_color(l - drop, a, b);
      if (find_on_color(s.off, style.on_shift, s.on)) {
        break;
      }
    }
    // half even for the eye, half following the stretches
    distance.push_back(
        path.empty() ? 0 : distance.back() + deltaE(path.back().off, s.off) + stops.back() / steps);
    path.push_back(s);
  }

  vector<shade> result;
  size_t index = 0;
  for (int i = 0; i < n; i++) {
    const double at = n > 1 ? distance.back() * i / (n - 1) : 0;
    while (index + 1 < path.size() && distance[index] < at) {
      index++;
    }
    result.push_back(path[index]);
    result.back().readability =
        0.7 * find_readability(path[index].off) + 0.3 * find_readability(path[index].on);
  }
  return result;
}

double image_palette::find_length(const vector<shade>& gradient) {
  double length = 0;
  for (size_t i = 1; i < gradient.size(); i++) {
    length += deltaE(gradient[i - 1].off, gradient[i].off);
  }
  return length;
}

void image_palette::make_colors(int n, vector<colorRGB>& on, vector<colorRGB>& off) {
  vector<shade> picked;
  if (n > max_picked) {
    picked = make_gradient(*chosen_style, n);
  }
  else {
    picked = pick_shades(shades, max(n, 1));
    std::ranges::shuffle(picked, rng);
  }

  on.clear();
  off.clear();
  for (const shade& s : picked) {
    on.push_back(to_rgb(s.on));
    off.push_back(to_rgb(s.off));
  }
}
