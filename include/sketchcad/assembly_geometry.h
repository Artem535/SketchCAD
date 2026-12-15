#pragma once

#include <TopoDS_Shape.hxx>

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace sketchcad {

// One connected shell of an imported STL. STL geometry is kept as a mesh
// shape (per-facet faces with shared edges), never converted to a solid.
struct StlShell {
  TopoDS_Shape shape;
  std::array<double, 6> bounds{};
};

struct StlImportResult {
  std::vector<StlShell> shells;
  std::string error;
};

// Reads binary or ASCII STL, merges coincident vertices at a small tolerance
// and splits it into connected shells. The shell order follows the first
// triangle of each shell in the file, so storing an index is deterministic for
// an unchanged file. A missing or invalid file always returns an error and no
// shells.
StlImportResult read_stl_shells(const std::string& path);

std::optional<std::array<double, 6>> shape_bounds(const TopoDS_Shape& shape);

struct AssemblyReference;

// True when `reference` (in the body's original local coordinates) describes an
// existing vertex, straight edge or cylindrical axis, or planar face of the
// B-Rep body within `tolerance` millimetres.
bool assembly_reference_matches_shape(const TopoDS_Shape& body,
                                      const AssemblyReference& reference,
                                      double tolerance = 1e-3);

// Rigid placement used by the assembly workspace. The shape rotates about the
// centre of its bounding box (X, then Y, then Z, in degrees, around world
// axes), then translates by `translation` in model millimetres. Identity
// leaves the component where it was.
std::optional<TopoDS_Shape> place_assembly_shape(
    const TopoDS_Shape& shape, const std::array<double, 6>& bounds,
    const std::array<double, 3>& translation,
    const std::array<double, 3>& rotation);

}  // namespace sketchcad
