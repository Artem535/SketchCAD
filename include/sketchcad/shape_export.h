#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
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

// Optional metadata for one exported object. `name` is the object name and
// `color` is #RRGGBBAA. `material` is the project layer name kept for callers;
// 3MF colour groups have no name, so it is not written as a resource. Empty
// fields fall back to the default Body N name and an uncoloured object.
struct ThreeMfStyle {
  std::string name;
  std::string material;
  std::string color;
};

bool write_3mf_styles(const std::vector<TopoDS_Shape>& shapes,
                      const std::vector<ThreeMfStyle>& styles,
                      const std::string& path);

// One part of a print-project object. The shape index refers to the shapes
// passed to write_3mf_print_project. `rotation` is X, then Y, then Z about the
// shape's bounding-box centre, followed by `translation` in millimetres; this
// matches the assembly workspace convention. `filament` is the 1-based print
// extruder/filament slot.
struct ThreeMfPrintPart {
  std::size_t shape = 0;
  std::array<double, 3> translation{0, 0, 0};
  std::array<double, 3> rotation{0, 0, 0};
  std::string name;
  int filament = 1;
};

// One print plate holding one multi-part object. `name` and `filament` apply to
// the whole object; parts may use their own filaments. The coordinates of all
// parts are plate-local; the writer centres nothing and rejects geometry
// outside the bed, lifting each plate so its lowest point rests at Z=0.
struct ThreeMfPrintPlate {
  std::string name;
  int filament = 1;
  std::vector<ThreeMfPrintPart> parts;
};

// Writes a Bambu Studio / OrcaSlicer project (3MF production extension, one
// object per plate, one wrapper object per plate, mesh files under
// 3D/Objects) with plate ordering in the given vector. The project settings
// JSON must describe a bed matching `bed_width`/`bed_depth`/`bed_height` and
// the same number of filaments as `filament_count`; colours and material
// presets come from that project profile. Returns false for invalid input,
// a part outside the bed, or a failed write.
bool write_3mf_print_project(const std::vector<TopoDS_Shape>& shapes,
                             const std::vector<ThreeMfPrintPlate>& plates,
                             int filament_count,
                             double bed_width, double bed_depth,
                             double bed_height,
                             std::string_view project_settings_json,
                             const std::string& path);

// One basematerial per body (hex #RRGGBBAA); colors shorter than shapes
// fall back to a default palette.
bool write_3mf(const std::vector<TopoDS_Shape>& shapes,
               const std::vector<std::string>& colors,
               const std::string& path);

}  // namespace sketchcad
