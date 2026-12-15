#pragma once

#include <TopoDS_Shape.hxx>

#include <cstddef>
#include <span>
#include <vector>

namespace sketchcad {

// One placed assembly shape with its check mode. `exact` is true for a B-Rep
// solid body; imported STL shells set it false and are checked by AABB only.
struct AssemblyCheckShape {
  TopoDS_Shape shape;
  bool exact = true;
};

struct AssemblyInterference {
  std::size_t first = 0;
  std::size_t second = 0;
  double volume = 0;
  // False means the pair was only flagged by overlapping AABBs.
  bool exact = true;
};

// Returns visible shape pairs that interfere. Body pairs use an exact OCCT
// common volume; pairs with an STL component/check failure are reported with
// `exact = false` and zero volume. Pairs whose AABBs only touch are ignored.
std::vector<AssemblyInterference> find_assembly_interference(
    std::span<const AssemblyCheckShape> components,
    double volume_tolerance = 1e-6);

}  // namespace sketchcad
