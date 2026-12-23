#pragma once

#include <cstdint>

// positions and lengths within a measure count parts of a 64th, a whole number of which make up every tuplet
// of up to 15 notes
inline constexpr int unit_64th = 45045;

// notes of one type written in place of a different number of them
struct tuplet {
  int begin;
  int len;
  int actual;  // notes of the type that fill it
  int normal;  // notes of the type that would take as long outside of it
  int unit;    // written length of the type
  int hand;

  bool operator==(const tuplet& other) const = default;

  int end() const { return begin + len; }
  bool has_inside(int pos) const { return pos > begin && pos < end(); }

  // lengths inside the tuplet as written, from how long they last, and the other way around
  int to_written(int real) const { return static_cast<int64_t>(real) * actual / normal; }
  int to_real(int written) const { return static_cast<int64_t>(written) * normal / actual; }
};
