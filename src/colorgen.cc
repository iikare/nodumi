#include "colorgen.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "color.h"
#include "log.h"

using std::max;
using std::pair;
using std::swap;
using std::vector;

void invertColorScheme(colorRGB& bg, colorRGB& line, vector<colorRGB>& on, vector<colorRGB>& off) {
  bg.invert();
  line.invert();
  for (unsigned int i = 0; i < on.size(); i++) {
    on[i].invert();
    off[i].invert();
  }
}

void cycleColorScheme(vector<colorRGB>& on, vector<colorRGB>& off) {
  for (auto* colors : {&on, &off}) {
    if (!colors->empty()) {
      std::rotate(colors->begin(), colors->begin() + 1, colors->end());
    }
  }
}

void order_colors(vector<colorRGB>& colors, const vector<pair<int, double>>& order) {
  if (order.size() != colors.size()) {
    return;
  }
  const vector<colorRGB> ranked = colors;
  for (unsigned int i = 0; i < order.size(); i++) {
    colors[order[i].first] = ranked[i];
  }
}

void getColorScheme(int n, vector<colorRGB>& colorVecA, vector<colorRGB>& colorVecB,
                    const vector<pair<int, double>>& weight) {
  // check zero n
  if (n < 1) {
    logW(LL_WARN, "call to getColorScheme with n", n);
    n = 1;
  }

  // generate color scheme
  colorHSV off(0, 0.7, 115);
  colorHSV on(0, 0.7, 199);

  colorRGB offRGB;
  colorRGB onRGB;

  const int increment = max(1, 360 / n);

  colorVecA.clear();
  colorVecB.clear();

  for (int i = 0; i < n; i++) {
    off.h = fmod((off.h + increment), 360.0);
    on.h = off.h;

    offRGB.setRGB(off);
    onRGB.setRGB(on);
    colorVecA.push_back(offRGB);
    colorVecB.push_back(onRGB);
  }

  order_colors(colorVecA, weight);
  order_colors(colorVecB, weight);

  // for bright color
  swap(colorVecA, colorVecB);
}

namespace {

// middle hue of the first and last color, on the side of blue, away from olive
double find_middle_hue(const vector<colorRGB>& colors) {
  constexpr double blue = 280;
  constexpr double min_chroma = 0.03;
  if (colors.empty()) {
    return blue;
  }
  const color_lch first(colors.front());
  const color_lch last(colors.back());
  if (first.c < min_chroma || last.c < min_chroma) {
    return blue;
  }
  const double gap = std::remainder(last.h - first.h, 360);
  const double middle = first.h + gap / 2;
  // two hues far apart have two middles
  constexpr double wide_gap = 90;
  if (std::abs(gap) > wide_gap && std::abs(std::remainder(middle - blue, 360)) > 90) {
    return middle + 180;
  }
  return middle;
}

}  // namespace

vector<colorRGB> make_color_loop(int n, const vector<colorRGB>& around, bool on_dark) {
  constexpr double hue_reach = 100;
  constexpr double chroma = 0.125;
  constexpr double lightness_reach = 0.09;
  const double lightness = on_dark ? 0.74 : 0.62;
  const double middle = find_middle_hue(around);
  vector<colorRGB> colors;
  for (int i = 0; i < n; i++) {
    // the way back passes the same hues in darker shades
    const double angle = 2 * M_PI * i / n;
    colors.push_back(
        color_lch(lightness + lightness_reach * cos(angle), chroma, middle + hue_reach * sin(angle))
            .get_rgb());
  }
  return colors;
}

vector<colorRGB> make_soft_loop(int n, bool is_lit, bool on_dark) {
  // a circle in OKLAB that is off the center, towards violet
  constexpr double first_angle = 215;  // blue
  constexpr double middle_a = 0.03;
  constexpr double middle_b = -0.04;
  constexpr double reach_a = 0.112;
  constexpr double reach_b = 0.105;
  const double lightness = on_dark ? (is_lit ? 0.79 : 0.59) : (is_lit ? 0.62 : 0.68);
  const double lightness_reach = on_dark ? 0.05 : 0.03;
  const double chroma_share = is_lit ? 1 : 0.72;
  vector<colorRGB> colors;
  for (int i = 0; i < n; i++) {
    const double angle = first_angle * M_PI / 180 - 2 * M_PI * i / n;
    const double a = middle_a + reach_a * cos(angle);
    const double b = middle_b + reach_b * sin(angle);
    colors.push_back(color_lch(lightness + lightness_reach * sin(angle), chroma_share * std::hypot(a, b),
                               std::atan2(b, a) * 180 / M_PI)
                         .get_rgb());
  }
  return colors;
}

vector<colorRGB> join_colors(int n, const vector<colorRGB>& colors, bool on_dark) {
  constexpr double least_chroma = 0.03;
  // nearer to colors that suit the background
  const color_lch usual(on_dark ? 0.76 : 0.6, 0.125, 280);
  vector<color_lch> stops;
  for (const colorRGB& col : colors) {
    color_lch stop(col);
    if (stop.c < least_chroma) {
      stop.h = stops.empty() ? usual.h : stops.back().h;
    }
    else {
      stop.c = std::lerp(stop.c, usual.c, 0.5);
    }
    stop.l = std::lerp(stop.l, usual.l, 0.4);
    stops.push_back(stop);
  }
  if (stops.empty()) {
    stops.push_back(usual);
  }
  const double first_hue = stops.front().h;
  for (color_lch& stop : stops) {
    stop.h = std::fmod(stop.h, 360) + (stop.h < 0 ? 360 : 0);
  }
  std::ranges::sort(stops, {}, &color_lch::h);

  // hues start after the widest gap between them
  int start = 0;
  double widest = 0;
  const int count = stops.size();
  for (int i = 0; i < count; i++) {
    const double gap = stops[i].h - (i == 0 ? stops.back().h - 360 : stops[i - 1].h);
    if (gap > widest) {
      widest = gap;
      start = i;
    }
  }
  std::rotate(stops.begin(), stops.begin() + start, stops.end());
  for (int i = 1; i < count; i++) {
    stops[i].h += stops[i].h < stops[i - 1].h ? 360 : 0;
  }

  constexpr double least_range = 110;
  const double range = stops.back().h - stops.front().h;
  const bool goes_around = range > least_range;
  constexpr double shade = 0.07;
  if (goes_around) {
    stops.push_back(stops.front());
    stops.back().h += 360;
  }
  else {
    // similar hues reach a little further, and the way back passes them in darker shades
    const double reach = count == 1 ? 60 : (least_range - range) / 5;
    stops.insert(stops.begin(), stops.front());
    stops.push_back(stops.back());
    stops.front().h -= reach;
    stops.back().h += reach;
  }
  const double from = stops.front().h;
  const double length = stops.back().h - from;
  const auto find_color = [&](double hue) {
    const auto next = std::ranges::upper_bound(stops, hue, {}, &color_lch::h);
    const auto& b = next == stops.end() ? stops.back() : *next;
    const auto& a = next == stops.begin() ? stops.front() : *(next - 1);
    const double ratio = b.h > a.h ? std::clamp((hue - a.h) / (b.h - a.h), 0.0, 1.0) : 0;
    return color_lch(std::lerp(a.l, b.l, ratio), std::lerp(a.c, b.c, ratio), hue);
  };
  double first = std::fmod(first_hue - from, 360);
  first += first < 0 ? 360 : 0;

  vector<colorRGB> result;
  for (int i = 0; i < n; i++) {
    const double turn = static_cast<double>(i) / n;
    if (goes_around) {
      result.push_back(find_color(from + std::fmod(first + 360 * turn, 360)).get_rgb());
      continue;
    }
    const double angle = std::acos(std::clamp(1 - 2 * first / length, -1.0, 1.0)) + 2 * M_PI * turn;
    color_lch col = find_color(from + length * (1 - std::cos(angle)) / 2);
    col.l += shade * std::sin(angle);
    result.push_back(col.get_rgb());
  }
  return result;
}
