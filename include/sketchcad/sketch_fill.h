#pragma once

#include <optional>
#include <span>
#include <vector>

#include "sketchcad/sketch.h"

namespace sketchcad {

struct DiamondFillParams {
  double step_x = 20;
  double step_y = 20;
  double width = 8;
  double height = 8;
  double margin = 2;
};

// Builds a sketch of diamond holes inside the closed profiles of `boundary`.
// The boundary itself is not copied. Empty seeds fill every closed profile;
// seeds choose the faces whose contours contain those entities.
std::optional<Sketch> diamond_fill(const Sketch& boundary,
                                   std::span<const EntityId> seeds,
                                   const DiamondFillParams& params);

}  // namespace sketchcad
