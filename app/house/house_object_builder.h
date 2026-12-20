#pragma once

#include <TopoDS_Shape.hxx>

#include <string>

#include "sketchcad/house_object_library.h"

namespace sketchcad {

struct HouseObjectBuildResult {
  bool ok = false;
  TopoDS_Shape shape;
  std::string error;
};

// Loads type.source (a .sketchcad file under root) and builds its OCCT
// geometry. The source file is authoritative; no procedural fallback exists.
HouseObjectBuildResult build_house_object_shape(const HouseObjectType& type,
                                                const std::string& root);

}  // namespace sketchcad
