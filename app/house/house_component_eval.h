#pragma once

#include <optional>
#include <string>
#include <vector>

#include "house/house_measurement.h"

namespace sketchcad::house_ai {

// Offline component-pipeline metric for declarations: counts component use,
// component roofs, legacy roof objects and optionally verifies dimensions
// against a measurement brief. It does not judge visual similarity.
struct HouseComponentEval {
  bool compiles = false;
  std::string error;
  int component_instances = 0;
  int component_roofs = 0;
  int legacy_roof_objects = 0;
  int windows = 0;
  int doors = 0;
  bool dimensions_checked = false;
  bool dimensions_match = false;
  double component_score = 0.0;
  std::vector<std::string> issues;
};

HouseComponentEval evaluate_component_declaration(
    const std::string& declaration,
    const std::optional<HouseMeasurementBrief>& expected = std::nullopt);

}  // namespace sketchcad::house_ai
