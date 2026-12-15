#pragma once

#include <string>
#include <variant>

#include "sketchcad/sketch.h"

namespace sketchcad {

enum class OffsetJoin {
  kRound,
  kSharp,
};

using SketchOffsetResult = std::variant<Sketch, std::string>;

// Offsets all closed profiles of `source` by `distance` millimetres. Positive
// distance grows the material region (outer loops outward, holes inward);
// negative distance shrinks it. The result is a new Sketch made of closed
// polyline loops. Open or invalid source profiles are rejected.
SketchOffsetResult offset_sketch(const Sketch& source, double distance,
                                 OffsetJoin join = OffsetJoin::kRound);

}  // namespace sketchcad
