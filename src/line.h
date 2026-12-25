#pragma once

class lineData {
 public:
  // NOT absolute coordinates, only relative
  unsigned int idx;
  double x_l;
  int y_l;
  double x_r;
  int y_r;
  bool in_progress = false;
  // note it leads to, or -1 if it ends with its own
  int next = -1;
};
