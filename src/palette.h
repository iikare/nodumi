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
  // a color of the image at another lightness
  struct shade {
    colorLAB color;
    int group;
    double readability;
    // preference for common colors close to their own lightness
    double likeness;
  };

  void find_groups(const vector<colorRGB>& image);
  void set_brightness(double level);
  double find_readability(const colorLAB& col) const;
  vector<shade> make_shades(int group, double first_l, double last_l,
                            const vector<double>& chroma_scales) const;
  vector<shade> make_note_shades(bool light) const;
  vector<shade> pick_shades(int n);
  // color for sounding notes, different from others
  colorLAB find_on_color(const shade& off, const vector<colorLAB>& others) const;

  std::mt19937 rng;
  vector<hue_group> groups;
  vector<palette_background> background;
  // the background at a brightness of the image
  vector<colorLAB> behind;
  vector<shade> shades;
  double brightness = 1;
  // whether notes are lighter than the image
  bool light_notes = true;
};
