#pragma once

#include <random>
#include <utility>
#include <vector>

#include "color.h"

using std::pair;
using std::vector;

struct palette_background {
  colorRGB color;
  // whether it gets darker along with the image
  bool from_image;
};

// note colors in the main hues of an image, readable on what is behind the notes
class image_palette {
 public:
  // image can be darkened down to min_brightness for them
  image_palette(const vector<colorRGB>& image, vector<palette_background> background, double min_brightness);

  // brightness of the image that suits the colors, up to 1
  double get_brightness() const { return brightness; }

  // colors for n groups of notes, sounding or not, with the most different ones side by side
  void make_colors(int n, vector<colorRGB>& on, vector<colorRGB>& off);

 private:
  struct hue_group {
    colorLAB color;
    // share of the image
    double weight;
  };
  // range of lightness for resting notes, and how much lighter sounding ones are
  struct note_style {
    double first_l;
    double last_l;
    double on_shift;
    bool is_dark() const { return last_l < 50; }
  };
  static constexpr note_style styles[] = {{22, 42, 22}, {58, 74, 20}, {80, 92, -22}};
  // how much more colorful sounding notes are
  static constexpr double on_chroma = 1.2;

  // a hue of the image at another lightness
  struct shade {
    // for resting and for sounding notes
    colorLAB off;
    colorLAB on;
    int group;
    double readability;
    double appeal;
  };

  void find_groups(const vector<colorRGB>& image);
  void set_brightness(double level);
  // share of the background it can be told apart from
  double find_readability(const colorLAB& col) const;
  // finds the color for sounding notes, false if it wouldn't look like the same hue
  static bool find_on_color(const colorLAB& off, double shift, colorLAB& on);
  vector<shade> make_shades(const note_style& style) const;
  // how different two pairs of colors are
  static double find_gap(const shade& a, const shade& b);
  vector<shade> pick_shades(const vector<shade>& shades, int n);

  std::mt19937 rng;
  vector<hue_group> groups;
  // each palette favors other hues
  vector<double> hue_appeal;
  vector<palette_background> background;
  // the background at a brightness of the image
  vector<colorLAB> behind;
  vector<shade> shades;
  // share of the image that isn't grey
  double colorful_share = 0;
  double brightness = 1;
};
