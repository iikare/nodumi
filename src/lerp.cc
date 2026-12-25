#include "lerp.h"

#include <algorithm>
#include <cmath>

double smooth_step(double ratio) {
  ratio = std::clamp(ratio, 0.0, 1.0);
  return ratio * ratio * (3 - 2 * ratio);
}

double ease_cubic(double ratio) {
  ratio = std::clamp(ratio, 0.0, 1.0);
  const double left = 1 - ratio;
  return ratio < 0.5 ? 4 * ratio * ratio * ratio : 1 - 4 * left * left * left;
}

double scaleInterpolationRatio(double ratio, int type) {
  switch (type) {
    case INT_CIRCULAR:
      return sqrt(1 - pow(ratio, 2));
    case INT_ICIRCULAR:
      return 1 - sqrt(1 - pow(ratio, 2));
    case INT_ISINE:
      return 1 - sin(ratio * M_PI / 2);
    case INT_SINE:
      return sin(ratio * M_PI / 2);
    case INT_SSTEP:
      if (ratio < 0.5) {
        return 12 * pow(ratio, 2) - 16 * pow(ratio, 3);
      }
      return 1 - (12 * pow(ratio - 0.5, 2) - 16 * pow(ratio - 0.5, 3));
    case INT_QUADRATIC:
      return pow(ratio, 2);
    case INT_IQUADRATIC:
      return 1 - pow(ratio, 2);
    case INT_ILINEAR:
      return 1 - ratio;
    default:
      // INT_LINEAR
      return ratio;
  }
}

float floatLERP(float a, float b, double ratio, int type) {
  ratio = scaleInterpolationRatio(ratio, type);

  return a * ratio + b * (1.0 - ratio);
}
