#pragma once

#include <optional>
#include <string>
#include <vector>

#include "sketchcad/sketch.h"

namespace sketchcad {

struct HouseShellPolygonOptions {
  double wall_height = 3000.0;
  double wall_thickness = 200.0;
  std::string material = "plaster_beige";
  std::string alias = "shell";
};

// Builds the house-decl component line for a confirmed outer contour. The
// polygon is normalised to start at (0,0); a repeated closing vertex is
// dropped. Up to 16 vertices are supported. An invalid contour returns
// std::nullopt.
std::optional<std::string> house_shell_polygon_component_line(
    const std::vector<Position>& vertices,
    const HouseShellPolygonOptions& options = {});

// Extracts one simple closed polygon from non-construction sketch lines.
// Dimensions, constraints and construction geometry are ignored. Multiple
// loops, open chains and curved entities are rejected for now.
std::optional<std::vector<Position>> closed_sketch_contour(
    const Sketch& sketch);

}  // namespace sketchcad
