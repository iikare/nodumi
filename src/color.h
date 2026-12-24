#pragma once

#include <cmath>
#include <iostream>
#include <string>

#include "build_target.h"

using std::ostream;
using std::string;

class colorLAB;
class colorRGB;

class colorHSV {
 public:
  colorHSV();
  colorHSV(double hue, double sat, double val);
  colorHSV(const colorHSV& col);

  void setHSV(double hue, double sat, double val);
  colorRGB getRGB() const;

  void invert();

  void operator=(const colorHSV& col);
  bool operator==(const colorHSV& col);

  friend ostream& operator<<(ostream& out, const colorHSV& color);

  double h;
  double s;
  double v;
};

class colorRGB {
 public:
  colorRGB();
  colorRGB(double red, double green, double blue);
  colorRGB(const rgba& col);
  colorRGB(const colorLAB& col);
  colorRGB(const string& hex_str);

  colorHSV getHSV() const;
  colorLAB getLAB() const;

  bool operator==(const colorRGB& col) const;

  void setRGB(double red, double green, double blue);
  void setRGB(const colorHSV& hsv);

  void invert();

  friend ostream& operator<<(ostream& out, const colorRGB& color);

  double r;
  double g;
  double b;
};

class colorLAB {
 public:
  colorLAB() : l(0), a(0), b(0) {}
  colorLAB(const colorRGB& color);
  colorLAB(float l, float a, float b) {
    this->l = l;
    this->a = a;
    this->b = b;
  }
  colorLAB(const colorLAB& other) {
    l = other.l;
    a = other.a;
    b = other.b;
  }

  void operator=(const colorLAB& col);
  bool operator==(const colorLAB& col);
  bool operator!=(const colorLAB& col);

  friend ostream& operator<<(ostream& out, const colorLAB& color);

  double l;
  double a;
  double b;
};

// a color of even steps for the eye, in OKLCH
struct color_lch {
  color_lch(double lightness, double chroma, double hue) : l(lightness), c(chroma), h(hue) {}
  color_lch(const colorRGB& col);

  // loses chroma until it can be displayed
  colorRGB get_rgb() const;

  double l;  // from 0 to 1
  double c;
  double h;  // in degrees
};
