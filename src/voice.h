#pragma once

#include <vector>

// notes of one stave sounding over the same span
struct voice_group {
  int stave;
  int begin;
  int end;
  float pitch;  // mean sheetY
  int lo;
  int hi;
  int count;
  int voice;
  bool tied;  // over the next barline
};

// gives each group the upper or lower voice of its stave, or returns false when one voice reads better
bool split_voices(std::vector<voice_group*>& groups);
