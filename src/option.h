#pragma once

#include <filesystem>
#include <vector>

#include "enum.h"

class optionController {
 public:
  optionController();

  void invert(OPTION opt);

  bool invalid(OPTION opt);

  int get(OPTION opt);
  void set(OPTION opt, int value);
  // sets options from a file, also ones that are greyed out, before its notes are loaded
  void load(OPTION opt, int value);

 private:
  // sets the option along with anything outside that mirrors it, false for one that can't be set
  bool apply(OPTION opt, int value);
  // lays the open file out again if it depends on the option
  void update_file(OPTION opt);

  vector<int> opts;
};
