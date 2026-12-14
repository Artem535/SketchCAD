#pragma once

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

// One basematerial per body (hex #RRGGBBAA); colors shorter than shapes
// fall back to a default palette.
bool write_3mf(const std::vector<TopoDS_Shape>& shapes,
               const std::vector<std::string>& colors,
               const std::string& path);

}  // namespace sketchcad
