#pragma once

#include <array>
#include <string>
#include <variant>
#include <vector>

#include <TopoDS_Shape.hxx>

#include "sketchcad/script_model.h"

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

// Binary STL via StlAPI_Writer; writes a temporary file and renames it so a
// failed write never truncates an existing file.
bool write_stl(const TopoDS_Shape& shape, const std::string& path);

}  // namespace sketchcad
