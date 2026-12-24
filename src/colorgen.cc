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
