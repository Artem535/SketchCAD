#include "house/house_object_builder.h"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <variant>

#include "sketchcad/extrusion.h"
#include "sketchcad/part_rebuild.h"
#include "sketchcad/project_io.h"

namespace sketchcad {

HouseObjectBuildResult build_house_object_shape(const HouseObjectType& type,
                                                const std::string& root) {
  HouseObjectBuildResult result;
  if (!valid_house_object_type(type)) {
    result.error = "invalid house object type";
    return result;
  }
  const std::filesystem::path path = std::filesystem::path(root) / type.source;
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    result.error = "cannot read object source: " + path.string();
    return result;
  }
  std::ostringstream buffer;
  buffer << file.rdbuf();
  const std::string bytes = buffer.str();
  const auto decoded = decode_project(bytes);
  if (const auto* error = std::get_if<ProjectError>(&decoded)) {
    result.error = "cannot decode object source: " + path.string() +
                   " (" + std::to_string(static_cast<int>(*error)) + ")";
    return result;
  }
  const ProjectData& project = std::get<ProjectData>(decoded);
  if (project.extrusion_height && *project.extrusion_height > 0.0) {
    const auto extruded = extrude(project.sketch, *project.extrusion_height);
    if (const auto* extrusion = std::get_if<Extrusion>(&extruded)) {
      result.ok = true;
      result.shape = extrusion->shape;
      return result;
    }
    result.error = "object extrusion failed: " + path.string();
    return result;
  }
  if (project.part) {
    const auto rebuilt = rebuild_part(*project.part);
    if (const auto* build = std::get_if<PartBuild>(&rebuilt)) {
      result.ok = true;
      result.shape = build->body.shape;
      return result;
    }
    result.error = "object part rebuild failed: " + path.string();
    return result;
  }
  result.error = "object source has no 3D geometry: " + path.string();
  return result;
}

}  // namespace sketchcad
