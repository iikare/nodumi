#include "color.h"

#include <algorithm>
#include <cmath>

#include "log.h"
#include "misc.h"

using std::max;
using std::min;
using std::ostream;

colorRGB::colorRGB() : r(0), g(0), b(0) {}

colorRGB::colorRGB(double red, double green, double blue) : r(red), g(green), b(blue) {}

colorRGB::colorRGB(const rgba& col) : r(col.r), g(col.g), b(col.b) {}

colorRGB::colorRGB(const string& hex_str) {
  // 6 digit hex string ONLY, no leading characters, must be a valid hex number
  r = std::stoul(hex_str.substr(0, 2), nullptr, 16);
  g = std::stoul(hex_str.substr(2, 2), nullptr, 16);
  b = std::stoul(hex_str.substr(4, 2), nullptr, 16);
}

ostream& operator<<(ostream& out, const colorRGB& color) {
  out << "{" << color.r << ", " << color.g << ", " << color.b << "} (RGB)";
  return out;
}

void colorRGB::setRGB(double red, double green, double blue) {
  r = red;
  g = green;
  b = blue;
}

void colorRGB::setRGB(const colorHSV& hsv) { *this = hsv.getRGB(); }

bool colorRGB::operator==(const colorRGB& col) const { return r == col.r && g == col.g && b == col.b; }

void colorRGB::invert() {
  r = 255 - r;
  g = 255 - g;
  b = 255 - b;
}

colorHSV colorRGB::getHSV() const {
  // implementation of RGB->HSV algorithm
  colorHSV output;

  double value = max({r, g, b});
  double minv = min({r, g, b});
  double chroma = value - minv;
  double hue = 0;
  double saturation = value > 0 ? chroma / value : 0;

  // nonzero hue if nonzero chroma
  if (chroma != 0) {
    if (r == value) {
      // red is max
      hue = fmod((g - b) / chroma + 6, 6.0) * 60;
    }
    else if (g == value) {
      // green is max
      hue = (((b - r) / chroma) + 2) * 60;
    }
    else if (b == value) {
      // blue is min
      hue = (((r - g) / chroma) + 4) * 60;
    }
  }

  output.setHSV(hue, saturation, value);
  return output;
}

colorHSV::colorHSV() : h(0), s(0), v(0) {}

colorHSV::colorHSV(double hue, double sat, double val) : h(hue), s(sat), v(val) {}

void colorHSV::operator=(const colorHSV& col) {
  h = col.h;
  s = col.s;
  v = col.v;
}

bool colorHSV::operator==(const colorHSV& col) {
  if (h == col.h && s == col.s && v == col.v) {
    return true;
  }
  return false;
}

colorHSV::colorHSV(const colorHSV& col) {
  h = col.h;
  s = col.s;
  v = col.v;
}

ostream& operator<<(ostream& out, const colorHSV& color) {
  out << "{" << color.h << ", " << color.s << ", " << color.v << "} (HSV)";
  return out;
}

void colorHSV::setHSV(double hue, double sat, double val) {
  h = hue;
  s = sat;
  v = val;
}

void colorHSV::invert() {
  h = 255 - h;
  s = 255 - s;
  v = 255 - v;
}

colorRGB colorHSV::getRGB() const {
  // implementation of HSV->RGB algorithm
  colorRGB output;

  double chroma = s * v;
  double m = v - chroma;
  double x = chroma * (1 - fabs(fmod((h / 60), 2) - 1));

  if (h >= 0 && h <= 60) {
    output.setRGB(chroma + m, x + m, m);
  }
  else if (h > 60 && h <= 120) {
    output.setRGB(x + m, chroma + m, m);
  }
  else if (h > 120 && h <= 180) {
    output.setRGB(m, chroma + m, x + m);
  }
  else if (h > 180 && h <= 240) {
    output.setRGB(m, x + m, chroma + m);
  }
  else if (h > 240 && h <= 300) {
    output.setRGB(x + m, m, chroma + m);
  }
  else if (h > 300 && h <= 360) {
    output.setRGB(chroma + m, m, x + m);
  }
  else {
    output.setRGB(m, m, m);
  }
  return output;
}

colorLAB colorRGB::getLAB() const {
  colorLAB result;

  // first, convert the color components to a range in [0,1]

  float convR = r / 255.0f;
  float convG = g / 255.0f;
  float convB = b / 255.0f;

  // assuming sRGB -> CIEXYZ conversion
  const auto linearizeGamma = [](float value) {
    if (value <= 0.04045f) {
      return value / 12.92f;
    }
    return (float)pow((value + 0.055) / 1.055, 2.4);
  };

  // logQ(convR, convG, convB);
  convR = linearizeGamma(convR);
  convG = linearizeGamma(convG);
  convB = linearizeGamma(convB);
  // logQ(convR, convG, convB);

  // multiply by defined 3x3 sRGB->CIEXYZ matrix
  //
  //
  // 0.4124 0.3576 0.1805  | R
  // 0.2126 0.7152 0.0722  | G
  // 0.0193 0.1192 0.9505  | B

  // sRGB D65
  constexpr float tMat[3][3] = {{0.4124, 0.3576, 0.1805}, {0.2126, 0.7152, 0.0722}, {0.0193, 0.1192, 0.9505}};

  // sRGB D50
  // constexpr float tMat[3][3] = {{0.4361,0.3851,0.1431},
  //{0.2225,0.7169,0.0606},
  //{0.0139,0.0971,0.7142}};

  // sRGB D65
  constexpr float cieX_n = 95.0489f / 100.0f;
  constexpr float cieY_n = 100.0f / 100.0f;
  constexpr float cieZ_n = 108.8840f / 100.0f;

  // sRGB D50
  // constexpr float cieX_n = 96.42f / 100.0f;
  // constexpr float cieY_n = 100.0f / 100.0f;
  // constexpr float cieZ_n = 82.51f / 100.0f;

  constexpr float delta = 6.0f / 29.0f;

  float cieX = tMat[0][0] * convR + tMat[0][1] * convG + tMat[0][2] * convB;
  float cieY = tMat[1][0] * convR + tMat[1][1] * convG + tMat[1][2] * convB;
  float cieZ = tMat[2][0] * convR + tMat[2][1] * convG + tMat[2][2] * convB;

  // compute t value for each
  float cieXX_n = cieX / cieX_n;
  float cieYY_n = cieY / cieY_n;
  float cieZZ_n = cieZ / cieZ_n;

  // t transformation function
  const auto cieTransform = [&](float t) {
    if (t > pow(delta, 3)) {
      return pow(t, 1.0f / 3.0f);
    }
    return t / (3 * pow(delta, 2)) + 4.0f / 29.0f;
  };

  // t transform all values
  float fXX_n = cieTransform(cieXX_n);
  float fYY_n = cieTransform(cieYY_n);
  float fZZ_n = cieTransform(cieZZ_n);

  // compute final LAB values (l: [0,100] a:[-128,128] b:[-128,128])

  result.l = 116 * fYY_n - 16;
  result.a = 500 * (fXX_n - fYY_n);
  result.b = 200 * (fYY_n - fZZ_n);

#ifndef NO_DEBUG

  if (result.l < 0 || result.l > 100) {
    logQ("l out of bounds:", result.l);
  }
  if (fabs(result.a) > 128) {
    logQ("a out of bounds:", result.a);
  }
  if (fabs(result.b) > 128) {
    logQ("b out of bounds:", result.b);
  }

#endif

  return result;
}

colorRGB::colorRGB(const colorLAB& col) {
  // convert from CIELAB to CIEXYZ
  constexpr float delta = 6.0f / 29.0f;

  // inverse t transformation function
  const auto cieTransform = [&](float t) {
    if (t > delta) {
      return pow(t, 3.0f);
    }
    return 3 * pow(delta, 2) * (t - 4.0f / 29.0f);
  };

  // sRGB D65
  constexpr float tMat[3][3] = {
      {3.2406, -1.5372, -0.4986}, {-0.9689, 1.8758, 0.0415}, {0.0557, -0.2040, 1.0570}};

  // sRGB D65
  constexpr float cieX_n = 95.0489f / 100.0f;
  constexpr float cieY_n = 100.0f / 100.0f;
  constexpr float cieZ_n = 108.8840f / 100.0f;

  const float lPrime = (col.l + 16) / 116;
  const float aPrime = col.a / 500;
  const float bPrime = col.b / 200;

  const float cieX = cieX_n * cieTransform(lPrime + aPrime);
  const float cieY = cieY_n * cieTransform(lPrime);
  const float cieZ = cieZ_n * cieTransform(lPrime - bPrime);

  // now in CIEXYZ, convert to sRGB

  const float rLin = tMat[0][0] * cieX + tMat[0][1] * cieY + tMat[0][2] * cieZ;
  const float gLin = tMat[1][0] * cieX + tMat[1][1] * cieY + tMat[1][2] * cieZ;
  const float bLin = tMat[2][0] * cieX + tMat[2][1] * cieY + tMat[2][2] * cieZ;

  const auto delinearizeGamma = [](float value) {
    if (value <= 0.0031308f) {
      return value * 12.92f;
    }
    return 1.055f * (float)pow(value, 1.0f / 2.4f) - 0.055f;
  };

  // const float r = delinearizeGamma(rLin);
  // const float g = delinearizeGamma(gLin);
  // const float b = delinearizeGamma(bLin);

  // convert to [0,255] range
  r = 255 * delinearizeGamma(rLin);
  g = 255 * delinearizeGamma(gLin);
  b = 255 * delinearizeGamma(bLin);
}

colorLAB::colorLAB(const colorRGB& color) {
  colorLAB col = color.getLAB();

  l = col.l;
  a = col.a;
  b = col.b;
}

void colorLAB::operator=(const colorLAB& col) {
  l = col.l;
  a = col.a;
  b = col.b;
}

bool colorLAB::operator==(const colorLAB& col) { return l == col.l && a == col.a && b == col.b; }
bool colorLAB::operator!=(const colorLAB& col) { return !(l == col.l && a == col.a && b == col.b); }

ostream& operator<<(ostream& out, const colorLAB& color) {
  out << "{" << color.l << ", " << color.a << ", " << color.b << "} (LAB)";
  return out;
}

color_lch::color_lch(const colorRGB& col) {
  const auto to_linear = [](double value) {
    value /= 255;
    return value <= 0.04045 ? value / 12.92 : pow((value + 0.055) / 1.055, 2.4);
  };
  const double red = to_linear(col.r);
  const double green = to_linear(col.g);
  const double blue = to_linear(col.b);
  const double cone_l = cbrt(0.4122214708 * red + 0.5363325363 * green + 0.0514459929 * blue);
  const double cone_m = cbrt(0.2119034982 * red + 0.6806995451 * green + 0.1073969566 * blue);
  const double cone_s = cbrt(0.0883024619 * red + 0.2817188376 * green + 0.6299787005 * blue);
  const double a = 1.9779984951 * cone_l - 2.4285922050 * cone_m + 0.4505937099 * cone_s;
  const double b = 0.0259040371 * cone_l + 0.7827717662 * cone_m - 0.8086757660 * cone_s;
  l = 0.2104542553 * cone_l + 0.7936177850 * cone_m - 0.0040720468 * cone_s;
  c = hypot(a, b);
  h = atan2(b, a) * 180 / M_PI;
}

colorRGB color_lch::get_rgb() const {
  const auto from_linear = [](double value) {
    value = std::clamp(value, 0.0, 1.0);
    return 255 * (value <= 0.0031308 ? 12.92 * value : 1.055 * pow(value, 1 / 2.4) - 0.055);
  };
  constexpr int max_tries = 60;
  constexpr double tolerance = 1e-3;
  const auto is_shown = [](double value) { return value > -tolerance && value < 1 + tolerance; };
  double chroma = c;
  for (int i = 0;; i++) {
    const double a = chroma * cos(h * M_PI / 180);
    const double b = chroma * sin(h * M_PI / 180);
    const double cone_l = pow(l + 0.3963377774 * a + 0.2158037573 * b, 3);
    const double cone_m = pow(l - 0.1055613458 * a - 0.0638541728 * b, 3);
    const double cone_s = pow(l - 0.0894841775 * a - 1.2914855480 * b, 3);
    const double red = 4.0767416621 * cone_l - 3.3077115913 * cone_m + 0.2309699292 * cone_s;
    const double green = -1.2684380046 * cone_l + 2.6097574011 * cone_m - 0.3413193965 * cone_s;
    const double blue = -0.0041960863 * cone_l - 0.7034186147 * cone_m + 1.7076147010 * cone_s;
    if (i >= max_tries || (is_shown(red) && is_shown(green) && is_shown(blue))) {
      return {from_linear(red), from_linear(green), from_linear(blue)};
    }
    chroma *= 0.95;
  }
}
