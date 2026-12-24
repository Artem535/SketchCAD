#include "house/house_object_builder.h"

#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_GTransform.hxx>
#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>
#include <Bnd_Box.hxx>
#include <gp_GTrsf.hxx>
#include <gp_Mat.hxx>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <variant>

#include "house/house_component_builder.h"
#include "house/house_component_catalog.h"
#include "sketchcad/extrusion.h"
#include "sketchcad/part_definition.h"
#include "sketchcad/part_rebuild.h"
#include "sketchcad/project_io.h"
#include "sketchcad/script_model.h"
#include "sketchcad/script_rebuild.h"

namespace sketchcad {

namespace {

const char* component_id_for_object(const std::string& type_id) {
  static const std::map<std::string, const char*> mapping = {
      {"window", "window.standard"}, {"glazing", "glazing.panel"},
      {"window_curtain", "window.curtain"}, {"window_trim", "window.trim"},
      {"door_trim", "door.trim"}, {"window_sill", "window.sill"},
      {"door", "door.standard"}, {"entry_door", "door.entry"},
      {"column", "column.plain"}, {"column_base", "column.base"},
      {"roof", "roof.hip"}, {"roof_gable", "roof.gable"},
      {"gable_panel", "gable.panel"}, {"gable_band", "trim.gable_band"},
      {"gable_infill", "gable.infill"}, {"roof_gable_x", "roof.gable_x"},
      {"roof_gable_y", "roof.gable_y"},
      {"roof_trim_gable_y", "roof.trim_gable_y"},
      {"roof_trim_gable_carport", "roof.trim_gable_carport"},
      {"roof_lean_to", "roof.lean_to"},
      {"roof_trim_lean_to", "roof.trim_lean_to"},
      {"roof_gable_carport", "roof.gable_carport"},
      {"carport_roof", "carport.roof"}, {"porch", "porch.assembly"},
      {"porch_deck", "porch.deck"}, {"step", "site.step"},
      {"porch_step", "porch.step"}, {"railing", "trim.railing"},
      {"porch_railing", "porch.railing"},
      {"porch_column", "porch.column"}, {"paving", "site.paving"},
      {"plinth", "site.plinth"}, {"gutter", "gutter.horizontal"},
      {"downspout", "downspout.vertical"}, {"gutter_y", "gutter.y"},
      {"gutter_funnel", "gutter.funnel"},
      {"downspout_elbow", "downspout.elbow"},
      {"chimney", "site.chimney"}, {"chimney_cap", "site.chimney_cap"}};
  const auto found = mapping.find(type_id);
  return found == mapping.end() ? nullptr : found->second;
}

bool is_canonical_object_root(const std::string& root) {
#ifdef SKETCHCAD_SOURCE_DIR
  std::error_code error;
  const auto candidate = std::filesystem::weakly_canonical(root, error);
  if (error) return false;
  const auto expected = std::filesystem::weakly_canonical(
      std::filesystem::path(SKETCHCAD_SOURCE_DIR) / "examples", error);
  return !error && candidate == expected;
#else
  (void)root;
  return true;
#endif
}

bool build_component_object(const HouseObjectType& type,
                            const std::map<std::string, std::string>& overrides,
                            HouseObjectBuildResult* result) {
  const HouseObjectType* canonical = find_house_object_type(type.id);
  if (canonical == nullptr || canonical->source != type.source) return false;
  const char* component_id = component_id_for_object(type.id);
  if (component_id == nullptr) return false;
  std::string library_error;
  const auto library = house_components::load(&library_error);
  if (!library) return false;
  HouseComponentInstance instance;
  instance.id = "root";
  instance.component_id = component_id;
  instance.version = "1.0.0";
  instance.parameters = overrides;
  const auto resolved =
      resolve_house_component_instance(instance, *library, {});
  if (const auto* failure = std::get_if<HouseComponentError>(&resolved))
    return false;
  HouseComponentBuilder builder;
  const auto built =
      builder.build(std::get<ResolvedHouseComponent>(resolved), *library);
  if (const auto* failure = std::get_if<HouseComponentError>(&built))
    return false;
  result->shape =
      compose_house_component_shape(std::get<HouseComponentGeometry>(built));
  if (result->shape.IsNull()) return false;
  result->ok = true;
  result->component_backed = true;
  return true;
}

HouseObjectBuildResult build_house_object_shape_with_overrides(
    const HouseObjectType& type, const std::string& root,
    const std::map<std::string, std::string>& overrides) {
  HouseObjectBuildResult result;
  if (!valid_house_object_type(type)) {
    result.error = "invalid house object type";
    return result;
  }
  if (is_canonical_object_root(root) &&
      build_component_object(type, overrides, &result))
    return result;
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
    if (!overrides.empty()) {
      result.error = "object extrusion does not support parameter overrides: " +
                     path.string();
      return result;
    }
    const auto extruded =
        extrude(project.sketch, *project.extrusion_height, true);
    if (const auto* extrusion = std::get_if<Extrusion>(&extruded)) {
      result.ok = true;
      result.shape = extrusion->shape;
      return result;
    }
    result.error = "object extrusion failed: " + path.string();
    return result;
  }
  if (project.part) {
    PartDefinition part = *project.part;
    for (const auto& [name, expression] : overrides) {
      const auto parameter = std::find_if(
          part.parameters.begin(), part.parameters.end(),
          [&name](const PartParameter& item) { return item.name == name; });
      if (parameter == part.parameters.end()) {
        result.error = "unknown object parameter override '" + name +
                       "': " + path.string();
        return result;
      }
      const auto spec = std::find_if(
          part.parameter_specs.begin(), part.parameter_specs.end(),
          [&name](const PartParameterSpec& item) { return item.name == name; });
      if (spec != part.parameter_specs.end() &&
          spec->role == PartParameterRole::kDerived) {
        result.error = "derived object parameter cannot be overridden '" + name +
                       "': " + path.string();
        return result;
      }
      parameter->expression = expression;
    }
    const auto rebuilt = rebuild_part(part);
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

HouseObjectBuildResult build_script_object(const std::string& script) {
  HouseObjectBuildResult result;
  const auto parsed = parse_script(script);
  if (const auto* failure = std::get_if<ScriptFailure>(&parsed)) {
    result.error = "custom script parse failed: " + failure->message;
    return result;
  }
  const auto built =
      build_script_model(std::get<ScriptProgram>(parsed));
  if (const auto* failure = std::get_if<ScriptFailure>(&built)) {
    result.error = "custom script build failed: " + failure->message;
    return result;
  }
  const auto& build = std::get<ScriptBuild>(built);
  if (build.solids.empty()) {
    result.error = "custom script produced no solids";
    return result;
  }
  if (build.solids.size() == 1) {
    result.shape = build.solids.front();
  } else {
    BRep_Builder builder;
    TopoDS_Compound compound;
    builder.MakeCompound(compound);
    for (const TopoDS_Shape& solid : build.solids) builder.Add(compound, solid);
    result.shape = compound;
  }
  result.ok = true;
  return result;
}

}  // namespace

HouseObjectBuildResult build_house_object_shape(const HouseObjectType& type,
                                                const std::string& root) {
  static const std::map<std::string, std::string> no_overrides;
  return build_house_object_shape_with_overrides(type, root, no_overrides);
}

HouseObjectBuildResult build_house_object_shape(
    const HouseObjectType& type, const std::string& root,
    const std::map<std::string, std::string>& overrides) {
  return build_house_object_shape_with_overrides(type, root, overrides);
}

HouseObjectBuildResult build_house_object_shape(
    const HouseObjectType& type, const std::string& root,
    const HousePlanObject& object, const PlanWall& wall,
    double floor_elevation) {
  HouseObjectBuildResult result;
  if (!valid_house_plan_object(object) || object.type_id != type.id) {
    result.error = "invalid plan object";
    return result;
  }
  if (!object.script.empty()) {
    result = build_script_object(object.script);
    if (!result.ok) return result;
  } else {
    result = build_house_object_shape_with_overrides(type, root,
                                                     object.parameter_overrides);
    if (!result.ok) return result;
  }
  Bnd_Box box;
  BRepBndLib::Add(result.shape, box);
  double min_x = 0, min_y = 0, min_z = 0, max_x = 0, max_y = 0, max_z = 0;
  box.Get(min_x, min_y, min_z, max_x, max_y, max_z);
  const double dx = wall.end.x - wall.start.x;
  const double dy = wall.end.y - wall.start.y;
  const double length = std::sqrt(dx * dx + dy * dy);
  if (!(length > 1e-6) || !(max_x > min_x) || !(max_y > min_y) ||
      !(max_z > min_z) || !std::isfinite(floor_elevation) ||
      !std::isfinite(object.sill)) {
    result.error = "cannot place object: degenerate wall or source geometry";
    return result;
  }
  const double ux = dx / length;
  const double uy = dy / length;
  const double nx = -uy;
  const double ny = ux;
  const double sx = object.width / (max_x - min_x);
  const double sy = object.height / (max_y - min_y);
  const double sz = 1.0;
  const double mid_z = (min_z + max_z) / 2.0;
  const double tx = wall.start.x + ux * object.offset - ux * sx * min_x -
                    nx * sz * mid_z;
  const double ty = wall.start.y + uy * object.offset - uy * sx * min_x -
                    ny * sz * mid_z;
  const double tz = floor_elevation + object.sill - sy * min_y;
  gp_GTrsf transform;
  transform.SetVectorialPart(gp_Mat(ux * sx, 0.0, nx * sz,
                                    uy * sx, 0.0, ny * sz,
                                    0.0, sy, 0.0));
  transform.SetTranslationPart(gp_XYZ(tx, ty, tz));
  BRepBuilderAPI_GTransform placed(result.shape, transform, true);
  if (!placed.IsDone()) {
    result.ok = false;
    result.error = "object placement failed";
    return result;
  }
  result.shape = placed.Shape();
  return result;
}

HouseObjectBuildResult build_house_object_shape(
    const HouseObjectType& type, const std::string& root,
    const HousePlanObject& object, double floor_elevation) {
  HouseObjectBuildResult result;
  if (!valid_house_plan_object(object) || object.type_id != type.id ||
      (type.placement != HouseObjectPlacement::kFloorPlan &&
       type.placement != HouseObjectPlacement::kRoof &&
       type.placement != HouseObjectPlacement::kFacade &&
       type.placement != HouseObjectPlacement::kHouse)) {
    result.error = "invalid floor plan object";
    return result;
  }
  if (!object.script.empty()) {
    result = build_script_object(object.script);
    if (!result.ok) return result;
  } else {
    result = build_house_object_shape_with_overrides(type, root,
                                                     object.parameter_overrides);
    if (!result.ok) return result;
  }
  Bnd_Box box;
  BRepBndLib::Add(result.shape, box);
  double min_x = 0, min_y = 0, min_z = 0, max_x = 0, max_y = 0, max_z = 0;
  box.Get(min_x, min_y, min_z, max_x, max_y, max_z);
  if (!(max_x > min_x) || !(max_y > min_y) || !(max_z > min_z) ||
      !std::isfinite(floor_elevation) || !std::isfinite(object.sill)) {
    result.error = "cannot place floor object: degenerate source geometry";
    return result;
  }
  const double sx = object.width / (max_x - min_x);
  const double sy = object.depth / (max_y - min_y);
  const double sz = object.height / (max_z - min_z);
  const double tx = object.x - sx * (min_x + max_x) / 2.0;
  const double ty = object.y - sy * (min_y + max_y) / 2.0;
  const double tz = floor_elevation + object.sill - sz * min_z;
  gp_GTrsf transform;
  transform.SetVectorialPart(gp_Mat(sx, 0.0, 0.0,
                                    0.0, sy, 0.0,
                                    0.0, 0.0, sz));
  transform.SetTranslationPart(gp_XYZ(tx, ty, tz));
  BRepBuilderAPI_GTransform placed(result.shape, transform, true);
  if (!placed.IsDone()) {
    result.ok = false;
    result.error = "floor object placement failed";
    return result;
  }
  result.shape = placed.Shape();
  return result;
}

}  // namespace sketchcad
