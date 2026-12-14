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

struct HoneycombFillParams {
  double cell = 6;       // distance across the flats of one hexagon
  double wall = 1.2;     // strut thickness between neighbouring cells
  double margin = 2;     // border between the hole and the area boundary
  bool flat_top = false; // false: pointy-top hexagons, true: flat-top
};

// Builds a sketch of regular hexagonal holes inside the closed profiles of
// `boundary`. The boundary itself is not copied. Empty seeds fill every closed
// profile; seeds choose the faces whose contours contain those entities.
std::optional<Sketch> honeycomb_fill(const Sketch& boundary,
                                     std::span<const EntityId> seeds,
                                     const HoneycombFillParams& params);

// Axis-aligned rhombi found in the sketch (closed four-line profiles whose
// area is half of their bounding box). The centres and the centre-grid pitch
// are returned per equal size so the drawing can dimension one rhombus and
// the AI can quote its size.
struct DiamondGroup {
  double width = 0;
  double height = 0;
  double pitch_x = 0;
  double pitch_y = 0;
  std::vector<Position> centers;
};
std::vector<DiamondGroup> detect_diamond_groups(const Sketch& sketch);

}  // namespace sketchcad
