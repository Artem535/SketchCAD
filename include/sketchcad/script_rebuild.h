#pragma once

#include <array>
#include <string>
#include <variant>
#include <vector>

#include <TopoDS_Shape.hxx>

#include "sketchcad/script_model.h"
#include "sketchcad/shape_export.h"

namespace sketchcad {

// One-shot geometry of a parsed script. The shape is a compound; `solids`
// holds the checked bodies and `volume` their total.
struct ScriptBuild {
  TopoDS_Shape shape;
  std::vector<TopoDS_Shape> solids;
  double volume = 0;
  std::array<double, 6> bounds{};
};

using ScriptBuildResult = std::variant<ScriptBuild, ScriptFailure>;

ScriptBuildResult build_script_model(const ScriptProgram& program);

}  // namespace sketchcad
