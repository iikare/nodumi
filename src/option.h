#pragma once

#include <filesystem>
#include <vector>

#include "enum.h"

// DISPLAY_BAR has its own
OPTION get_glow_option(int display_mode);

class optionController {
 public:
  optionController();

  void invert(OPTION opt);

  bool invalid(OPTION opt);

  int get(OPTION opt);
  void set(OPTION opt, int value);
  // sets options from a file, also ones that are greyed out, before its notes are loaded
  void load(OPTION opt, int value);
  // sets the levels of the image to values that change nothing
  void reset_levels();

 private:
  // sets the option along with anything outside that mirrors it, false for one that can't be set
  bool apply(OPTION opt, int value);
  // lays the open file out again if it depends on the option
  void update_file(OPTION opt);

  vector<int> opts;
};
