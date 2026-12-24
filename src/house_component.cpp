#include "sketchcad/house_component.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <rfl/json.hpp>
#include <set>
#include <sstream>
#include <string>
#include <system_error>
#include <tuple>
#include <utility>

#include "sketchcad/project_io.h"

namespace sketchcad {
namespace {

constexpr int kMaxComponentDepth = 64;
constexpr int kMaxComponentInstances = 4096;

struct AnchorWire {
  rfl::Field<"id", std::string> id;
  rfl::Field<"origin", std::optional<std::array<double, 3>>> origin;
  rfl::Field<"x", std::optional<std::array<double, 3>>> x;
  rfl::Field<"y", std::optional<std::array<double, 3>>> y;
  rfl::Field<"z", std::optional<std::array<double, 3>>> z;
  rfl::Field<"origin_expr", std::optional<std::array<std::string, 3>>>
      origin_expr;
  rfl::Field<"x_expr", std::optional<std::array<std::string, 3>>> x_expr;
  rfl::Field<"y_expr", std::optional<std::array<std::string, 3>>> y_expr;
  rfl::Field<"z_expr", std::optional<std::array<std::string, 3>>> z_expr;
};

bool evaluate_anchor_vector(
    const std::optional<std::array<double, 3>>& static_value,
    const std::optional<std::array<std::string, 3>>& expressions,
    const ParameterValues& parameters, std::array<double, 3>* output) {
  if (static_value.has_value() == expressions.has_value()) return false;
  if (static_value.has_value()) {
    for (const double value : *static_value)
      if (!std::isfinite(value)) return false;
    *output = *static_value;
    return true;
  }
  for (int index = 0; index < 3; ++index) {
    const auto evaluated =
        evaluate_expression(expressions->at(static_cast<std::size_t>(index)),
                            parameters);
    const auto* number = std::get_if<double>(&evaluated);
    if (number == nullptr || !std::isfinite(*number)) return false;
    (*output)[static_cast<std::size_t>(index)] = *number;
  }
  return true;
}

struct UseWire {
  rfl::Field<"id", std::string> id;
  rfl::Field<"component", std::string> component;
  rfl::Field<"version", std::string> version;
};

struct ManifestWire {
  rfl::Field<"id", std::string> id;
  rfl::Field<"version", std::string> version;
  rfl::Field<"title", std::string> title;
  rfl::Field<"category", std::string> category;
  rfl::Field<"source", std::string> source;
  rfl::Field<"legacy_object_id", std::optional<std::string>> legacy_object_id;
  rfl::Field<"anchors", std::optional<std::vector<AnchorWire>>> anchors;
  rfl::Field<"material_slots", std::optional<std::vector<std::string>>>
      material_slots;
  rfl::Field<"uses", std::optional<std::vector<UseWire>>> uses;
};

bool valid_segment(std::string_view value, bool allow_dash = false) {
  if (value.empty() || value.size() > 64) return false;
  const char first = value.front();
  if (!(first >= 'a' && first <= 'z')) return false;
  for (const char character : value) {
    const bool alpha = character >= 'a' && character <= 'z';
    const bool digit = character >= '0' && character <= '9';
    if (!alpha && !digit && character != '_' &&
        !(allow_dash && character == '-'))
      return false;
  }
  return true;
}

bool valid_component_id(std::string_view value) {
  if (value.empty() || value.size() > 128) return false;
  std::size_t begin = 0;
  while (begin <= value.size()) {
    const std::size_t end = value.find('.', begin);
    const std::string_view segment = value.substr(
        begin,
        end == std::string_view::npos ? std::string_view::npos : end - begin);
    if (!valid_segment(segment)) return false;
    if (end == std::string_view::npos) break;
    begin = end + 1;
  }
  return true;
}

bool valid_version(std::string_view value) {
  if (value.empty() || value.size() > 64) return false;
  int parts = 0;
  std::size_t begin = 0;
  while (begin <= value.size()) {
    const std::size_t end = value.find('.', begin);
    const std::string_view part = value.substr(
        begin,
        end == std::string_view::npos ? std::string_view::npos : end - begin);
    if (part.empty() || part.size() > 9) return false;
    if (part.size() > 1 && part.front() == '0') return false;
    for (const char character : part) {
      if (character < '0' || character > '9') return false;
    }
    ++parts;
    if (end == std::string_view::npos) break;
    begin = end + 1;
  }
  return parts == 3;
}

bool valid_title(std::string_view value) {
  return !value.empty() && value.size() <= 200;
}

bool valid_source(std::string_view value) {
  if (value.empty()) return false;
  const std::filesystem::path path{std::string(value)};
  if (path.is_absolute()) return false;
  for (const auto& part : path) {
    if (part == "..") return false;
  }
  return true;
}

double dot(const std::array<double, 3>& a, const std::array<double, 3>& b) {
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

std::array<double, 3> cross(const std::array<double, 3>& a,
                            const std::array<double, 3>& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2],
          a[0] * b[1] - a[1] * b[0]};
}

bool finite(const std::array<double, 3>& value) {
  return std::isfinite(value[0]) && std::isfinite(value[1]) &&
         std::isfinite(value[2]);
}

bool valid_anchor_frame(const HouseComponentAnchor& anchor) {
  constexpr double kTolerance = 1e-6;
  if (!finite(anchor.origin) || !finite(anchor.x_axis) ||
      !finite(anchor.y_axis) || !finite(anchor.z_axis))
    return false;
  const double nx = dot(anchor.x_axis, anchor.x_axis);
  const double ny = dot(anchor.y_axis, anchor.y_axis);
  const double nz = dot(anchor.z_axis, anchor.z_axis);
  if (std::abs(nx - 1.0) > kTolerance || std::abs(ny - 1.0) > kTolerance ||
      std::abs(nz - 1.0) > kTolerance)
    return false;
  if (std::abs(dot(anchor.x_axis, anchor.y_axis)) > kTolerance ||
      std::abs(dot(anchor.x_axis, anchor.z_axis)) > kTolerance ||
      std::abs(dot(anchor.y_axis, anchor.z_axis)) > kTolerance)
    return false;
  const double determinant =
      dot(cross(anchor.x_axis, anchor.y_axis), anchor.z_axis);
  return std::abs(determinant - 1.0) <= kTolerance;
}

std::optional<std::string> read_text_file(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) return std::nullopt;
  std::ostringstream buffer;
  buffer << file.rdbuf();
  if (file.bad()) return std::nullopt;
  return buffer.str();
}

std::string labelled_error(const std::string& id, const std::string& version,
                           const std::string& text) {
  if (id.empty()) return "component manifest: " + text;
  return "component '" + id + "' version '" + version + "': " + text;
}

bool load_definition(const std::filesystem::path& manifest_path,
                     const std::filesystem::path& library_root,
                     HouseComponentDefinition* definition,
                     HouseComponentError* error) {
  (void)library_root;
  const auto manifest_text = read_text_file(manifest_path);
  if (!manifest_text) {
    *error = {"component manifest '" + manifest_path.string() +
              "': cannot read manifest"};
    return false;
  }
  const auto parsed =
      rfl::json::read<ManifestWire, rfl::NoExtraFields>(*manifest_text);
  if (!parsed) {
    *error = {"component manifest '" + manifest_path.string() +
              "': invalid manifest: " + parsed.error().what()};
    return false;
  }
  const ManifestWire& wire = *parsed;
  HouseComponentDefinition result;
  result.id = wire.id.get();
  result.version = wire.version.get();
  result.title = wire.title.get();
  result.category = wire.category.get();
  result.source = wire.source.get();
  if (const auto& legacy = wire.legacy_object_id.get();
      legacy.has_value()) {
    if (!valid_segment(*legacy)) {
      *error = {labelled_error(result.id, result.version,
                               "invalid legacy_object_id")};
      return false;
    }
    result.legacy_object_id = *legacy;
  }
  if (!valid_component_id(result.id)) {
    *error = {
        labelled_error(result.id, result.version, "invalid component id")};
    return false;
  }
  if (!valid_version(result.version)) {
    *error = {
        labelled_error(result.id, result.version, "invalid component version")};
    return false;
  }
  if (!valid_title(result.title)) {
    *error = {labelled_error(result.id, result.version, "invalid title")};
    return false;
  }
  if (!valid_segment(result.category, true)) {
    *error = {labelled_error(result.id, result.version, "invalid category")};
    return false;
  }
  if (!valid_source(result.source)) {
    *error = {labelled_error(result.id, result.version,
                             "invalid source path (source escape)")};
    return false;
  }

  const std::filesystem::path source_path =
      manifest_path.parent_path() / result.source;
  if (!std::filesystem::is_regular_file(source_path)) {
    *error = {
        labelled_error(result.id, result.version,
                       "cannot read source '" + source_path.string() + "'")};
    return false;
  }
  result.source_path = source_path;
  const auto source_text = read_text_file(source_path);
  if (!source_text) {
    *error = {
        labelled_error(result.id, result.version,
                       "cannot read source '" + source_path.string() + "'")};
    return false;
  }
  const auto decoded = decode_project(*source_text);
  if (const auto* decode_error = std::get_if<ProjectError>(&decoded)) {
    *error = {labelled_error(
        result.id, result.version,
        "cannot decode source '" + source_path.string() + "' (" +
            std::to_string(static_cast<int>(*decode_error)) + ")")};
    return false;
  }
  const ProjectData& project = std::get<ProjectData>(decoded);
  const bool has_geometry =
      project.part.has_value() || project.extrusion_height.has_value();
  if (!has_geometry) {
    *error = {
        labelled_error(result.id, result.version, "source has no 3D geometry")};
    return false;
  }
  if (project.part) {
    result.parameters = project.part->parameter_specs;
    result.parameter_expressions = project.part->parameters;
    std::set<std::string> names;
    for (const PartParameterSpec& spec : result.parameters) {
      if (!valid_parameter_name(spec.name)) {
        *error = {labelled_error(result.id, result.version,
                                 "invalid parameter name '" + spec.name + "'")};
        return false;
      }
      if (!names.insert(spec.name).second) {
        *error = {labelled_error(result.id, result.version,
                                 "duplicate parameter '" + spec.name + "'")};
        return false;
      }
    }
    const auto evaluated = evaluate_parameters(project.part->parameters);
    if (const auto* failure = std::get_if<ParameterFailure>(&evaluated)) {
      *error = {labelled_error(
          result.id, result.version,
          "invalid parameter defaults ('" + failure->name + "')")};
      return false;
    }
    result.parameter_defaults = std::get<ParameterValues>(evaluated);
  }

  std::set<std::string> anchor_ids;
  const auto& anchors_field = wire.anchors.get();
  if (anchors_field.has_value()) {
    for (const AnchorWire& anchor_wire : anchors_field.value()) {
      HouseComponentAnchor anchor;
      anchor.id = anchor_wire.id.get();
      const auto& origin_expr = anchor_wire.origin_expr.get();
      const auto& x_expr = anchor_wire.x_expr.get();
      const auto& y_expr = anchor_wire.y_expr.get();
      const auto& z_expr = anchor_wire.z_expr.get();
      if (!evaluate_anchor_vector(anchor_wire.origin.get(), origin_expr,
                                  result.parameter_defaults, &anchor.origin) ||
          !evaluate_anchor_vector(anchor_wire.x.get(), x_expr,
                                  result.parameter_defaults, &anchor.x_axis) ||
          !evaluate_anchor_vector(anchor_wire.y.get(), y_expr,
                                  result.parameter_defaults, &anchor.y_axis) ||
          !evaluate_anchor_vector(anchor_wire.z.get(), z_expr,
                                  result.parameter_defaults, &anchor.z_axis) ||
          !valid_segment(anchor.id) || !valid_anchor_frame(anchor) ||
          !anchor_ids.insert(anchor.id).second) {
        *error = {labelled_error(result.id, result.version,
                                 "invalid anchor '" + anchor.id + "'")};
        return false;
      }
      anchor.origin_expressions = origin_expr;
      anchor.x_expressions = x_expr;
      anchor.y_expressions = y_expr;
      anchor.z_expressions = z_expr;
      result.anchors.push_back(std::move(anchor));
    }
  }
  const auto& slots_field = wire.material_slots.get();
  if (slots_field.has_value()) {
    std::set<std::string> slot_names;
    for (const std::string& slot : slots_field.value()) {
      if (!valid_segment(slot) || !slot_names.insert(slot).second) {
        *error = {labelled_error(result.id, result.version,
                                 "invalid material slot '" + slot + "'")};
        return false;
      }
      result.material_slots.push_back(slot);
    }
  }
  const auto& uses_field = wire.uses.get();
  if (uses_field.has_value()) {
    std::set<std::string> aliases;
    for (const UseWire& use_wire : uses_field.value()) {
      HouseComponentUse use{use_wire.id.get(), use_wire.component.get(),
                            use_wire.version.get()};
      if (!valid_segment(use.id) || !valid_component_id(use.component) ||
          !valid_version(use.version)) {
        *error = {labelled_error(result.id, result.version,
                                 "invalid dependency '" + use.component + "'")};
        return false;
      }
      if (!aliases.insert(use.id).second) {
        *error = {labelled_error(result.id, result.version,
                                 "duplicate use alias '" + use.id + "'")};
        return false;
      }
      result.uses.push_back(std::move(use));
    }
  }
  *definition = std::move(result);
  return true;
}

std::string parameter_failure_text(const ParameterFailure& failure) {
  switch (failure.reason) {
    case ParameterError::kInvalidName:
      return "invalid parameter name";
    case ParameterError::kDuplicateName:
      return "duplicate parameter name";
    case ParameterError::kEmptyExpression:
      return "empty expression";
    case ParameterError::kLimit:
      return "expression limit exceeded";
    case ParameterError::kSyntax:
      return "invalid expression";
    case ParameterError::kUnknownName:
      return "unknown name '" + failure.reference + "'";
    case ParameterError::kCycle:
      return "cyclic parameter reference";
    case ParameterError::kDivisionByZero:
      return "division by zero";
    case ParameterError::kNotFinite:
      return "non-finite value";
    case ParameterError::kOutOfRange:
      return "value out of range";
    case ParameterError::kNone:
      break;
  }
  return "invalid parameter";
}

bool valid_instance_id(std::string_view id) {
  return !id.empty() && id.size() <= 128 &&
         id.find('/') == std::string_view::npos;
}

HouseComponentError resolve_error(const std::string& instance_path,
                                  const std::string& text,
                                  const std::string& parameter = {}) {
  HouseComponentError error;
  error.message = "instance '" + instance_path + "': " + text;
  error.instance_path = instance_path;
  error.parameter = parameter;
  return error;
}

std::variant<ResolvedHouseComponent, HouseComponentError> resolve_internal(
    const HouseComponentInstance& instance,
    const HouseComponentLibrary& library,
    const ParameterValues& project_parameters,
    const ParameterValues& parent_scope, std::string parent_path,
    bool is_root, int depth, int* instance_count) {
  if (!valid_instance_id(instance.id)) {
    return resolve_error(parent_path.empty() ? "?" : parent_path,
                         "invalid instance id");
  }
  const std::string instance_path =
      parent_path.empty() ? instance.id : parent_path + "/" + instance.id;
  if (depth > kMaxComponentDepth)
    return resolve_error(instance_path, "component depth limit exceeded");
  if (instance_count != nullptr &&
      ++*instance_count > kMaxComponentInstances)
    return resolve_error(instance_path, "component instance limit exceeded");
  if (is_root && !instance.use.empty())
    return resolve_error(instance_path, "root instance must not have use");
  if (is_root && !instance.anchor.empty())
    return resolve_error(instance_path, "root instance must not have anchor");
  const HouseComponentDefinition* definition =
      library.find(instance.component_id, instance.version);
  if (!definition) {
    return resolve_error(instance_path,
                         "unknown component '" + instance.component_id +
                             "' version '" + instance.version + "'");
  }

  ParameterValues evaluation_scope = parent_scope;
  for (const auto& [name, value] : project_parameters) {
    if (!valid_parameter_name(name)) {
      return resolve_error(instance_path,
                           "invalid project parameter '" + name + "'", name);
    }
    if (!std::isfinite(value)) {
      return resolve_error(instance_path,
                           "project parameter '" + name + "' is not finite",
                           name);
    }
    evaluation_scope["project." + name] = value;
  }

  std::map<std::string, const PartParameterSpec*> specs;
  for (const PartParameterSpec& spec : definition->parameters) {
    specs[spec.name] = &spec;
  }
  ParameterValues fixed_values;
  for (const auto& [name, expression] : instance.parameters) {
    const auto found = specs.find(name);
    if (found == specs.end()) {
      return resolve_error(instance_path, "unknown parameter '" + name + "'",
                           name);
    }
    if (found->second->role == PartParameterRole::kDerived) {
      return resolve_error(
          instance_path,
          "derived parameter '" + name + "' cannot be overridden", name);
    }
    if (found->second->type == PartParameterType::kEnum ||
        found->second->type == PartParameterType::kString) {
      return resolve_error(instance_path,
                           "typed parameter '" + name +
                               "' is not supported by component bindings",
                           name);
    }
    const auto evaluated = evaluate_expression(expression, evaluation_scope);
    if (const auto* failure = std::get_if<ParameterFailure>(&evaluated)) {
      return resolve_error(instance_path,
                           "invalid override for parameter '" + name +
                               "': " + parameter_failure_text(*failure),
                           name);
    }
    fixed_values[name] = std::get<double>(evaluated);
  }

  const auto evaluated_parameters =
      evaluate_parameters(definition->parameter_expressions, fixed_values);
  if (const auto* failure =
          std::get_if<ParameterFailure>(&evaluated_parameters)) {
    return resolve_error(instance_path,
                         "invalid parameter '" + failure->name +
                             "': " + parameter_failure_text(*failure),
                         failure->name);
  }
  const ParameterValues& values =
      std::get<ParameterValues>(evaluated_parameters);
  if (const auto failure =
          validate_parameter_values(definition->parameters, values)) {
    return resolve_error(instance_path,
                         "invalid value for parameter '" + failure->name +
                             "': " + parameter_failure_text(*failure),
                         failure->name);
  }

  std::vector<HouseComponentAnchor> resolved_anchors;
  for (const HouseComponentAnchor& definition_anchor : definition->anchors) {
    HouseComponentAnchor anchor = definition_anchor;
    if (!evaluate_anchor_vector(
            anchor.origin_expressions ? std::nullopt
                                      : std::optional<std::array<double, 3>>(
                                            anchor.origin),
            anchor.origin_expressions, values, &anchor.origin) ||
        !evaluate_anchor_vector(
            anchor.x_expressions ? std::nullopt
                                 : std::optional<std::array<double, 3>>(
                                       anchor.x_axis),
            anchor.x_expressions, values, &anchor.x_axis) ||
        !evaluate_anchor_vector(
            anchor.y_expressions ? std::nullopt
                                 : std::optional<std::array<double, 3>>(
                                       anchor.y_axis),
            anchor.y_expressions, values, &anchor.y_axis) ||
        !evaluate_anchor_vector(
            anchor.z_expressions ? std::nullopt
                                 : std::optional<std::array<double, 3>>(
                                       anchor.z_axis),
            anchor.z_expressions, values, &anchor.z_axis) ||
        !valid_anchor_frame(anchor)) {
      return resolve_error(instance_path,
                           "invalid anchor '" + definition_anchor.id + "'");
    }
    anchor.origin_expressions.reset();
    anchor.x_expressions.reset();
    anchor.y_expressions.reset();
    anchor.z_expressions.reset();
    resolved_anchors.push_back(std::move(anchor));
  }

  for (const auto& [slot, material] : instance.materials) {
    const bool known = std::find(definition->material_slots.begin(),
                                 definition->material_slots.end(),
                                 slot) != definition->material_slots.end();
    if (!known) {
      return resolve_error(instance_path,
                           "unknown material slot '" + slot + "'", slot);
    }
    if (material.empty()) {
      return resolve_error(instance_path,
                           "empty material for slot '" + slot + "'", slot);
    }
  }

  ParameterValues exposed;
  for (const PartParameterSpec& spec : definition->parameters) {
    const auto value = values.find(spec.name);
    if (value != values.end()) exposed[spec.name] = value->second;
  }

  std::map<std::string, const HouseComponentUse*> uses;
  for (const HouseComponentUse& use : definition->uses) uses[use.id] = &use;
  std::set<std::string> child_ids;
  std::set<std::string> child_uses;
  std::vector<ResolvedHouseComponent> resolved_children;
  for (const HouseComponentInstance& child_instance : instance.children) {
    if (!valid_instance_id(child_instance.id)) {
      return resolve_error(instance_path, "invalid child instance id");
    }
    const std::string child_path = instance_path + "/" + child_instance.id;
    if (!child_ids.insert(child_instance.id).second) {
      return resolve_error(child_path,
                           "duplicate instance id '" + child_instance.id + "'");
    }
    if (child_instance.use.empty()) {
      return resolve_error(child_path, "child use is empty");
    }
    const auto use = uses.find(child_instance.use);
    if (use == uses.end()) {
      return resolve_error(child_path,
                           "unknown use '" + child_instance.use + "'");
    }
    if (!child_uses.insert(child_instance.use).second) {
      return resolve_error(child_path,
                           "duplicate use '" + child_instance.use + "'");
    }
    if (child_instance.component_id != use->second->component ||
        child_instance.version != use->second->version) {
      return resolve_error(child_path, "component mismatch for use '" +
                                           child_instance.use + "'");
    }
    if (!child_instance.anchor.empty()) {
      const bool known =
          std::any_of(definition->anchors.begin(), definition->anchors.end(),
                      [&](const HouseComponentAnchor& anchor) {
                        return anchor.id == child_instance.anchor;
                      });
      if (!known)
        return resolve_error(child_path,
                             "unknown anchor '" + child_instance.anchor + "'");
    }
    auto resolved =
        resolve_internal(child_instance, library, project_parameters, exposed,
                         instance_path, false, depth + 1, instance_count);
    if (const auto* error = std::get_if<HouseComponentError>(&resolved)) {
      return *error;
    }
    resolved_children.push_back(
        std::get<ResolvedHouseComponent>(std::move(resolved)));
  }

  ResolvedHouseComponent result;
  result.instance_id = instance.id;
  result.use = instance.use;
  result.component_id = instance.component_id;
  result.version = instance.version;
  result.parameters = values;
  result.materials = instance.materials;
  result.translation = instance.translation;
  result.rotation = instance.rotation;
  result.anchor = instance.anchor;
  result.anchors = std::move(resolved_anchors);
  result.children = std::move(resolved_children);
  return result;
}

}  // namespace

HouseComponentLibrary::HouseComponentLibrary(
    std::vector<HouseComponentDefinition> components)
    : components_(std::move(components)) {}

const HouseComponentDefinition* HouseComponentLibrary::find_legacy_object_id(
    std::string_view legacy_object_id) const {
  if (legacy_object_id.empty()) return nullptr;
  for (const HouseComponentDefinition& component : components_)
    if (component.legacy_object_id == legacy_object_id) return &component;
  return nullptr;
}

const HouseComponentDefinition* HouseComponentLibrary::find(
    std::string_view id, std::string_view version) const {
  for (const HouseComponentDefinition& component : components_) {
    if (component.id == id && component.version == version) return &component;
  }
  return nullptr;
}

HouseComponentResolveResult resolve_house_component_instance(
    const HouseComponentInstance& instance,
    const HouseComponentLibrary& library,
    const ParameterValues& project_parameters) {
  int instance_count = 0;
  return resolve_internal(instance, library, project_parameters, {}, {}, true,
                          0, &instance_count);
}

HouseComponentChildrenResolveResult resolve_house_component_children(
    const HouseComponentInstance& container,
    const HouseComponentLibrary& library,
    const ParameterValues& project_parameters) {
  if (!valid_instance_id(container.id))
    return HouseComponentError{"invalid container id", container.id, {}};
  if (!container.use.empty() || !container.component_id.empty() ||
      !container.version.empty())
    return HouseComponentError{
        "component container must have an empty component/version/use",
        container.id, {}};
  std::set<std::string> ids;
  std::set<std::string> uses;
  std::vector<ResolvedHouseComponent> children;
  int instance_count = 1;
  for (const HouseComponentInstance& child : container.children) {
    const std::string path = container.id + "/" + child.id;
    if (!ids.insert(child.id).second)
      return HouseComponentError{"duplicate instance id '" + child.id + "'",
                                 path, {}};
    if (child.use.empty())
      return HouseComponentError{"top-level child use is empty", path, {}};
    if (!child.anchor.empty()) {
      const bool known =
          std::any_of(container.anchors.begin(), container.anchors.end(),
                      [&](const HouseComponentAnchor& anchor) {
                        return anchor.id == child.anchor;
                      });
      if (!known)
        return HouseComponentError{"unknown root anchor '" + child.anchor +
                                       "'",
                                   path, {}};
    }
    if (!uses.insert(child.use).second)
      return HouseComponentError{"duplicate use '" + child.use + "'", path, {}};
    auto resolved = resolve_internal(child, library, project_parameters, {},
                                     container.id, false, 1, &instance_count);
    if (const auto* failure = std::get_if<HouseComponentError>(&resolved))
      return *failure;
    children.push_back(std::get<ResolvedHouseComponent>(std::move(resolved)));
  }
  return children;
}

std::variant<HouseComponentLibrary, HouseComponentError>
load_house_component_library(const std::filesystem::path& root) {
  std::error_code ec;
  if (!std::filesystem::is_directory(root, ec)) {
    return HouseComponentError{"component library '" + root.string() +
                               "' is not a directory"};
  }
  std::vector<std::filesystem::path> manifests;
  for (std::filesystem::recursive_directory_iterator
           it(root, std::filesystem::directory_options::skip_permission_denied,
              ec),
       end;
       it != end; it.increment(ec)) {
    if (ec) {
      return HouseComponentError{"cannot scan component library '" +
                                 root.string() + "': " + ec.message()};
    }
    if (it->is_regular_file() && it->path().filename() == "component.json")
      manifests.push_back(it->path());
  }
  if (ec) {
    return HouseComponentError{"cannot scan component library '" +
                               root.string() + "': " + ec.message()};
  }
  if (manifests.empty()) {
    return HouseComponentError{"component library '" + root.string() +
                               "' has no component.json"};
  }
  std::sort(manifests.begin(), manifests.end());

  std::vector<HouseComponentDefinition> components;
  components.reserve(manifests.size());
  for (const std::filesystem::path& manifest_path : manifests) {
    HouseComponentDefinition definition;
    HouseComponentError error;
    if (!load_definition(manifest_path, root, &definition, &error))
      return error;
    components.push_back(std::move(definition));
  }

  std::map<std::pair<std::string, std::string>, std::size_t> index;
  for (std::size_t i = 0; i < components.size(); ++i) {
    const auto key = std::make_pair(components[i].id, components[i].version);
    if (!index.emplace(key, i).second) {
      return HouseComponentError{labelled_error(
          components[i].id, components[i].version, "duplicate id and version")};
    }
  }
  std::set<std::string> legacy_object_ids;
  for (const HouseComponentDefinition& component : components) {
    if (component.legacy_object_id.empty()) continue;
    if (!legacy_object_ids.insert(component.legacy_object_id).second) {
      return HouseComponentError{labelled_error(
          component.id, component.version,
          "duplicate legacy_object_id '" + component.legacy_object_id + "'")};
    }
  }
  std::vector<std::vector<std::size_t>> edges(components.size());
  for (std::size_t i = 0; i < components.size(); ++i) {
    for (const HouseComponentUse& use : components[i].uses) {
      const auto found = index.find({use.component, use.version});
      if (found == index.end()) {
        return HouseComponentError{
            labelled_error(components[i].id, components[i].version,
                           "unknown dependency '" + use.component +
                               "' version '" + use.version + "'")};
      }
      edges[i].push_back(found->second);
    }
  }
  std::vector<int> color(components.size(), 0);
  std::function<bool(std::size_t)> visit = [&](std::size_t node) {
    color[node] = 1;
    for (const std::size_t next : edges[node]) {
      if (color[next] == 1) return true;
      if (color[next] == 0 && visit(next)) return true;
    }
    color[node] = 2;
    return false;
  };
  for (std::size_t i = 0; i < components.size(); ++i) {
    if (color[i] == 0 && visit(i)) {
      return HouseComponentError{labelled_error(
          components[i].id, components[i].version, "dependency cycle")};
    }
  }

  std::sort(
      components.begin(), components.end(),
      [](const HouseComponentDefinition& a, const HouseComponentDefinition& b) {
        return std::tie(a.id, a.version) < std::tie(b.id, b.version);
      });
  return HouseComponentLibrary(std::move(components));
}

}  // namespace sketchcad
