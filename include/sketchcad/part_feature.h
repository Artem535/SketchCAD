#pragma once

#include <cmath>

namespace sketchcad {
inline bool valid_extrusion_height(double height) {
  return std::isfinite(height) && height > 1e-5 && height <= 1e6;
}
}  // namespace sketchcad
