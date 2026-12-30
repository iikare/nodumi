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
  // image can be darkened down to min_brightness for them; vivid ones take up faint hues, and can be darker
  // some seeds make deep palettes, which are vivid as well
  image_palette(const vector<colorRGB>& image, vector<palette_background> background, double min_brightness,
                bool vivid, int track_count, unsigned int seed);

  // brightness of the image that suits the colors, up to 1
  double get_brightness() const { return brightness; }

  // colors for n groups of notes, sounding or not; a gradient if there are many
  void make_colors(int n, vector<colorRGB>& on, vector<colorRGB>& off);

 private:
  // most groups of notes that get separate colors instead of a gradient
  static constexpr int max_picked = 3;

  struct hue_group {
    colorLAB color;
    // share of the image
    double weight;
  };
  struct gradient_hue {
    double a;
    double b;
    // how much of the gradient leads up to it, relative to its distance
    double stretch;
  };
  // range of lightness for resting notes, and how much lighter sounding ones are
  struct note_style {
    double first_l;
    double last_l;
    double on_shift;
    bool only_vivid;
    bool is_dark() const { return last_l < 50; }
    bool is_pale() const { return first_l >= 80; }
    bool is_deep() const { return last_l <= 64; }
  };
  static constexpr note_style styles[] = {
      {22, 42, 22, false}, {58, 74, 20, false}, {80, 92, -22, false}, {48, 64, 22, true}};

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
  // a group for each hue of the image, however dark or faint; false if there are none
  bool find_vivid_groups(const vector<colorRGB>& image);
  void set_brightness(double level);
  // share of the background it can be told apart from
  double find_readability(const colorLAB& col) const;
  // finds the color for sounding notes, false if it wouldn't look like the same hue
  bool find_on_color(const colorLAB& off, double shift, colorLAB& on) const;
  vector<shade> make_shades(const note_style& style) const;
  // how different two pairs of colors are
  static double find_gap(const shade& a, const shade& b);
  vector<shade> pick_shades(const vector<shade>& shades, int n);
  void find_gradient_hues(const vector<colorRGB>& image);
  // n colors through the hues of the image, from dark to light
  vector<shade> make_gradient(const note_style& style, int n) const;
  static double find_length(const vector<shade>& gradient);

  std::mt19937 rng;
  // darker and more saturated
  bool deep;
  bool vivid;
  vector<hue_group> groups;
  // each palette favors other hues
  vector<double> hue_appeal;
  vector<palette_background> background;
  // the background at a brightness of the image
  vector<colorLAB> behind;
  vector<shade> shades;
  vector<gradient_hue> gradient_hues;
  const note_style* chosen_style = &styles[0];
  // share of the image that isn't grey
  double colorful_share = 0;
  double brightness = 1;
};
