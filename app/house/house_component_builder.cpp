#include "house/house_component_builder.h"

#include <BRepBuilderAPI_Transform.hxx>
#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>
#include <cmath>
#include <fstream>
#include <gp_Ax1.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>
#include <iomanip>
#include <map>
#include <numbers>
#include <optional>
#include <sstream>
#include <string>
#include <variant>
#include <vector>

#include "sketchcad/extrusion.h"
#include "sketchcad/part_rebuild.h"
#include "sketchcad/project_io.h"

namespace sketchcad {
namespace {

HouseComponentError builder_error(const std::string& path,
                                  const std::string& text,
                                  const std::string& parameter = {}) {
  HouseComponentError error;
  error.message = "instance '" + path + "': " + text;
  error.instance_path = path;
  error.parameter = parameter;
  return error;
}

std::string format_number(double value) {
  std::ostringstream output;
  output << std::fixed << std::setprecision(17) << value;
  std::string text = output.str();
  const std::size_t dot = text.find('.');
  if (dot != std::string::npos) {
    while (text.size() > dot + 1 && text.back() == '0') text.pop_back();
    if (text.back() == '.') text.pop_back();
  }
  return text;
}

std::string cache_key(const HouseComponentDefinition& definition,
                      const std::map<std::string, double>& parameters) {
  std::ostringstream key;
  key << definition.id << '\n'
      << definition.version << '\n'
      << definition.source_path.string() << '\n';
  for (const auto& [name, value] : parameters) {
    key << name << '=' << std::setprecision(17) << value << '\n';
  }
  return key.str();
}

std::optional<TopoDS_Shape> build_local_shape(
    const HouseComponentDefinition& definition,
    const std::map<std::string, double>& parameters, std::string* error) {
  std::ifstream file(definition.source_path, std::ios::binary);
  if (!file) {
    *error = "cannot read source '" + definition.source_path.string() + "'";
    return std::nullopt;
  }
  std::ostringstream buffer;
  buffer << file.rdbuf();
  const auto decoded = decode_project(buffer.str());
  if (const auto* decode_error = std::get_if<ProjectError>(&decoded)) {
    *error = "cannot decode source '" + definition.source_path.string() +
             "' (" + std::to_string(static_cast<int>(*decode_error)) + ")";
    return std::nullopt;
  }
  const ProjectData& project = std::get<ProjectData>(decoded);
  if (project.part) {
    PartDefinition part = *project.part;
    for (PartParameter& parameter : part.parameters) {
      const auto value = parameters.find(parameter.name);
      if (value == parameters.end()) {
        *error =
            "source parameter '" + parameter.name + "' has no resolved value";
        return std::nullopt;
      }
      parameter.expression = format_number(value->second);
    }
    const auto rebuilt = rebuild_part(part);
    if (const auto* failure = std::get_if<PartFailure>(&rebuilt)) {
      *error = "part rebuild failed (reason " +
               std::to_string(static_cast<int>(failure->reason)) + ")";
      return std::nullopt;
    }
    TopoDS_Shape shape = std::get<PartBuild>(rebuilt).body.shape;
    if (shape.IsNull()) {
      *error = "source rebuilt to an empty shape";
      return std::nullopt;
    }
    return shape;
  }
  if (project.extrusion_height) {
    const auto extruded =
        extrude(project.sketch, *project.extrusion_height, true);
    if (const auto* extrusion = std::get_if<Extrusion>(&extruded)) {
      if (extrusion->shape.IsNull()) {
        *error = "source extrusion is empty";
        return std::nullopt;
      }
      return extrusion->shape;
    }
    *error = "source extrusion failed";
    return std::nullopt;
  }
  *error = "source has no 3D geometry";
  return std::nullopt;
}

TopoDS_Shape transformed_shape(const TopoDS_Shape& shape,
                               const std::array<double, 3>& translation,
                               const std::array<double, 3>& rotation) {
  if (shape.IsNull()) return shape;
  if (translation == std::array<double, 3>{0, 0, 0} &&
      rotation == std::array<double, 3>{0, 0, 0})
    return shape;
  for (const double value : translation)
    if (!std::isfinite(value)) return shape;
  for (const double value : rotation)
    if (!std::isfinite(value)) return shape;
  const double radians = std::numbers::pi_v<double> / 180.0;
  gp_Trsf rotate_x;
  gp_Trsf rotate_y;
  gp_Trsf rotate_z;
  rotate_x.SetRotation(gp_Ax1(gp_Pnt(0, 0, 0), gp_Dir(1, 0, 0)),
                       rotation[0] * radians);
  rotate_y.SetRotation(gp_Ax1(gp_Pnt(0, 0, 0), gp_Dir(0, 1, 0)),
                       rotation[1] * radians);
  rotate_z.SetRotation(gp_Ax1(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)),
                       rotation[2] * radians);
  const gp_Trsf rotation_transform = rotate_z * rotate_y * rotate_x;
  gp_Trsf translation_transform;
  translation_transform.SetTranslation(
      gp_Vec(translation[0], translation[1], translation[2]));
  const gp_Trsf transform = translation_transform * rotation_transform;
  BRepBuilderAPI_Transform moved(shape, transform, true);
  if (!moved.IsDone() || moved.Shape().IsNull()) return shape;
  return moved.Shape();
}

TopoDS_Shape compose_node(const HouseComponentGeometry& geometry) {
  BRep_Builder builder;
  TopoDS_Compound compound;
  builder.MakeCompound(compound);
  if (!geometry.shape.IsNull()) builder.Add(compound, geometry.shape);
  for (const HouseComponentGeometry& child : geometry.children) {
    const TopoDS_Shape child_shape = compose_node(child);
    if (!child_shape.IsNull()) builder.Add(compound, child_shape);
  }
  return transformed_shape(compound, geometry.translation, geometry.rotation);
}

bool finite_transform(const ResolvedHouseComponent& instance) {
  for (const double value : instance.translation)
    if (!std::isfinite(value)) return false;
  for (const double value : instance.rotation)
    if (!std::isfinite(value)) return false;
  return true;
}

}  // namespace

HouseComponentBuildResult HouseComponentBuilder::build(
    const ResolvedHouseComponent& instance,
    const HouseComponentLibrary& library) {
  return build_node(instance, library, {});
}

HouseComponentBuildResult HouseComponentBuilder::build_node(
    const ResolvedHouseComponent& instance,
    const HouseComponentLibrary& library, const std::string& parent_path) {
  if (!finite_transform(instance)) {
    return builder_error(parent_path.empty()
                             ? instance.instance_id
                             : parent_path + "/" + instance.instance_id,
                         "non-finite component transform");
  }
  const std::string instance_path =
      parent_path.empty() ? instance.instance_id
                          : parent_path + "/" + instance.instance_id;
  const HouseComponentDefinition* definition =
      library.find(instance.component_id, instance.version);
  if (!definition) {
    return builder_error(instance_path,
                         "unknown component '" + instance.component_id +
                             "' version '" + instance.version + "'");
  }
  const std::string key = cache_key(*definition, instance.parameters);
  TopoDS_Shape local_shape;
  const auto cached = local_shapes_.find(key);
  if (cached != local_shapes_.end()) {
    local_shape = cached->second;
  } else {
    std::string error;
    const std::optional<TopoDS_Shape> built =
        build_local_shape(*definition, instance.parameters, &error);
    if (!built) return builder_error(instance_path, error);
    local_shape = *built;
    local_shapes_.emplace(key, local_shape);
  }

  HouseComponentGeometry geometry;
  geometry.instance_id = instance.instance_id;
  geometry.use = instance.use;
  geometry.component_id = instance.component_id;
  geometry.version = instance.version;
  geometry.shape = local_shape;
  geometry.materials = instance.materials;
  geometry.translation = instance.translation;
  geometry.rotation = instance.rotation;
  for (const ResolvedHouseComponent& child : instance.children) {
    auto resolved_child = build_node(child, library, instance_path);
    if (const auto* error = std::get_if<HouseComponentError>(&resolved_child))
      return *error;
    geometry.children.push_back(
        std::get<HouseComponentGeometry>(std::move(resolved_child)));
  }
  return geometry;
}

HouseComponentBuildResult HouseComponentBuilder::build_container(
    const HouseComponentInstance& container,
    const HouseComponentLibrary& library,
    const ParameterValues& project_parameters) {
  const auto resolved = resolve_house_component_children(
      container, library, project_parameters);
  if (const auto* failure =
          std::get_if<HouseComponentError>(&resolved))
    return *failure;
  HouseComponentGeometry root;
  root.instance_id = container.id;
  root.use = container.use;
  root.component_id = container.component_id;
  root.version = container.version;
  root.materials = container.materials;
  root.translation = container.translation;
  root.rotation = container.rotation;
  for (const ResolvedHouseComponent& child :
       std::get<std::vector<ResolvedHouseComponent>>(resolved)) {
    auto built = build(child, library);
    if (const auto* failure = std::get_if<HouseComponentError>(&built))
      return *failure;
    root.children.push_back(
        std::get<HouseComponentGeometry>(std::move(built)));
  }
  return root;
}

std::size_t HouseComponentBuilder::cache_size() const {
  return local_shapes_.size();
}

void HouseComponentBuilder::clear_cache() { local_shapes_.clear(); }

TopoDS_Shape compose_house_component_shape(
    const HouseComponentGeometry& geometry) {
  return compose_node(geometry);
}

}  // namespace sketchcad
