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
