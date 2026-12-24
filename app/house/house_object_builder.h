#pragma once

#include <TopoDS_Shape.hxx>

#include <map>
#include <string>

#include "sketchcad/house_levels.h"
#include "sketchcad/house_object_library.h"

namespace sketchcad {

struct HouseObjectBuildResult {
  bool ok = false;
  TopoDS_Shape shape;
  std::string error;
  // True when the local shape was built through the component library (M9b).
  bool component_backed = false;
};

// Loads type.source (a .sketchcad file under root) and builds its OCCT
// geometry. The source file is authoritative; no procedural fallback exists.
HouseObjectBuildResult build_house_object_shape(const HouseObjectType& type,
                                                const std::string& root);

// Builds the source with plan parameter overrides applied (no placement).
HouseObjectBuildResult build_house_object_shape(
    const HouseObjectType& type, const std::string& root,
    const std::map<std::string, std::string>& overrides);

// Places the file geometry as a plan object on a wall: width/height scale,
// offset along the wall, sill above the level elevation and centering through
// the wall thickness. Local file Y becomes world Z.
HouseObjectBuildResult build_house_object_shape(const HouseObjectType& type,
                                                const std::string& root,
                                                const HousePlanObject& object,
                                                const PlanWall& wall,
                                                double floor_elevation);

// Floor-plan variant: the file is scaled to width/depth/height, centered on
// object.x/object.y and its bottom is placed at floor_elevation + object.sill.
HouseObjectBuildResult build_house_object_shape(const HouseObjectType& type,
                                                const std::string& root,
                                                const HousePlanObject& object,
                                                double floor_elevation);

}  // namespace sketchcad
