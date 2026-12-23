#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "sketchcad/house_levels.h"

namespace sketchcad {

// Programmatic checks of house object invariants. The audit does not depend on
// Qt, OCCT or rendered images; see house-geometry-audit.adoc.
struct HouseGeometryAudit {
  bool compiled = true;
  std::vector<std::string> issues;

  bool ok() const { return issues.empty(); }
};

HouseGeometryAudit audit_house_geometry(const HouseProject& house);
HouseGeometryAudit audit_house_declaration(std::string_view declaration);

}  // namespace sketchcad
