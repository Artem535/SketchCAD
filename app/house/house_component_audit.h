#pragma once

#include <array>
#include <string>
#include <vector>

#include "sketchcad/house_component.h"
#include "sketchcad/house_levels.h"

namespace sketchcad {

// Resolves and builds a component project without depending on legacy object
// labels. Legacy projects without component_root are valid and audited as
// zero-component projects.
struct HouseComponentAudit {
  bool ok = false;
  std::string error;
  int instances = 0;
  int anchored_instances = 0;
  int unique_components = 0;
  bool has_bounds = false;
  std::array<double, 3> min{0, 0, 0};
  std::array<double, 3> max{0, 0, 0};
  std::vector<std::string> warnings;
};

HouseComponentAudit audit_house_components(
    const HouseProject& house, const HouseComponentLibrary& library);

}  // namespace sketchcad
