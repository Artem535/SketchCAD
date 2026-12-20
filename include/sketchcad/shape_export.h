#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <vector>

#include <TopoDS_Shape.hxx>

namespace sketchcad {

// Shape export helpers shared by the script dialog and the part workspace.
// Both write a temporary file next to the target and rename it, so a failed
// write never truncates an existing file.

// Binary STL with BRepMesh tessellation (0.1 mm linear, 0.3 rad angular).
bool write_stl(const TopoDS_Shape& shape, const std::string& path);

// STEP via STEPControl_Writer, millimetres, AP214IS.
bool write_step(const TopoDS_Shape& shape, const std::string& path);

// 3MF (ZIP + Core 2015/02) with one millimetre mesh for the whole shape.
bool write_3mf(const TopoDS_Shape& shape, const std::string& path);
// Writes one 3MF object per body so a multi-part layout stays separate.
bool write_3mf(const std::vector<TopoDS_Shape>& shapes,
               const std::string& path);

// Optional metadata for one exported object. `name` is the object name,
// `material` is the basematerial name shared by equal (name, color) pairs, and
// `color` is #RRGGBBAA. Empty fields fall back to the default Body N names and
// an uncolored object.
struct ThreeMfStyle {
  std::string name;
  std::string material;
  std::string color;
};

bool write_3mf_styles(const std::vector<TopoDS_Shape>& shapes,
                      const std::vector<ThreeMfStyle>& styles,
                      const std::string& path);

// One placed instance of a shape in an assembled 3MF. The shape index refers
// to the shapes passed to write_3mf_instances. `rotation` is X, then Y, then Z
// about the shape's bounding-box centre, followed by `translation` in
// millimetres; this matches the assembly workspace convention. An empty
// `name` falls back to the shape's style name, then "Body N".
struct ThreeMfPlacement {
  std::size_t shape = 0;
  std::array<double, 3> translation{0, 0, 0};
  std::array<double, 3> rotation{0, 0, 0};
  std::string name;
};

// Writes one object per placement in assembled world coordinates. Each
// object takes the colour of its shape's style; shared shapes are meshed once
// and their vertices are transformed per placement.
bool write_3mf_instances(const std::vector<TopoDS_Shape>& shapes,
                         const std::vector<ThreeMfStyle>& styles,
                         const std::vector<ThreeMfPlacement>& placements,
                         const std::string& path);

// One basematerial per body (hex #RRGGBBAA); colors shorter than shapes
// fall back to a default palette.
bool write_3mf(const std::vector<TopoDS_Shape>& shapes,
               const std::vector<std::string>& colors,
               const std::string& path);

}  // namespace sketchcad
