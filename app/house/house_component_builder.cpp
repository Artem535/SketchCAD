#include "house/house_component_builder.h"

#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>
#include <algorithm>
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

std::optional<TopoDS_Shape> build_polygon_shell(
    const std::map<std::string, double>& parameters, std::string* error) {
  const auto value = [&](const std::string& name) {
    const auto found = parameters.find(name);
    return found == parameters.end() ? 0.0 : found->second;
  };
  const int count = static_cast<int>(std::llround(value("n")));
  if (count < 3 || count > 16) {
    *error = "house.shell_polygon needs n in [3,16]";
    return std::nullopt;
  }
  const double height = value("height");
  const double thickness = value("wall_thickness");
  if (!(height > 0.0) || !(thickness > 0.0)) {
    *error = "house.shell_polygon needs positive height/wall_thickness";
    return std::nullopt;
  }
  std::vector<gp_Pnt> points;
  points.reserve(static_cast<std::size_t>(count));
  for (int index = 0; index < count; ++index) {
    const double x = value("x" + std::to_string(index));
    const double y = value("y" + std::to_string(index));
    if (!std::isfinite(x) || !std::isfinite(y)) {
      *error = "house.shell_polygon has a non-finite vertex";
      return std::nullopt;
    }
    points.emplace_back(x, y, 0.0);
  }
  double signed_area = 0.0;
  for (int index = 0; index < count; ++index) {
    const gp_Pnt& a = points[static_cast<std::size_t>(index)];
    const gp_Pnt& b = points[static_cast<std::size_t>((index + 1) % count)];
    signed_area += a.X() * b.Y() - b.X() * a.Y();
  }
  if (std::fabs(signed_area) < 1e-6) {
    *error = "house.shell_polygon is degenerate";
    return std::nullopt;
  }
  if (signed_area < 0.0) std::reverse(points.begin(), points.end());
  TopoDS_Shape shell;
  for (int index = 0; index < count; ++index) {
    const gp_Pnt& a = points[static_cast<std::size_t>(index)];
    const gp_Pnt& b = points[static_cast<std::size_t>((index + 1) % count)];
    const double dx = b.X() - a.X();
    const double dy = b.Y() - a.Y();
    const double length = std::sqrt(dx * dx + dy * dy);
    if (!(length > 1e-6)) {
      *error = "house.shell_polygon has a zero-length edge";
      return std::nullopt;
    }
    BRepPrimAPI_MakeBox box(gp_Pnt(0, 0, 0), length, thickness, height);
    gp_Trsf placement;
    placement.SetRotation(gp_Ax1(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)),
                          std::atan2(dy, dx));
    placement.SetTranslationPart(gp_Vec(a.X(), a.Y(), 0.0));
    BRepBuilderAPI_Transform placed(box.Shape(), placement, true);
    if (shell.IsNull()) {
      shell = placed.Shape();
    } else {
      BRepAlgoAPI_Fuse fuse(shell, placed.Shape());
      fuse.Build();
      if (!fuse.IsDone()) {
        *error = "house.shell_polygon fuse failed";
        return std::nullopt;
      }
      shell = fuse.Shape();
    }
  }
  if (shell.IsNull()) {
    *error = "house.shell_polygon produced empty geometry";
    return std::nullopt;
  }
  return shell;
}

std::optional<TopoDS_Shape> build_local_shape(
    const HouseComponentDefinition& definition,
    const std::map<std::string, double>& parameters, std::string* error) {
  if (definition.id == "house.shell_polygon") {
    return build_polygon_shell(parameters, error);
  }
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

using Basis = std::array<double, 9>;

Basis rotation_basis(const std::array<double, 3>& rotation) {
  const double radians = std::numbers::pi_v<double> / 180.0;
  const double cx = std::cos(rotation[0] * radians);
  const double sx = std::sin(rotation[0] * radians);
  const double cy = std::cos(rotation[1] * radians);
  const double sy = std::sin(rotation[1] * radians);
  const double cz = std::cos(rotation[2] * radians);
  const double sz = std::sin(rotation[2] * radians);
  return {cz * cy, cz * sy * sx - sz * cx, cz * sy * cx + sz * sx,
          sz * cy, sz * sy * sx + cz * cx, sz * sy * cx - cz * sx,
          -sy,     cy * sx,                cy * cx};
}

Basis anchor_basis(const HouseComponentAnchor& anchor) {
  return {anchor.x_axis[0], anchor.y_axis[0], anchor.z_axis[0],
          anchor.x_axis[1], anchor.y_axis[1], anchor.z_axis[1],
          anchor.x_axis[2], anchor.y_axis[2], anchor.z_axis[2]};
}

Basis multiply_basis(const Basis& left, const Basis& right) {
  Basis result{};
  for (int row = 0; row < 3; ++row) {
    for (int column = 0; column < 3; ++column) {
      double value = 0.0;
      for (int inner = 0; inner < 3; ++inner)
        value += left[row * 3 + inner] * right[inner * 3 + column];
      result[row * 3 + column] = value;
    }
  }
  return result;
}

std::array<double, 3> apply_basis(const Basis& basis,
                                  const std::array<double, 3>& value) {
  return {basis[0] * value[0] + basis[1] * value[1] + basis[2] * value[2],
          basis[3] * value[0] + basis[4] * value[1] + basis[5] * value[2],
          basis[6] * value[0] + basis[7] * value[1] + basis[8] * value[2]};
}

TopoDS_Shape transformed_shape(const TopoDS_Shape& shape, const Basis& basis,
                               const std::array<double, 3>& translation) {
  if (shape.IsNull()) return shape;
  bool identity = translation == std::array<double, 3>{0, 0, 0};
  for (const double value : basis) {
    if (!std::isfinite(value)) return shape;
  }
  for (const double value : translation)
    if (!std::isfinite(value)) return shape;
  for (int index = 0; index < 9; ++index) {
    const double expected = index / 3 == index % 3 ? 1.0 : 0.0;
    if (std::abs(basis[index] - expected) > 1e-12) identity = false;
  }
  if (identity) return shape;
  gp_Trsf transform;
  transform.SetValues(basis[0], basis[1], basis[2], translation[0],
                      basis[3], basis[4], basis[5], translation[1],
                      basis[6], basis[7], basis[8], translation[2]);
  BRepBuilderAPI_Transform moved(shape, transform, true);
  if (!moved.IsDone() || moved.Shape().IsNull()) return shape;
  return moved.Shape();
}

std::array<double, 3> add_translation(const std::array<double, 3>& left,
                                      const std::array<double, 3>& right) {
  return {left[0] + right[0], left[1] + right[1], left[2] + right[2]};
}

void flatten_node(const HouseComponentGeometry& node, const Basis& parent_basis,
                  const std::array<double, 3>& parent_translation,
                  std::vector<HouseComponentGeometry>* output) {
  const Basis world_basis = multiply_basis(parent_basis, node.basis);
  const std::array<double, 3> shifted =
      apply_basis(parent_basis, node.translation);
  const std::array<double, 3> world_translation =
      add_translation(parent_translation, shifted);
  HouseComponentGeometry flat = node;
  flat.basis = world_basis;
  flat.translation = world_translation;
  flat.children.clear();
  output->push_back(std::move(flat));
  for (const HouseComponentGeometry& child : node.children)
    flatten_node(child, world_basis, world_translation, output);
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
  return transformed_shape(compound, geometry.basis, geometry.translation);
}

void place_in_anchor(HouseComponentGeometry* geometry,
                     const HouseComponentAnchor& anchor) {
  const Basis frame = anchor_basis(anchor);
  const std::array<double, 3> shifted =
      apply_basis(frame, geometry->translation);
  geometry->translation = {anchor.origin[0] + shifted[0],
                           anchor.origin[1] + shifted[1],
                           anchor.origin[2] + shifted[2]};
  geometry->basis = multiply_basis(frame, geometry->basis);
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
  geometry.basis = rotation_basis(instance.rotation);
  geometry.anchor = instance.anchor;
  for (const ResolvedHouseComponent& child : instance.children) {
    auto resolved_child = build_node(child, library, instance_path);
    if (const auto* error = std::get_if<HouseComponentError>(&resolved_child))
      return *error;
    HouseComponentGeometry child_geometry =
        std::get<HouseComponentGeometry>(std::move(resolved_child));
    if (!child.anchor.empty()) {
      const HouseComponentAnchor* anchor = nullptr;
      for (const HouseComponentAnchor& candidate : instance.anchors) {
        if (candidate.id == child.anchor) {
          anchor = &candidate;
          break;
        }
      }
      if (anchor == nullptr)
        return builder_error(instance_path + "/" + child.instance_id,
                             "unknown anchor '" + child.anchor + "'");
      place_in_anchor(&child_geometry, *anchor);
    }
    geometry.children.push_back(std::move(child_geometry));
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
  root.basis = rotation_basis(container.rotation);
  root.anchor = container.anchor;
  for (const ResolvedHouseComponent& child :
       std::get<std::vector<ResolvedHouseComponent>>(resolved)) {
    auto built = build(child, library);
    if (const auto* failure = std::get_if<HouseComponentError>(&built))
      return *failure;
    HouseComponentGeometry geometry =
        std::get<HouseComponentGeometry>(std::move(built));
    if (!child.anchor.empty()) {
      const HouseComponentAnchor* anchor = nullptr;
      for (const HouseComponentAnchor& candidate : container.anchors) {
        if (candidate.id == child.anchor) {
          anchor = &candidate;
          break;
        }
      }
      if (anchor == nullptr)
        return builder_error(container.id + "/" + child.instance_id,
                             "unknown root anchor '" + child.anchor + "'");
      place_in_anchor(&geometry, *anchor);
    }
    root.children.push_back(std::move(geometry));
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

std::vector<HouseComponentGeometry> flatten_house_component_geometry(
    const HouseComponentGeometry& geometry) {
  std::vector<HouseComponentGeometry> result;
  flatten_node(geometry, {1, 0, 0, 0, 1, 0, 0, 0, 1}, {0, 0, 0}, &result);
  return result;
}

}  // namespace sketchcad
