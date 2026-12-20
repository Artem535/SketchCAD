#include "part_project_io.h"

#include <cmath>
#include <cstdlib>
#include <charconv>
#include <algorithm>
#include <iostream>
#include <memory>

#include "json_strict.h"
#include "sketchcad/script_model.h"

namespace sketchcad {
namespace {
using namespace json_strict;
using T = Type;
std::optional<std::string> dump(yyjson_val* value) {
  std::unique_ptr<char, decltype(&std::free)> bytes(
      yyjson_val_write(value, 0, nullptr), std::free);
  if (!bytes) return std::nullopt;
  return std::string(bytes.get());
}
Length read_length(yyjson_val* value) {
  if (yyjson_is_str(value)) return Length(std::string(text(value)));
  return Length(yyjson_get_num(value));
}

bool append_json_string(std::string& out, std::string_view value) {
  out += '"';
  for (const unsigned char token : value) {
    switch (token) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (token < 0x20) {
          static constexpr char kHex[] = "0123456789abcdef";
          out += "\\u00";
          out += kHex[token >> 4];
          out += kHex[token & 0x0f];
        } else {
          out += static_cast<char>(token);
        }
    }
  }
  out += '"';
  return true;
}

std::optional<std::string> number_text(double value) {
  char buffer[64];
  const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
  if (result.ec != std::errc{}) return std::nullopt;
  return std::string(buffer, result.ptr);
}

PrimitiveAxis axis_from_text(std::string_view text) {
  if (text == "x") return PrimitiveAxis::kX;
  if (text == "y") return PrimitiveAxis::kY;
  return PrimitiveAxis::kZ;
}

const char* axis_text(PrimitiveAxis axis) {
  switch (axis) {
    case PrimitiveAxis::kX: return "x";
    case PrimitiveAxis::kY: return "y";
    case PrimitiveAxis::kZ: return "z";
  }
  return "z";
}

std::optional<PrimitiveAxis> constraint_axis_from_text(std::string_view value) {
  if (value == "x") return PrimitiveAxis::kX;
  if (value == "y") return PrimitiveAxis::kY;
  if (value == "z") return PrimitiveAxis::kZ;
  return std::nullopt;
}

const char* constraint_kind_text(AssemblyConstraintKind kind) {
  switch (kind) {
    case AssemblyConstraintKind::kFixed: return "fixed";
    case AssemblyConstraintKind::kCoincident: return "coincident";
    case AssemblyConstraintKind::kCoaxial: return "coaxial";
    case AssemblyConstraintKind::kParallel: return "parallel";
    case AssemblyConstraintKind::kPerpendicular: return "perpendicular";
    case AssemblyConstraintKind::kDistance: return "distance";
    case AssemblyConstraintKind::kAngle: return "angle";
  }
  return "";
}

std::optional<AssemblyConstraintKind> constraint_kind_from_text(
    std::string_view value) {
  if (value == "fixed") return AssemblyConstraintKind::kFixed;
  if (value == "coincident") return AssemblyConstraintKind::kCoincident;
  if (value == "coaxial") return AssemblyConstraintKind::kCoaxial;
  if (value == "parallel") return AssemblyConstraintKind::kParallel;
  if (value == "perpendicular") return AssemblyConstraintKind::kPerpendicular;
  if (value == "distance") return AssemblyConstraintKind::kDistance;
  if (value == "angle") return AssemblyConstraintKind::kAngle;
  return std::nullopt;
}

const char* reference_kind_text(AssemblyReferenceKind kind) {
  switch (kind) {
    case AssemblyReferenceKind::kNone: return "none";
    case AssemblyReferenceKind::kPoint: return "point";
    case AssemblyReferenceKind::kAxis: return "axis";
    case AssemblyReferenceKind::kPlane: return "plane";
  }
  return "";
}

std::optional<AssemblyReferenceKind> reference_kind_from_text(
    std::string_view value) {
  if (value == "point") return AssemblyReferenceKind::kPoint;
  if (value == "axis") return AssemblyReferenceKind::kAxis;
  if (value == "plane") return AssemblyReferenceKind::kPlane;
  return std::nullopt;
}

std::string component_text(const AssemblyComponentRef& component) {
  return std::string(component.model ? "model:"
                                     : component.mesh ? "mesh:" : "body:") +
         std::to_string(component.id);
}

std::optional<AssemblyComponentRef> component_from_text(std::string_view value) {
  AssemblyComponentRef component;
  if (value.starts_with("body:")) {
    component.mesh = false;
    component.model = false;
    value.remove_prefix(5);
  } else if (value.starts_with("mesh:")) {
    component.mesh = true;
    component.model = false;
    value.remove_prefix(5);
  } else if (value.starts_with("model:")) {
    component.mesh = false;
    component.model = true;
    value.remove_prefix(6);
  } else {
    return std::nullopt;
  }
  const auto id = decimal(value);
  if (!id) return std::nullopt;
  component.id = *id;
  return component;
}

bool read_rotation(yyjson_val* feature, std::array<double, 3>& rotation) {
  yyjson_val* value = yyjson_obj_get(feature, "rotation");
  if (!yyjson_is_arr(value) || yyjson_arr_size(value) != 3) return false;
  for (std::size_t index = 0; index < 3; ++index) {
    yyjson_val* item = yyjson_arr_get(value, index);
    if (!yyjson_is_num(item) || !std::isfinite(yyjson_get_num(item)))
      return false;
    rotation[index] = yyjson_get_num(item);
  }
  return true;
}

bool read_vec3(yyjson_val* object, const char* key,
               std::array<double, 3>& out) {
  yyjson_val* value = yyjson_obj_get(object, key);
  if (!yyjson_is_arr(value) || yyjson_arr_size(value) != 3) return false;
  for (std::size_t index = 0; index < 3; ++index) {
    yyjson_val* item = yyjson_arr_get(value, index);
    if (!yyjson_is_num(item) || !std::isfinite(yyjson_get_num(item)))
      return false;
    out[index] = yyjson_get_num(item);
  }
  return true;
}

bool valid_face_reference(const FaceReference& reference, double offset) {
  if (!std::isfinite(offset) || std::abs(offset) > 10000.0) return false;
  for (const double value : reference)
    if (!std::isfinite(value)) return false;
  return true;
}

struct PatternSpecData {
  FeatureId source = 0;
  std::vector<EntityId> seeds;
  bool circular = true;
  int count = 2;
  int count_y = 1;
  double step_x = 0;
  double step_y = 0;
  double step_degrees = 0;
  Position center{0, 0};
};

bool valid_watermark(const PartDefinition& part, FeatureId next) {
  for (const auto& f : part.features)
    if (next && f.id >= next) return false;
  return true;
}
}  // namespace

ProjectDecodeResult decode_part_project(yyjson_val* root) {
  const auto invalid = ProjectError::kInvalidProject;
  // Version 4 stored a bare string support ("0" is global XY, anything else is
  // the semantic top plane). Version 5 stores an explicit support object.
  // Version 6 adds the all-edge fillet, version 7 selected-edge fillets,
  // version 8 bounded-depth cuts, version 9 axis-aligned solid primitives,
  // version 10 primitive rotations, version 12 named parameters with
  // expression lengths (version 11 added mirror and pattern), version 13
  // fixed world-plane sketch supports, version 14 script-base bodies,
  // version 15 multi-body parts (more than one script body) and version 16
  // helix sweeps.
  const long long version =
      yyjson_is_uint(yyjson_obj_get(root, "version"))
          ? static_cast<long long>(yyjson_get_uint(yyjson_obj_get(root, "version")))
          : -1;
  if (version != 4 && version != 5 && version != 6 && version != 7 &&
      version != 8 && version != 9 && version != 10 && version != 11 &&
      version != 12 && version != 13 && version != 14 && version != 15 &&
      version != 16 && version != 17 && version != 18 && version != 19 &&
      version != 20 && version != 21 && version != 22 && version != 23 && version != 24 && version != 25 && version != 26 && version != 27 && version != 28 &&
      version != 29 && version != 30 && version != 31 && version != 32 &&
      version != 33 && version != 34 && version != 35 && version != 36 &&
      version != 37 && version != 38 && version != 39)
    return invalid;
  const bool named_parameters = version >= 12;
  const bool clearance_field = version >= 17;
  const bool layers_field = version >= 24;
  const bool assembly_field = version >= 28;
  const bool parameter_specs_field = version >= 38;
  const bool parameter_bindings_field = version >= 39;
  bool root_shape = false;
  if (parameter_bindings_field) {
    root_shape = shape(root, {{"format", T::kString}, {"version", T::kInteger},
                              {"units", T::kString}, {"revision", T::kString},
                              {"next_feature_id", T::kString},
                              {"parameters", T::kArray},
                              {"features", T::kArray},
                              {"clearance", T::kNumber},
                              {"layers", T::kArray},
                              {"feature_layers", T::kObject},
                              {"assembly", T::kObject},
                              {"parameter_specs", T::kArray},
                              {"parameter_bindings", T::kArray}});
  } else if (parameter_specs_field) {
    root_shape = shape(root, {{"format", T::kString}, {"version", T::kInteger},
                              {"units", T::kString}, {"revision", T::kString},
                              {"next_feature_id", T::kString},
                              {"parameters", T::kArray},
                              {"features", T::kArray},
                              {"clearance", T::kNumber},
                              {"layers", T::kArray},
                              {"feature_layers", T::kObject},
                              {"assembly", T::kObject},
                              {"parameter_specs", T::kArray}});
  } else if (assembly_field) {
    root_shape = shape(root, {{"format", T::kString}, {"version", T::kInteger},
                              {"units", T::kString}, {"revision", T::kString},
                              {"next_feature_id", T::kString},
                              {"parameters", T::kArray},
                              {"features", T::kArray},
                              {"clearance", T::kNumber},
                              {"layers", T::kArray},
                              {"feature_layers", T::kObject},
                              {"assembly", T::kObject}});
  } else if (layers_field) {
    root_shape = shape(root, {{"format", T::kString}, {"version", T::kInteger},
                              {"units", T::kString}, {"revision", T::kString},
                              {"next_feature_id", T::kString},
                              {"parameters", T::kArray},
                              {"features", T::kArray},
                              {"clearance", T::kNumber},
                              {"layers", T::kArray},
                              {"feature_layers", T::kObject}});
  } else if (clearance_field) {
    root_shape = shape(root, {{"format", T::kString}, {"version", T::kInteger},
                              {"units", T::kString}, {"revision", T::kString},
                              {"next_feature_id", T::kString},
                              {"parameters", T::kArray},
                              {"features", T::kArray},
                              {"clearance", T::kNumber}});
  } else if (named_parameters) {
    root_shape = shape(root, {{"format", T::kString}, {"version", T::kInteger},
                              {"units", T::kString}, {"revision", T::kString},
                              {"next_feature_id", T::kString},
                              {"parameters", T::kArray},
                              {"features", T::kArray}});
  } else {
    root_shape = shape(root, {{"format", T::kString}, {"version", T::kInteger},
                              {"units", T::kString}, {"revision", T::kString},
                              {"next_feature_id", T::kString},
                              {"features", T::kArray}});
  }
  if (!root_shape || text(yyjson_obj_get(root, "units")) != "mm")
    return invalid;
  const auto revision = decimal(text(yyjson_obj_get(root, "revision")));
  const auto next = decimal(text(yyjson_obj_get(root, "next_feature_id")));
  if (!revision || *revision == UINT64_MAX || !next) return invalid;
  const auto support = [&](yyjson_val* feature) -> std::optional<SketchSupport> {
    auto* value = yyjson_obj_get(feature, "support");
    if (version == 4) {
      if (!yyjson_is_str(value)) return std::nullopt;
      const auto id = decimal(text(value));
      if (!id) return std::nullopt;
      return *id ? SketchSupport::body(*id, BodyFace::kTop)
                 : SketchSupport::plane(SketchPlane::kXy);
    }
    if (!yyjson_is_obj(value)) return std::nullopt;
    const auto kind = text(yyjson_obj_get(value, "kind"));
    if (kind == "plane") {
      if (!shape(value, {{"kind", T::kString}, {"plane", T::kString}}))
        return std::nullopt;
      const auto plane = text(yyjson_obj_get(value, "plane"));
      if (plane == "xy") return SketchSupport::plane(SketchPlane::kXy);
      if (plane == "xz") return SketchSupport::plane(SketchPlane::kXz);
      if (plane == "yz") return SketchSupport::plane(SketchPlane::kYz);
      return std::nullopt;
    }
    if (kind == "fixed") {
      if (version < 13) return std::nullopt;
      if (!shape(value, {{"kind", T::kString},
                         {"origin", T::kArray},
                         {"normal", T::kArray},
                         {"x_axis", T::kArray}}))
        return std::nullopt;
      FixedPlane plane;
      if (!read_vec3(value, "origin", plane.origin) ||
          !read_vec3(value, "normal", plane.normal) ||
          !read_vec3(value, "x_axis", plane.x_axis) ||
          !fixed_plane_frame(plane))
        return std::nullopt;
      return SketchSupport::fixed_plane(plane);
    }
    if (kind == "face") {
      if (version < 37) return std::nullopt;
      if (!shape(value, {{"kind", T::kString},
                         {"body", T::kString},
                         {"reference", T::kArray},
                         {"offset", T::kNumber}}))
        return std::nullopt;
      const auto body = decimal(text(yyjson_obj_get(value, "body")));
      if (!body || !*body) return std::nullopt;
      auto* array = yyjson_obj_get(value, "reference");
      if (!yyjson_is_arr(array) || yyjson_arr_size(array) != 9)
        return std::nullopt;
      FaceReference reference{};
      for (std::size_t index = 0; index < reference.size(); ++index) {
        yyjson_val* item = yyjson_arr_get(array, index);
        if (!yyjson_is_num(item)) return std::nullopt;
        const double number = yyjson_get_num(item);
        if (!std::isfinite(number)) return std::nullopt;
        reference[index] = number;
      }
      const double offset = yyjson_get_num(yyjson_obj_get(value, "offset"));
      if (!std::isfinite(offset) ||
          !valid_face_reference(reference, offset))
        return std::nullopt;
      return SketchSupport::face_plane(*body, reference, offset);
    }
    if (kind == "body") {
      if (!shape(value, {{"kind", T::kString}, {"body", T::kString},
                         {"face", T::kString}})) return std::nullopt;
      const auto body = decimal(text(yyjson_obj_get(value, "body")));
      if (!body || !*body) return std::nullopt;
      const auto face = text(yyjson_obj_get(value, "face"));
      const std::pair<std::string_view, BodyFace> faces[] = {
          {"top", BodyFace::kTop},       {"bottom", BodyFace::kBottom},
          {"front", BodyFace::kFront},   {"back", BodyFace::kBack},
          {"right", BodyFace::kRight},   {"left", BodyFace::kLeft}};
      for (const auto& entry : faces)
        if (face == entry.first) return SketchSupport::body(*body, entry.second);
      return std::nullopt;
    }
    return std::nullopt;
  };
  PartDefinition part;
  if (named_parameters) {
    yyjson_val* parameters = yyjson_obj_get(root, "parameters");
    if (yyjson_arr_size(parameters) > kParameterMaxCount) return invalid;
    std::size_t parameter_index, parameter_count;
    yyjson_val* parameter;
    yyjson_arr_foreach(parameters, parameter_index, parameter_count, parameter) {
      if (!shape(parameter, {{"name", T::kString},
                             {"expression", T::kString}})) return invalid;
      part.parameters.push_back(
          {std::string(text(yyjson_obj_get(parameter, "name"))),
           std::string(text(yyjson_obj_get(parameter, "expression")))});
    }
  }
  if (parameter_specs_field) {
    yyjson_val* specs = yyjson_obj_get(root, "parameter_specs");
    if (yyjson_arr_size(specs) > kParameterMaxCount) return invalid;
    std::size_t spec_index, spec_count;
    yyjson_val* spec;
    yyjson_arr_foreach(specs, spec_index, spec_count, spec) {
      if (!shape(spec, {{"name", T::kString},
                        {"label", T::kString},
                        {"type", T::kString},
                        {"role", T::kString},
                        {"unit", T::kString},
                        {"favorite", T::kBoolean},
                        {"group", T::kString},
                        {"order", T::kInteger},
                        {"min", T::kNullableNumber},
                        {"max", T::kNullableNumber},
                        {"step", T::kNullableNumber},
                        {"values", T::kArray}}))
        return invalid;
      PartParameterSpec parsed;
      parsed.name = std::string(text(yyjson_obj_get(spec, "name")));
      parsed.label = std::string(text(yyjson_obj_get(spec, "label")));
      const auto type = text(yyjson_obj_get(spec, "type"));
      if (type == "length") parsed.type = PartParameterType::kLength;
      else if (type == "number") parsed.type = PartParameterType::kNumber;
      else if (type == "integer") parsed.type = PartParameterType::kInteger;
      else if (type == "boolean") parsed.type = PartParameterType::kBoolean;
      else if (type == "enum") parsed.type = PartParameterType::kEnum;
      else if (type == "string") parsed.type = PartParameterType::kString;
      else return invalid;
      const auto role = text(yyjson_obj_get(spec, "role"));
      if (role == "input") parsed.role = PartParameterRole::kInput;
      else if (role == "derived") parsed.role = PartParameterRole::kDerived;
      else return invalid;
      parsed.unit = std::string(text(yyjson_obj_get(spec, "unit")));
      parsed.favorite = yyjson_get_bool(yyjson_obj_get(spec, "favorite"));
      parsed.group = std::string(text(yyjson_obj_get(spec, "group")));
      parsed.order = yyjson_get_int(yyjson_obj_get(spec, "order"));
      const auto optional = [](yyjson_val* value)
          -> std::optional<std::optional<double>> {
        if (yyjson_is_null(value)) return std::optional<double>{};
        if (!yyjson_is_num(value) || !std::isfinite(yyjson_get_num(value)))
          return std::nullopt;
        return std::optional<double>(yyjson_get_num(value));
      };
      const auto minimum = optional(yyjson_obj_get(spec, "min"));
      const auto maximum = optional(yyjson_obj_get(spec, "max"));
      const auto step = optional(yyjson_obj_get(spec, "step"));
      if (!minimum || !maximum || !step) return invalid;
      parsed.minimum = *minimum;
      parsed.maximum = *maximum;
      parsed.step = *step;
      yyjson_val* values = yyjson_obj_get(spec, "values");
      if (yyjson_arr_size(values) > 64) return invalid;
      std::size_t value_index, value_count;
      yyjson_val* value;
      yyjson_arr_foreach(values, value_index, value_count, value) {
        if (!yyjson_is_str(value)) return invalid;
        parsed.enum_values.push_back(std::string(text(value)));
      }
      part.parameter_specs.push_back(std::move(parsed));
    }
  }
  if (parameter_bindings_field) {
    yyjson_val* bindings = yyjson_obj_get(root, "parameter_bindings");
    if (yyjson_arr_size(bindings) > kParameterMaxCount) return invalid;
    std::size_t binding_index, binding_count;
    yyjson_val* binding_value;
    yyjson_arr_foreach(bindings, binding_index, binding_count, binding_value) {
      if (!shape(binding_value, {{"parameter", T::kString},
                                 {"target", T::kString}}))
        return invalid;
      PartParameterBinding binding;
      binding.parameter =
          std::string(text(yyjson_obj_get(binding_value, "parameter")));
      binding.target =
          std::string(text(yyjson_obj_get(binding_value, "target")));
      if (!valid_parameter_name(binding.parameter) ||
          binding.target.size() > 256 || binding.target.empty())
        return invalid;
      part.parameter_bindings.push_back(std::move(binding));
    }
  }
  auto* features = yyjson_obj_get(root, "features");
  std::size_t records = yyjson_arr_size(features);
  if (records > kProjectMaxRecords) return ProjectError::kTooLarge;
  std::size_t i, count;
  yyjson_val* f;
  yyjson_arr_foreach(features, i, count, f) {
    const auto id = decimal(text(yyjson_obj_get(f, "id")));
    if (!id || !*id) return invalid;
    const auto kind = text(yyjson_obj_get(f, "kind"));
    if (kind == "sketch") {
      auto* support_value = yyjson_obj_get(f, "support");
      if (!shape(f, {{"id", T::kString}, {"kind", T::kString},
                     {"support", yyjson_is_obj(support_value) ? T::kObject
                                                              : T::kString},
                     {"sketch", T::kObject}})) return invalid;
      const auto resolved = support(f);
      if (!resolved) return invalid;
      auto* nested = yyjson_obj_get(f, "sketch");
      auto* nested_version = yyjson_obj_get(nested, "version");
      if (!yyjson_is_uint(nested_version) || yyjson_get_uint(nested_version) < 1 ||
          yyjson_get_uint(nested_version) > 4) return invalid;
      records += yyjson_arr_size(yyjson_obj_get(nested, "entities")) +
                 yyjson_arr_size(yyjson_obj_get(nested, "constraints"));
      if (records > kProjectMaxRecords) return ProjectError::kTooLarge;
      const auto bytes = dump(nested);
      if (!bytes) return invalid;
      auto decoded = decode_project(*bytes);
      const auto* sketch = std::get_if<ProjectData>(&decoded);
      if (!sketch || sketch->revision != 0) return invalid;
      part.features.push_back({*id, PartSketch{sketch->sketch, *resolved}});
    } else if (kind == "extrusion") {
      const Type length_type =
          named_parameters ? T::kStringOrNumber : T::kNumber;
      auto* reversed_value = yyjson_obj_get(f, "reversed");
      const bool reversed_field = version >= 27 && reversed_value;
      auto* new_body_value = yyjson_obj_get(f, "new_body");
      const bool new_body_field = version >= 31 && new_body_value;
      auto* top_scale_value = yyjson_obj_get(f, "top_scale");
      const bool top_scale_field = version >= 32 && top_scale_value;
      bool extrusion_shape = false;
      const int fields = (reversed_field ? 1 : 0) |
                         (new_body_field ? 2 : 0) |
                         (top_scale_field ? 4 : 0);
      switch (fields) {
        case 0:
          extrusion_shape = shape(
              f, {{"id", T::kString}, {"kind", T::kString},
                  {"source", T::kString}, {"height", length_type}});
          break;
        case 1:
          extrusion_shape = shape(
              f, {{"id", T::kString}, {"kind", T::kString},
                  {"source", T::kString}, {"height", length_type},
                  {"reversed", T::kBoolean}});
          break;
        case 2:
          extrusion_shape = shape(
              f, {{"id", T::kString}, {"kind", T::kString},
                  {"source", T::kString}, {"height", length_type},
                  {"new_body", T::kBoolean}});
          break;
        case 3:
          extrusion_shape = shape(
              f, {{"id", T::kString}, {"kind", T::kString},
                  {"source", T::kString}, {"height", length_type},
                  {"reversed", T::kBoolean}, {"new_body", T::kBoolean}});
          break;
        case 4:
          extrusion_shape = shape(
              f, {{"id", T::kString}, {"kind", T::kString},
                  {"source", T::kString}, {"height", length_type},
                  {"top_scale", T::kNumber}});
          break;
        case 5:
          extrusion_shape = shape(
              f, {{"id", T::kString}, {"kind", T::kString},
                  {"source", T::kString}, {"height", length_type},
                  {"reversed", T::kBoolean},
                  {"top_scale", T::kNumber}});
          break;
        case 6:
          extrusion_shape = shape(
              f, {{"id", T::kString}, {"kind", T::kString},
                  {"source", T::kString}, {"height", length_type},
                  {"new_body", T::kBoolean},
                  {"top_scale", T::kNumber}});
          break;
        case 7:
          extrusion_shape = shape(
              f, {{"id", T::kString}, {"kind", T::kString},
                  {"source", T::kString}, {"height", length_type},
                  {"reversed", T::kBoolean}, {"new_body", T::kBoolean},
                  {"top_scale", T::kNumber}});
          break;
      }
      if (!extrusion_shape) return invalid;
      const auto source = decimal(text(yyjson_obj_get(f, "source")));
      if (!source) return invalid;
      const bool reversed =
          reversed_field && yyjson_get_bool(reversed_value);
      const bool new_body =
          new_body_field && yyjson_get_bool(new_body_value);
      if (reversed && version < 27) return invalid;
      if (new_body && version < 31) return invalid;
      double top_scale = 1.0;
      if (top_scale_field) {
        top_scale = yyjson_get_num(top_scale_value);
        if (!std::isfinite(top_scale) || top_scale <= 0 || top_scale > 100)
          return invalid;
      }
      part.features.push_back({*id, PartExtrusion{
          *source, read_length(yyjson_obj_get(f, "height")), reversed,
          new_body, top_scale}});
    } else if (kind == "through_cut") {
      if (!shape(f, {{"id", T::kString}, {"kind", T::kString},
                     {"source", T::kString}, {"body", T::kString}})) return invalid;
      const auto source = decimal(text(yyjson_obj_get(f, "source")));
      const auto body = decimal(text(yyjson_obj_get(f, "body")));
      if (!source || !body) return invalid;
      part.features.push_back({*id, PartThroughCut{*source, *body}});
    } else if (kind == "cut_depth" && version >= 8) {
      const Type length_type =
          named_parameters ? T::kStringOrNumber : T::kNumber;
      if (!shape(f, {{"id", T::kString}, {"kind", T::kString},
                     {"source", T::kString}, {"body", T::kString},
                     {"depth", length_type}})) return invalid;
      const auto source = decimal(text(yyjson_obj_get(f, "source")));
      const auto body = decimal(text(yyjson_obj_get(f, "body")));
      if (!source || !body) return invalid;
      part.features.push_back({*id, PartBoundedCut{
          *source, *body, read_length(yyjson_obj_get(f, "depth"))}});
    } else if (kind == "fillet_all" && version >= 6) {
      if (!shape(f, {{"id", T::kString}, {"kind", T::kString},
                     {"body", T::kString}, {"radius", T::kNumber}})) return invalid;
      const auto body = decimal(text(yyjson_obj_get(f, "body")));
      if (!body) return invalid;
      part.features.push_back({*id, PartFilletAllEdges{*body, yyjson_get_num(yyjson_obj_get(f, "radius"))}});
    } else if (kind == "fillet_edges" && version >= 7) {
      if (!shape(f, {{"id", T::kString}, {"kind", T::kString},
                     {"body", T::kString}, {"radius", T::kNumber},
                     {"edges", T::kArray}})) return invalid;
      const auto body = decimal(text(yyjson_obj_get(f, "body")));
      if (!body) return invalid;
      PartFilletEdges fillet{*body, yyjson_get_num(yyjson_obj_get(f, "radius")), {}};
      std::size_t i, count;
      yyjson_val* edge;
      yyjson_arr_foreach(yyjson_obj_get(f, "edges"), i, count, edge) {
        if (!yyjson_is_arr(edge) || yyjson_arr_size(edge) != 6) return invalid;
        EdgeReference reference;
        std::size_t j, values;
        yyjson_val* value;
        yyjson_arr_foreach(edge, j, values, value) {
          if (!yyjson_is_num(value)) return invalid;
          reference[j] = yyjson_get_num(value);
          if (!std::isfinite(reference[j])) return invalid;
        }
        fillet.edges.push_back(reference);
      }
      records += fillet.edges.size();
      if (records > kProjectMaxRecords) return ProjectError::kTooLarge;
      part.features.push_back({*id, std::move(fillet)});
    } else if (kind == "chamfer_all" && version >= 34) {
      if (!shape(f, {{"id", T::kString}, {"kind", T::kString},
                     {"body", T::kString}, {"distance", T::kNumber}}))
        return invalid;
      const auto body = decimal(text(yyjson_obj_get(f, "body")));
      if (!body) return invalid;
      part.features.push_back(
          {*id, PartChamferAllEdges{*body,
                                    yyjson_get_num(yyjson_obj_get(f, "distance"))}});
    } else if (kind == "chamfer_edges" && version >= 34) {
      if (!shape(f, {{"id", T::kString}, {"kind", T::kString},
                     {"body", T::kString}, {"distance", T::kNumber},
                     {"edges", T::kArray}}))
        return invalid;
      const auto body = decimal(text(yyjson_obj_get(f, "body")));
      if (!body) return invalid;
      PartChamferEdges chamfer{*body,
                               yyjson_get_num(yyjson_obj_get(f, "distance")),
                               {}};
      std::size_t i, count;
      yyjson_val* edge;
      yyjson_arr_foreach(yyjson_obj_get(f, "edges"), i, count, edge) {
        if (!yyjson_is_arr(edge) || yyjson_arr_size(edge) != 6) return invalid;
        EdgeReference reference;
        std::size_t j, values;
        yyjson_val* value;
        yyjson_arr_foreach(edge, j, values, value) {
          if (!yyjson_is_num(value)) return invalid;
          reference[j] = yyjson_get_num(value);
          if (!std::isfinite(reference[j])) return invalid;
        }
        chamfer.edges.push_back(reference);
      }
      records += chamfer.edges.size();
      if (records > kProjectMaxRecords) return ProjectError::kTooLarge;
      part.features.push_back({*id, std::move(chamfer)});
    } else if (kind == "shell" && version >= 35) {
      if (!shape(f, {{"id", T::kString}, {"kind", T::kString},
                     {"body", T::kString}, {"thickness", T::kNumber},
                     {"opening", T::kString}}))
        return invalid;
      const auto body = decimal(text(yyjson_obj_get(f, "body")));
      if (!body) return invalid;
      const auto opening = text(yyjson_obj_get(f, "opening"));
      BodyFace face = BodyFace::kTop;
      if (opening == "bottom") face = BodyFace::kBottom;
      else if (opening == "front") face = BodyFace::kFront;
      else if (opening == "back") face = BodyFace::kBack;
      else if (opening == "right") face = BodyFace::kRight;
      else if (opening == "left") face = BodyFace::kLeft;
      else if (opening != "top") return invalid;
      part.features.push_back(
          {*id, PartShell{*body,
                          yyjson_get_num(yyjson_obj_get(f, "thickness")),
                          face}});
    } else if (kind == "mirror" && version >= 11) {
      if (!shape(f, {{"id", T::kString}, {"kind", T::kString},
                     {"body", T::kString}, {"axis", T::kString}}))
        return invalid;
      const auto body = decimal(text(yyjson_obj_get(f, "body")));
      if (!body) return invalid;
      const auto axis = text(yyjson_obj_get(f, "axis"));
      if (axis != "x" && axis != "y" && axis != "z") return invalid;
      part.features.push_back({*id, PartMirror{*body, axis_from_text(axis)}});
    } else if (kind == "pattern" && version >= 11) {
      if (!shape(f, {{"id", T::kString}, {"kind", T::kString},
                     {"body", T::kString}, {"count_x", T::kInteger},
                     {"count_y", T::kInteger}, {"step_x", T::kNumber},
                     {"step_y", T::kNumber}}))
        return invalid;
      const auto body = decimal(text(yyjson_obj_get(f, "body")));
      if (!body) return invalid;
      part.features.push_back(
          {*id, PartPattern{*body,
                            static_cast<int>(yyjson_get_int(
                                yyjson_obj_get(f, "count_x"))),
                            static_cast<int>(yyjson_get_int(
                                yyjson_obj_get(f, "count_y"))),
                            yyjson_get_num(yyjson_obj_get(f, "step_x")),
                            yyjson_get_num(yyjson_obj_get(f, "step_y"))}});
    } else if (kind == "body_mirror" && version >= 36) {
      if (!shape(f, {{"id", T::kString}, {"kind", T::kString},
                     {"body", T::kString}, {"axis", T::kString}}))
        return invalid;
      const auto body = decimal(text(yyjson_obj_get(f, "body")));
      if (!body) return invalid;
      const auto axis = text(yyjson_obj_get(f, "axis"));
      if (axis != "x" && axis != "y" && axis != "z") return invalid;
      part.features.push_back(
          {*id, PartBodyMirror{*body, axis_from_text(axis)}});
    } else if (kind == "body_pattern" && version >= 36) {
      if (!shape(f, {{"id", T::kString}, {"kind", T::kString},
                     {"body", T::kString}, {"count_x", T::kInteger},
                     {"count_y", T::kInteger}, {"step_x", T::kNumber},
                     {"step_y", T::kNumber}}))
        return invalid;
      const auto body = decimal(text(yyjson_obj_get(f, "body")));
      if (!body) return invalid;
      part.features.push_back(
          {*id, PartBodyPattern{*body,
                                static_cast<int>(yyjson_get_int(
                                    yyjson_obj_get(f, "count_x"))),
                                static_cast<int>(yyjson_get_int(
                                    yyjson_obj_get(f, "count_y"))),
                                yyjson_get_num(yyjson_obj_get(f, "step_x")),
                                yyjson_get_num(yyjson_obj_get(f, "step_y"))}});
    } else if (kind == "box" && version >= 9) {
      const bool rotated = version >= 10;
      if (!rotated ? !shape(f, {{"id", T::kString}, {"kind", T::kString},
                                {"body", T::kString}, {"cut", T::kBoolean},
                                {"x", T::kNumber}, {"y", T::kNumber},
                                {"z", T::kNumber}, {"hx", T::kNumber},
                                {"hy", T::kNumber}, {"hz", T::kNumber}})
                   : !shape(f, {{"id", T::kString}, {"kind", T::kString},
                                {"body", T::kString}, {"cut", T::kBoolean},
                                {"x", T::kNumber}, {"y", T::kNumber},
                                {"z", T::kNumber}, {"hx", T::kNumber},
                                {"hy", T::kNumber}, {"hz", T::kNumber},
                                {"rotation", T::kArray}}))
        return invalid;
      const auto body = decimal(text(yyjson_obj_get(f, "body")));
      if (!body) return invalid;
      std::array<double, 3> rotation{};
      if (rotated && !read_rotation(f, rotation)) return invalid;
      part.features.push_back(
          {*id, PartBoxPrimitive{*body,
                                 {yyjson_get_num(yyjson_obj_get(f, "x")),
                                  yyjson_get_num(yyjson_obj_get(f, "y")),
                                  yyjson_get_num(yyjson_obj_get(f, "z"))},
                                 {yyjson_get_num(yyjson_obj_get(f, "hx")),
                                  yyjson_get_num(yyjson_obj_get(f, "hy")),
                                  yyjson_get_num(yyjson_obj_get(f, "hz"))},
                                 yyjson_get_bool(yyjson_obj_get(f, "cut")),
                                 rotation}});
    } else if (kind == "ellipsoid" && version >= 9) {
      const bool rotated = version >= 10;
      if (!rotated
              ? !shape(f, {{"id", T::kString}, {"kind", T::kString},
                           {"body", T::kString}, {"cut", T::kBoolean},
                           {"x", T::kNumber}, {"y", T::kNumber},
                           {"z", T::kNumber}, {"rx", T::kNumber},
                           {"ry", T::kNumber}, {"rz", T::kNumber}})
              : !shape(f, {{"id", T::kString}, {"kind", T::kString},
                           {"body", T::kString}, {"cut", T::kBoolean},
                           {"x", T::kNumber}, {"y", T::kNumber},
                           {"z", T::kNumber}, {"rx", T::kNumber},
                           {"ry", T::kNumber}, {"rz", T::kNumber},
                           {"rotation", T::kArray}}))
        return invalid;
      const auto body = decimal(text(yyjson_obj_get(f, "body")));
      if (!body) return invalid;
      std::array<double, 3> rotation{};
      if (rotated && !read_rotation(f, rotation)) return invalid;
      part.features.push_back(
          {*id, PartEllipsoidPrimitive{
                     *body,
                     {yyjson_get_num(yyjson_obj_get(f, "x")),
                      yyjson_get_num(yyjson_obj_get(f, "y")),
                      yyjson_get_num(yyjson_obj_get(f, "z"))},
                     {yyjson_get_num(yyjson_obj_get(f, "rx")),
                      yyjson_get_num(yyjson_obj_get(f, "ry")),
                      yyjson_get_num(yyjson_obj_get(f, "rz"))},
                     yyjson_get_bool(yyjson_obj_get(f, "cut")), rotation}});
    } else if (kind == "cylinder" && version >= 9) {
      const bool rotated = version >= 10;
      if (!rotated
              ? !shape(f, {{"id", T::kString}, {"kind", T::kString},
                           {"body", T::kString}, {"cut", T::kBoolean},
                           {"x", T::kNumber}, {"y", T::kNumber},
                           {"z", T::kNumber}, {"radius", T::kNumber},
                           {"height", T::kNumber}, {"axis", T::kString}})
              : !shape(f, {{"id", T::kString}, {"kind", T::kString},
                           {"body", T::kString}, {"cut", T::kBoolean},
                           {"x", T::kNumber}, {"y", T::kNumber},
                           {"z", T::kNumber}, {"radius", T::kNumber},
                           {"height", T::kNumber}, {"axis", T::kString},
                           {"rotation", T::kArray}}))
        return invalid;
      const auto body = decimal(text(yyjson_obj_get(f, "body")));
      if (!body) return invalid;
      const auto axis = text(yyjson_obj_get(f, "axis"));
      if (axis != "x" && axis != "y" && axis != "z") return invalid;
      std::array<double, 3> rotation{};
      if (rotated && !read_rotation(f, rotation)) return invalid;
      part.features.push_back(
          {*id, PartCylinderPrimitive{
                     *body,
                     {yyjson_get_num(yyjson_obj_get(f, "x")),
                      yyjson_get_num(yyjson_obj_get(f, "y")),
                      yyjson_get_num(yyjson_obj_get(f, "z"))},
                     yyjson_get_num(yyjson_obj_get(f, "radius")),
                     yyjson_get_num(yyjson_obj_get(f, "height")),
                     axis_from_text(axis),
                     yyjson_get_bool(yyjson_obj_get(f, "cut")), rotation}});
    } else if (kind == "wool" && version >= 9) {
      const bool rotated = version >= 10;
      if (!rotated
              ? !shape(f, {{"id", T::kString}, {"kind", T::kString},
                           {"body", T::kString}, {"x", T::kNumber},
                           {"y", T::kNumber}, {"z", T::kNumber},
                           {"rx", T::kNumber}, {"ry", T::kNumber},
                           {"rz", T::kNumber}, {"bump_radius", T::kNumber},
                           {"rings", T::kInteger}, {"segments", T::kInteger}})
              : !shape(f, {{"id", T::kString}, {"kind", T::kString},
                           {"body", T::kString}, {"x", T::kNumber},
                           {"y", T::kNumber}, {"z", T::kNumber},
                           {"rx", T::kNumber}, {"ry", T::kNumber},
                           {"rz", T::kNumber}, {"bump_radius", T::kNumber},
                           {"rings", T::kInteger}, {"segments", T::kInteger},
                           {"rotation", T::kArray}}))
        return invalid;
      const auto body = decimal(text(yyjson_obj_get(f, "body")));
      if (!body) return invalid;
      const auto rings = yyjson_get_int(yyjson_obj_get(f, "rings"));
      const auto segments = yyjson_get_int(yyjson_obj_get(f, "segments"));
      if (rings < 0 || segments < 0 || rings > 1000 || segments > 1000)
        return invalid;
      std::array<double, 3> rotation{};
      if (rotated && !read_rotation(f, rotation)) return invalid;
      part.features.push_back(
          {*id, PartWoolPrimitive{
                     *body,
                     {yyjson_get_num(yyjson_obj_get(f, "x")),
                      yyjson_get_num(yyjson_obj_get(f, "y")),
                      yyjson_get_num(yyjson_obj_get(f, "z"))},
                     {yyjson_get_num(yyjson_obj_get(f, "rx")),
                      yyjson_get_num(yyjson_obj_get(f, "ry")),
                      yyjson_get_num(yyjson_obj_get(f, "rz"))},
                     yyjson_get_num(yyjson_obj_get(f, "bump_radius")),
                     static_cast<int>(rings), static_cast<int>(segments),
                     rotation}});
    } else if (kind == "torus" && version >= 9) {
      const bool rotated = version >= 10;
      if (!rotated
              ? !shape(f, {{"id", T::kString}, {"kind", T::kString},
                           {"body", T::kString}, {"cut", T::kBoolean},
                           {"x", T::kNumber}, {"y", T::kNumber},
                           {"z", T::kNumber}, {"major_radius", T::kNumber},
                           {"minor_radius", T::kNumber}, {"axis", T::kString}})
              : !shape(f, {{"id", T::kString}, {"kind", T::kString},
                           {"body", T::kString}, {"cut", T::kBoolean},
                           {"x", T::kNumber}, {"y", T::kNumber},
                           {"z", T::kNumber}, {"major_radius", T::kNumber},
                           {"minor_radius", T::kNumber}, {"axis", T::kString},
                           {"rotation", T::kArray}}))
        return invalid;
      const auto body = decimal(text(yyjson_obj_get(f, "body")));
      if (!body) return invalid;
      const auto axis = text(yyjson_obj_get(f, "axis"));
      if (axis != "x" && axis != "y" && axis != "z") return invalid;
      std::array<double, 3> rotation{};
      if (rotated && !read_rotation(f, rotation)) return invalid;
      part.features.push_back(
          {*id, PartTorusPrimitive{
                     *body,
                     {yyjson_get_num(yyjson_obj_get(f, "x")),
                      yyjson_get_num(yyjson_obj_get(f, "y")),
                      yyjson_get_num(yyjson_obj_get(f, "z"))},
                     yyjson_get_num(yyjson_obj_get(f, "major_radius")),
                     yyjson_get_num(yyjson_obj_get(f, "minor_radius")),
                     axis_from_text(axis),
                     yyjson_get_bool(yyjson_obj_get(f, "cut")), rotation}});
    } else if (kind == "helix" && version >= 16) {
      const bool has_profile_field = version >= 20;
      if (has_profile_field
              ? !shape(f, {{"id", T::kString}, {"kind", T::kString},
                           {"radius", T::kNumber}, {"pitch", T::kNumber},
                           {"height", T::kNumber}, {"width", T::kNumber},
                           {"thickness", T::kNumber},
                           {"right_handed", T::kBoolean},
                           {"profile", T::kString}})
              : !shape(f, {{"id", T::kString}, {"kind", T::kString},
                           {"radius", T::kNumber}, {"pitch", T::kNumber},
                           {"height", T::kNumber}, {"width", T::kNumber},
                           {"thickness", T::kNumber},
                           {"right_handed", T::kBoolean}}))
        return invalid;
      FeatureId profile = 0;
      if (has_profile_field) {
        const auto value = decimal(text(yyjson_obj_get(f, "profile")));
        if (!value) return invalid;
        profile = *value;
      }
      part.features.push_back(
          {*id, PartHelixSweep{
                     yyjson_get_num(yyjson_obj_get(f, "radius")),
                     yyjson_get_num(yyjson_obj_get(f, "pitch")),
                     yyjson_get_num(yyjson_obj_get(f, "height")),
                     yyjson_get_num(yyjson_obj_get(f, "width")),
                     yyjson_get_num(yyjson_obj_get(f, "thickness")),
                     yyjson_get_bool(
                         yyjson_obj_get(f, "right_handed")),
                     profile}});
    } else if (kind == "sketch_text" && version >= 23) {
      const bool face_field = version >= 26;
      if (face_field
              ? !shape(f, {{"id", T::kString}, {"kind", T::kString},
                           {"body", T::kString}, {"text", T::kString},
                           {"height", T::kNumber}, {"face", T::kString}})
              : !shape(f, {{"id", T::kString}, {"kind", T::kString},
                           {"body", T::kString}, {"text", T::kString},
                           {"height", T::kNumber}}))
        return invalid;
      const auto body = decimal(text(yyjson_obj_get(f, "body")));
      if (!body) return invalid;
      BodyFace face = BodyFace::kTop;
      if (face_field) {
        const auto value = text(yyjson_obj_get(f, "face"));
        if (value == "bottom") face = BodyFace::kBottom;
        else if (value == "front") face = BodyFace::kFront;
        else if (value == "back") face = BodyFace::kBack;
        else if (value == "right") face = BodyFace::kRight;
        else if (value == "left") face = BodyFace::kLeft;
        else if (value != "top") return invalid;
      }
      part.features.push_back(
          {*id, PartSketchText{*body, std::string(text(yyjson_obj_get(f, "text"))),
                               yyjson_get_num(yyjson_obj_get(f, "height")),
                               face}});
    } else if (kind == "sketch_mirror" && version >= 22) {
      if (!shape(f, {{"id", T::kString}, {"kind", T::kString},
                     {"source", T::kString}, {"mirror_x", T::kBoolean},
                     {"seeds", T::kArray}}))
        return invalid;
      const auto source = decimal(text(yyjson_obj_get(f, "source")));
      if (!source) return invalid;
      std::vector<EntityId> seeds;
      std::size_t seed_index, seed_count;
      yyjson_val* seed;
      yyjson_arr_foreach(yyjson_obj_get(f, "seeds"), seed_index, seed_count,
                         seed) {
        if (!yyjson_is_str(seed)) return invalid;
        const auto value = decimal(text(seed));
        if (!value) return invalid;
        seeds.push_back(*value);
      }
      part.features.push_back(
          {*id, PartSketchMirror{*source, std::move(seeds),
                                 yyjson_get_bool(
                                     yyjson_obj_get(f, "mirror_x"))}});
    } else if (kind == "sketch_pattern" && version >= 21) {
      if (!shape(f, {{"id", T::kString}, {"kind", T::kString},
                     {"source", T::kString}, {"circular", T::kBoolean},
                     {"count", T::kInteger}, {"count_y", T::kInteger},
                     {"step_x", T::kNumber}, {"step_y", T::kNumber},
                     {"step_degrees", T::kNumber}, {"center", T::kArray},
                     {"seeds", T::kArray}}))
        return invalid;
      const auto source = decimal(text(yyjson_obj_get(f, "source")));
      if (!source) return invalid;
      PatternSpecData data;
      data.source = *source;
      data.circular = yyjson_get_bool(yyjson_obj_get(f, "circular"));
      data.count = static_cast<int>(yyjson_get_int(yyjson_obj_get(f, "count")));
      data.count_y =
          static_cast<int>(yyjson_get_int(yyjson_obj_get(f, "count_y")));
      data.step_x = yyjson_get_num(yyjson_obj_get(f, "step_x"));
      data.step_y = yyjson_get_num(yyjson_obj_get(f, "step_y"));
      data.step_degrees = yyjson_get_num(yyjson_obj_get(f, "step_degrees"));
      yyjson_val* center = yyjson_obj_get(f, "center");
      if (!yyjson_is_arr(center) || yyjson_arr_size(center) != 2)
        return invalid;
      data.center = {yyjson_get_num(yyjson_arr_get(center, 0)),
                     yyjson_get_num(yyjson_arr_get(center, 1))};
      std::size_t seed_index, seed_count;
      yyjson_val* seed;
      yyjson_arr_foreach(yyjson_obj_get(f, "seeds"), seed_index, seed_count,
                         seed) {
        if (!yyjson_is_str(seed)) return invalid;
        const auto id_value = decimal(text(seed));
        if (!id_value) return invalid;
        data.seeds.push_back(*id_value);
      }
      part.features.push_back(
          {*id, PartSketchPattern{data.source, data.seeds, data.circular,
                                  data.count, data.count_y, data.step_x,
                                  data.step_y, data.step_degrees,
                                  data.center}});
    } else if (kind == "boolean" && version >= 19) {
      if (!shape(f, {{"id", T::kString}, {"kind", T::kString},
                     {"operation", T::kString}, {"body_a", T::kString},
                     {"body_b", T::kString}}))
        return invalid;
      const auto operation = text(yyjson_obj_get(f, "operation"));
      if (operation != "union" && operation != "cut") return invalid;
      const auto a = decimal(text(yyjson_obj_get(f, "body_a")));
      const auto b = decimal(text(yyjson_obj_get(f, "body_b")));
      if (!a || !b) return invalid;
      part.features.push_back(
          {*id, PartBoolean{*a, *b, operation == "cut"
                                      ? BooleanOperation::kCut
                                      : BooleanOperation::kUnion}});
    } else if (kind == "emboss" && version >= 18) {
      const Type length_type =
          named_parameters ? T::kStringOrNumber : T::kNumber;
      if (!shape(f, {{"id", T::kString}, {"kind", T::kString},
                     {"sketch", T::kString}, {"body", T::kString},
                     {"height", length_type}}))
        return invalid;
      const auto sketch = decimal(text(yyjson_obj_get(f, "sketch")));
      const auto body = decimal(text(yyjson_obj_get(f, "body")));
      if (!sketch || !body) return invalid;
      part.features.push_back({*id, PartEmboss{
          *sketch, *body, read_length(yyjson_obj_get(f, "height"))}});
    } else if (kind == "script_body" && version >= 14) {
      if (!shape(f, {{"id", T::kString}, {"kind", T::kString},
                     {"script", T::kString}, {"solid", T::kInteger}}))
        return invalid;
      auto* script_value = yyjson_obj_get(f, "script");
      const std::string script_text = std::string(text(script_value));
      if (script_text.empty() || script_text.size() > kScriptMaxBytes)
        return invalid;
      const auto solid_value = yyjson_obj_get(f, "solid");
      if (!yyjson_is_int(solid_value) || yyjson_get_int(solid_value) < 0)
        return invalid;
      part.features.push_back(
          {*id, PartScriptBody{script_text,
                               static_cast<int>(yyjson_get_int(solid_value))}});
    } else return invalid;
  }
  if (version >= 17) {
    yyjson_val* clearance = yyjson_obj_get(root, "clearance");
    if (!yyjson_is_num(clearance) || !std::isfinite(yyjson_get_num(clearance)))
      return invalid;
    part.clearance = yyjson_get_num(clearance);
  }
  if (version >= 24) {
    yyjson_val* layers = yyjson_obj_get(root, "layers");
    std::size_t layer_index, layer_count;
    yyjson_val* layer;
    yyjson_arr_foreach(layers, layer_index, layer_count, layer) {
      const bool parent_field = version >= 25;
      if (parent_field
              ? !shape(layer, {{"name", T::kString}, {"color", T::kString},
                               {"visible", T::kBoolean},
                               {"parent", T::kString}})
              : !shape(layer, {{"name", T::kString}, {"color", T::kString},
                               {"visible", T::kBoolean}}))
        return invalid;
      std::string parent;
      if (parent_field)
        parent = std::string(text(yyjson_obj_get(layer, "parent")));
      part.layers.push_back({std::string(text(yyjson_obj_get(layer, "name"))),
                             std::string(text(yyjson_obj_get(layer, "color"))),
                             yyjson_get_bool(yyjson_obj_get(layer, "visible")),
                             parent});
    }
    yyjson_val* feature_layers = yyjson_obj_get(root, "feature_layers");
    yyjson_val* key = nullptr;
    yyjson_val* value = nullptr;
    size_t index, count;
    yyjson_obj_foreach(feature_layers, index, count, key, value) {
      if (!yyjson_is_str(key) || !yyjson_is_str(value)) return invalid;
      const auto feature_id = decimal(text(key));
      if (!feature_id) return invalid;
      for (auto& feature : part.features)
        if (feature.id == *feature_id) feature.layer = text(value);
    }
  }
  if (assembly_field) {
    yyjson_val* assembly = yyjson_obj_get(root, "assembly");
    const bool constraint_field = version >= 29;
    const bool model_field = version >= 33;
    if (model_field
            ? !shape(assembly, {{"bodies", T::kArray},
                                {"meshes", T::kArray},
                                {"models", T::kArray},
                                {"constraints", T::kArray},
                                {"next_mesh_id", T::kString},
                                {"next_model_id", T::kString},
                                {"next_constraint_id", T::kString}})
            : constraint_field
            ? !shape(assembly, {{"bodies", T::kArray},
                                {"meshes", T::kArray},
                                {"constraints", T::kArray},
                                {"next_mesh_id", T::kString},
                                {"next_constraint_id", T::kString}})
            : !shape(assembly, {{"bodies", T::kArray},
                                {"meshes", T::kArray},
                                {"next_mesh_id", T::kString}}))
      return invalid;
    yyjson_val* entry = nullptr;
    size_t index = 0, count = 0;
    yyjson_arr_foreach(yyjson_obj_get(assembly, "bodies"), index, count, entry) {
      if (!shape(entry, {{"body", T::kString},
                         {"translation", T::kArray},
                         {"rotation", T::kArray},
                         {"visible", T::kBoolean}}))
        return invalid;
      const auto body = decimal(text(yyjson_obj_get(entry, "body")));
      AssemblyPlacement placement;
      if (!body || !read_vec3(entry, "translation", placement.translation) ||
          !read_vec3(entry, "rotation", placement.rotation))
        return invalid;
      placement.body = *body;
      placement.visible = yyjson_get_bool(yyjson_obj_get(entry, "visible"));
      part.assembly.bodies.push_back(placement);
    }
    yyjson_arr_foreach(yyjson_obj_get(assembly, "meshes"), index, count, entry) {
      if (!shape(entry, {{"id", T::kString},
                         {"name", T::kString},
                         {"path", T::kString},
                         {"shell", T::kInteger},
                         {"translation", T::kArray},
                         {"rotation", T::kArray},
                         {"visible", T::kBoolean}}))
        return invalid;
      const auto id = decimal(text(yyjson_obj_get(entry, "id")));
      std::array<double, 3> translation{};
      std::array<double, 3> rotation{};
      if (!id || !read_vec3(entry, "translation", translation) ||
          !read_vec3(entry, "rotation", rotation))
        return invalid;
      yyjson_val* shell = yyjson_obj_get(entry, "shell");
      if (!yyjson_is_uint(shell)) return invalid;
      AssemblyMesh component;
      component.id = *id;
      component.name = text(yyjson_obj_get(entry, "name"));
      component.path = text(yyjson_obj_get(entry, "path"));
      component.shell = yyjson_get_uint(shell);
      component.translation = translation;
      component.rotation = rotation;
      component.visible = yyjson_get_bool(yyjson_obj_get(entry, "visible"));
      part.assembly.meshes.push_back(std::move(component));
    }
    if (model_field) {
      yyjson_arr_foreach(yyjson_obj_get(assembly, "models"), index, count,
                         entry) {
        if (!shape(entry, {{"id", T::kString},
                           {"name", T::kString},
                           {"path", T::kString},
                           {"translation", T::kArray},
                           {"rotation", T::kArray},
                           {"visible", T::kBoolean}}))
          return invalid;
        const auto id = decimal(text(yyjson_obj_get(entry, "id")));
        AssemblyModel component;
        if (!id || !read_vec3(entry, "translation", component.translation) ||
            !read_vec3(entry, "rotation", component.rotation))
          return invalid;
        component.id = *id;
        component.name = text(yyjson_obj_get(entry, "name"));
        component.path = text(yyjson_obj_get(entry, "path"));
        component.visible = yyjson_get_bool(yyjson_obj_get(entry, "visible"));
        part.assembly.models.push_back(std::move(component));
      }
    }
    if (version >= 29) {
      yyjson_arr_foreach(yyjson_obj_get(assembly, "constraints"), index, count,
                         entry) {
        yyjson_val* first_reference_value =
            yyjson_obj_get(entry, "first_reference");
        yyjson_val* second_reference_value =
            yyjson_obj_get(entry, "second_reference");
        const bool has_references =
            first_reference_value != nullptr || second_reference_value != nullptr;
        if (has_references &&
            (version < 30 || !first_reference_value ||
             !second_reference_value))
          return invalid;
        if (has_references) {
          if (!shape(entry, {{"id", T::kString},
                             {"kind", T::kString},
                             {"first", T::kString},
                             {"second", T::kString},
                             {"first_axis", T::kString},
                             {"second_axis", T::kString},
                             {"value", T::kNumber},
                             {"first_reference", T::kObject},
                             {"second_reference", T::kObject}}))
            return invalid;
        } else if (!shape(entry, {{"id", T::kString},
                                  {"kind", T::kString},
                                  {"first", T::kString},
                                  {"second", T::kString},
                                  {"first_axis", T::kString},
                                  {"second_axis", T::kString},
                                  {"value", T::kNumber}})) {
          return invalid;
        }
        const auto id = decimal(text(yyjson_obj_get(entry, "id")));
        const auto kind = constraint_kind_from_text(
            text(yyjson_obj_get(entry, "kind")));
        const auto first = component_from_text(
            text(yyjson_obj_get(entry, "first")));
        const std::string_view second_text =
            text(yyjson_obj_get(entry, "second"));
        std::optional<AssemblyComponentRef> second;
        if (!second_text.empty())
          second = component_from_text(second_text);
        const auto first_axis = constraint_axis_from_text(
            text(yyjson_obj_get(entry, "first_axis")));
        const auto second_axis = constraint_axis_from_text(
            text(yyjson_obj_get(entry, "second_axis")));
        yyjson_val* value = yyjson_obj_get(entry, "value");
        if (!id || !kind || !first || !first_axis || !second_axis ||
            !yyjson_is_num(value) || !std::isfinite(yyjson_get_num(value)))
          return invalid;
        AssemblyConstraint constraint;
        constraint.id = *id;
        constraint.kind = *kind;
        constraint.first = *first;
        if (second) constraint.second = *second;
        constraint.first_axis = *first_axis;
        constraint.second_axis = *second_axis;
        constraint.value = yyjson_get_num(value);
        if (has_references) {
          const auto read_reference = [&](yyjson_val* object,
                                          AssemblyReference& reference) {
            if (!shape(object, {{"kind", T::kString},
                                {"point", T::kArray},
                                {"direction", T::kArray}}))
              return false;
            const auto reference_kind = reference_kind_from_text(
                text(yyjson_obj_get(object, "kind")));
            if (!reference_kind) return false;
            reference.kind = *reference_kind;
            return read_vec3(object, "point", reference.point) &&
                   read_vec3(object, "direction", reference.direction);
          };
          if (!read_reference(first_reference_value,
                              constraint.first_reference) ||
              !read_reference(second_reference_value,
                              constraint.second_reference) ||
              !valid_assembly_reference_pair(constraint))
            return invalid;
        }
        part.assembly.constraints.push_back(constraint);
      }
      const auto next_constraint_id = decimal(
          text(yyjson_obj_get(assembly, "next_constraint_id")));
      if (!next_constraint_id) return invalid;
      part.assembly.next_constraint_id = *next_constraint_id;
    }
    const auto next_mesh_id =
        decimal(text(yyjson_obj_get(assembly, "next_mesh_id")));
    if (!next_mesh_id) return invalid;
    part.assembly.next_mesh_id = *next_mesh_id;
    if (model_field) {
      const auto next_model_id =
          decimal(text(yyjson_obj_get(assembly, "next_model_id")));
      if (!next_model_id) return invalid;
      part.assembly.next_model_id = *next_model_id;
    }
  }
  if (!valid_part_definition(part) || !valid_watermark(part, *next)) return invalid;
  Sketch base;
  if (!part.features.empty())
    if (const auto* first_sketch =
            std::get_if<PartSketch>(&part.features.front().operation))
      base = first_sketch->sketch;
  const auto height = part_height(part);
  return ProjectData{base, *revision, height, std::move(part), *next};
}

std::optional<std::string> encode_part_project(const ProjectData& project) {
  if (!project.part || project.revision == UINT64_MAX ||
      !valid_part_definition(*project.part) ||
      !valid_watermark(*project.part, project.next_feature_id)) return std::nullopt;
  const auto support_text = [](const SketchSupport& support) -> std::string {
    if (support.is_face()) {
      const auto number_array = [](const FaceReference& values)
          -> std::optional<std::string> {
        std::string out = "[";
        for (std::size_t index = 0; index < values.size(); ++index) {
          const auto number = number_text(values[index]);
          if (!number) return std::nullopt;
          if (index) out += ',';
          out += *number;
        }
        out += ']';
        return out;
      };
      const auto reference = number_array(support.face_reference);
      const auto offset = number_text(support.offset);
      if (!reference || !offset || !support.support) return {};
      return "{\"kind\":\"face\",\"body\":\"" +
             std::to_string(support.support) + "\",\"reference\":" +
             *reference + ",\"offset\":" + *offset + "}";
    }
    if (support.is_fixed()) {
      const auto vector_text = [](const std::array<double, 3>& values)
          -> std::optional<std::string> {
        std::string out = "[";
        for (std::size_t index = 0; index < 3; ++index) {
          const auto number = number_text(values[index]);
          if (!number) return std::nullopt;
          if (index) out += ',';
          out += *number;
        }
        out += ']';
        return out;
      };
      const auto origin = vector_text(support.fixed.origin);
      const auto normal = vector_text(support.fixed.normal);
      const auto x_axis = vector_text(support.fixed.x_axis);
      if (!origin || !normal || !x_axis) return {};
      return "{\"kind\":\"fixed\",\"origin\":" + *origin +
             ",\"normal\":" + *normal + ",\"x_axis\":" + *x_axis + "}";
    }
    if (support.is_body()) {
      const std::pair<BodyFace, std::string_view> faces[] = {
          {BodyFace::kTop, "top"},     {BodyFace::kBottom, "bottom"},
          {BodyFace::kFront, "front"}, {BodyFace::kBack, "back"},
          {BodyFace::kRight, "right"}, {BodyFace::kLeft, "left"}};
      for (const auto& entry : faces)
        if (entry.first == support.face)
          return "{\"kind\":\"body\",\"body\":\"" + std::to_string(support.support) +
                 "\",\"face\":\"" + std::string(entry.second) + "\"}";
      return {};
    }
    const std::pair<SketchPlane, std::string_view> planes[] = {
        {SketchPlane::kXy, "xy"},
        {SketchPlane::kXz, "xz"},
        {SketchPlane::kYz, "yz"}};
    for (const auto& entry : planes)
      if (entry.first == support.datum)
        return "{\"kind\":\"plane\",\"plane\":\"" + std::string(entry.second) + "\"}";
    return {};
  };
  std::size_t records = project.part->features.size();
  const bool has_selected = std::any_of(project.part->features.begin(), project.part->features.end(),
      [](const PartFeature& f) { return std::holds_alternative<PartFilletEdges>(f.operation); });
  const bool has_fillet = std::any_of(project.part->features.begin(), project.part->features.end(),
      [](const PartFeature& f) { return std::holds_alternative<PartFilletAllEdges>(f.operation); });
  const bool has_chamfer = std::any_of(
      project.part->features.begin(), project.part->features.end(),
      [](const PartFeature& f) {
        return std::holds_alternative<PartChamferAllEdges>(f.operation) ||
               std::holds_alternative<PartChamferEdges>(f.operation);
      });
  const bool has_shell = std::any_of(
      project.part->features.begin(), project.part->features.end(),
      [](const PartFeature& f) {
        return std::holds_alternative<PartShell>(f.operation);
      });
  const bool has_body_array = std::any_of(
      project.part->features.begin(), project.part->features.end(),
      [](const PartFeature& f) {
        return std::holds_alternative<PartBodyMirror>(f.operation) ||
               std::holds_alternative<PartBodyPattern>(f.operation);
      });
  const bool has_face_support = std::any_of(
      project.part->features.begin(), project.part->features.end(),
      [](const PartFeature& f) {
        if (const auto* sketch = std::get_if<PartSketch>(&f.operation))
          return sketch->support.is_face();
        return false;
      });
  const bool has_bounded = std::any_of(project.part->features.begin(), project.part->features.end(),
      [](const PartFeature& f) { return std::holds_alternative<PartBoundedCut>(f.operation); });
  const bool has_primitive = std::any_of(
      project.part->features.begin(), project.part->features.end(),
      [](const PartFeature& f) {
        return std::holds_alternative<PartBoxPrimitive>(f.operation) ||
               std::holds_alternative<PartEllipsoidPrimitive>(f.operation) ||
               std::holds_alternative<PartCylinderPrimitive>(f.operation) ||
               std::holds_alternative<PartTorusPrimitive>(f.operation) ||
               std::holds_alternative<PartWoolPrimitive>(f.operation);
      });
  const bool has_duplicate = std::any_of(
      project.part->features.begin(), project.part->features.end(),
      [](const PartFeature& f) {
        return std::holds_alternative<PartMirror>(f.operation) ||
               std::holds_alternative<PartPattern>(f.operation);
      });
  const auto rotated = [](const auto& primitive) {
    return primitive.rotation[0] != 0 || primitive.rotation[1] != 0 ||
           primitive.rotation[2] != 0;
  };
  bool has_rotation = false;
  for (const auto& f : project.part->features) {
    if (const auto* value = std::get_if<PartBoxPrimitive>(&f.operation))
      has_rotation = has_rotation || rotated(*value);
    else if (const auto* value =
                 std::get_if<PartEllipsoidPrimitive>(&f.operation))
      has_rotation = has_rotation || rotated(*value);
    else if (const auto* value =
                 std::get_if<PartCylinderPrimitive>(&f.operation))
      has_rotation = has_rotation || rotated(*value);
    else if (const auto* value = std::get_if<PartTorusPrimitive>(&f.operation))
      has_rotation = has_rotation || rotated(*value);
    else if (const auto* value = std::get_if<PartWoolPrimitive>(&f.operation))
      has_rotation = has_rotation || rotated(*value);
  }
  std::size_t script_bodies = 0;
  for (const auto& f : project.part->features)
    if (std::holds_alternative<PartScriptBody>(f.operation)) ++script_bodies;
  const bool has_script_body = script_bodies > 0;
  const bool multi_body = script_bodies > 1;
  const bool has_layer_parent = std::any_of(
      project.part->layers.begin(), project.part->layers.end(),
      [](const PartLayer& layer) { return !layer.parent.empty(); });
  const bool has_reversed_extrusion = std::any_of(
      project.part->features.begin(), project.part->features.end(),
      [](const PartFeature& f) {
        const auto* extrusion = std::get_if<PartExtrusion>(&f.operation);
        return extrusion && extrusion->reversed;
      });
  const bool has_new_body_extrusion = std::any_of(
      project.part->features.begin(), project.part->features.end(),
      [](const PartFeature& f) {
        const auto* extrusion = std::get_if<PartExtrusion>(&f.operation);
        return extrusion && extrusion->new_body;
      });
  const bool has_taper_extrusion = std::any_of(
      project.part->features.begin(), project.part->features.end(),
      [](const PartFeature& f) {
        const auto* extrusion = std::get_if<PartExtrusion>(&f.operation);
        return extrusion && extrusion->top_scale != 1.0;
      });
  const bool has_models = !project.part->assembly.models.empty();
  const bool needs_model_fields = has_models || has_chamfer || has_shell ||
                                   has_body_array || has_face_support ||
                                   !project.part->parameter_specs.empty() ||
                                   !project.part->parameter_bindings.empty();
  const bool has_constraints = !project.part->assembly.constraints.empty();
  const bool has_reference_constraints = std::any_of(
      project.part->assembly.constraints.begin(),
      project.part->assembly.constraints.end(),
      [](const AssemblyConstraint& constraint) {
        return constraint.first_reference.kind != AssemblyReferenceKind::kNone ||
               constraint.second_reference.kind != AssemblyReferenceKind::kNone;
      });
  const bool has_assembly = !project.part->assembly.bodies.empty() ||
                            !project.part->assembly.meshes.empty() ||
                            has_models || has_constraints;
  const bool has_parameter_specs = !project.part->parameter_specs.empty();
  const bool has_parameter_bindings =
      !project.part->parameter_bindings.empty();
  const bool emit_parameter_specs = has_parameter_specs || has_parameter_bindings;
  const bool has_full_root_fields =
      has_assembly || has_new_body_extrusion || has_taper_extrusion ||
      has_chamfer || has_shell || has_body_array || has_face_support ||
      has_parameter_specs || has_parameter_bindings;
  const bool has_text_face = std::any_of(
      project.part->features.begin(), project.part->features.end(),
      [](const PartFeature& f) {
        const auto* text = std::get_if<PartSketchText>(&f.operation);
        return text && text->face != BodyFace::kTop;
      });
  const bool has_layers = !project.part->layers.empty() ||
      std::any_of(project.part->features.begin(),
                  project.part->features.end(),
                  [](const PartFeature& f) { return f.layer != "main"; });
  // Version 25+ requires the parent key in every layer object even when the
  // layer has no parent. Higher formats can be forced by features unrelated to
  // layers, so decide from the selected format rather than from the data only.
  const bool layer_parent_field =
      has_layer_parent || has_text_face || has_reversed_extrusion ||
      has_full_root_fields;
  const bool has_sketch_text = std::any_of(
      project.part->features.begin(), project.part->features.end(),
      [](const PartFeature& f) {
        return std::holds_alternative<PartSketchText>(f.operation);
      });
  const bool has_sketch_mirror = std::any_of(
      project.part->features.begin(), project.part->features.end(),
      [](const PartFeature& f) {
        return std::holds_alternative<PartSketchMirror>(f.operation);
      });
  const bool has_sketch_pattern = std::any_of(
      project.part->features.begin(), project.part->features.end(),
      [](const PartFeature& f) {
        return std::holds_alternative<PartSketchPattern>(f.operation);
      });
  const bool has_helix_profile = std::any_of(
      project.part->features.begin(), project.part->features.end(),
      [](const PartFeature& f) {
        const auto* helix = std::get_if<PartHelixSweep>(&f.operation);
        return helix && helix->profile != 0;
      });
  const bool has_boolean = std::any_of(
      project.part->features.begin(), project.part->features.end(),
      [](const PartFeature& f) {
        return std::holds_alternative<PartBoolean>(f.operation);
      });
  const bool has_emboss = std::any_of(
      project.part->features.begin(), project.part->features.end(),
      [](const PartFeature& f) {
        return std::holds_alternative<PartEmboss>(f.operation);
      });
  const bool has_clearance = project.part->clearance != 0;
  const bool has_helix = std::any_of(
      project.part->features.begin(), project.part->features.end(),
      [](const PartFeature& f) {
        return std::holds_alternative<PartHelixSweep>(f.operation);
      });
  const bool has_fixed_plane = std::any_of(
      project.part->features.begin(), project.part->features.end(),
      [](const PartFeature& f) {
        const auto* sketch = std::get_if<PartSketch>(&f.operation);
        return sketch && sketch->support.is_fixed();
      });
  const bool has_parameters = !project.part->parameters.empty();
  const bool has_expression = std::any_of(
      project.part->features.begin(), project.part->features.end(),
      [](const PartFeature& f) {
        if (const auto* e = std::get_if<PartExtrusion>(&f.operation))
          return e->height.is_expression();
        if (const auto* c = std::get_if<PartBoundedCut>(&f.operation))
          return c->depth.is_expression();
        return false;
      });
  std::string bytes = "{\"format\":\"SketchCAD\",\"version\":" +
      std::string(has_parameter_bindings
                      ? "39"
                      : has_parameter_specs
                      ? "38"
                      : has_face_support
                      ? "37"
                      : has_body_array
                      ? "36"
                      : has_shell
                      ? "35"
                      : has_chamfer
                      ? "34"
                      : has_models
                      ? "33"
                      : has_taper_extrusion
                      ? "32"
                      : has_new_body_extrusion
                      ? "31"
                      : has_reference_constraints
                      ? "30"
                      : has_constraints
                      ? "29"
                      : has_assembly
                      ? "28"
                      : has_reversed_extrusion
                      ? "27"
                      : has_text_face
                      ? "26"
                      : has_layer_parent
                      ? "25"
                      : has_layers
                      ? "24"
                      : has_sketch_text
                      ? "23"
                      : has_sketch_mirror
                      ? "22"
                      : has_sketch_pattern
                      ? "21"
                      : has_helix_profile
                      ? "20"
                      : has_boolean
                      ? "19"
                      : has_emboss
                      ? "18"
                      : has_clearance
                      ? "17"
                      : has_helix
                      ? "16"
                      : multi_body
                      ? "15"
                      : has_script_body
                      ? "14"
                      : has_fixed_plane
                      ? "13"
                      : has_parameters || has_expression
                      ? "12"
                      : has_duplicate ? "11" : has_rotation ? "10" : has_primitive ? "9"
                                                      : has_bounded ? "8"
                                                      : has_selected ? "7"
                                                      : has_fillet ? "6" : "5") +
      ",\"units\":\"mm\",\"revision\":\"" +
      std::to_string(project.revision) + "\",\"next_feature_id\":\"" +
      std::to_string(project.next_feature_id) + "\"";
  if (has_clearance || has_emboss || has_boolean || has_helix_profile ||
      has_sketch_pattern || has_sketch_mirror || has_sketch_text ||
      has_layers || has_reversed_extrusion || has_full_root_fields) {
    const auto clearance = number_text(project.part->clearance);
    if (!clearance) return std::nullopt;
    bytes += ",\"clearance\":" + *clearance;
  }
  if (has_layers) {
    bytes += ",\"layers\":[";
    bool first_layer = true;
    for (const auto& layer : project.part->layers) {
      if (!first_layer) bytes += ',';
      first_layer = false;
      bytes += "{\"name\":";
      if (!append_json_string(bytes, layer.name)) return std::nullopt;
      bytes += ",\"color\":";
      if (!append_json_string(bytes, layer.color)) return std::nullopt;
      bytes += ",\"visible\":";
      bytes += layer.visible ? "true" : "false";
      if (layer_parent_field) {
        bytes += ",\"parent\":";
        if (!append_json_string(bytes, layer.parent)) return std::nullopt;
      }
      bytes += "}";
    }
    bytes += "],\"feature_layers\":{";
    bool first_layer_feature = true;
    for (const auto& feature : project.part->features) {
      if (feature.layer == "main") continue;
      if (!first_layer_feature) bytes += ',';
      first_layer_feature = false;
      bytes += "\"" + std::to_string(feature.id) + "\":";
      if (!append_json_string(bytes, feature.layer)) return std::nullopt;
    }
    bytes += "}";
  } else if (has_text_face || has_layer_parent || has_reversed_extrusion ||
             has_full_root_fields) {
    bytes += ",\"layers\":[],\"feature_layers\":{}";
  }
  // Decoder versions 12+ require the named-parameter array even when it is
  // empty. Several unrelated feature flags (layers, sketch mirror/text) also
  // raise the selected version, so include them explicitly.
  if (has_parameters || has_expression || has_fixed_plane ||
      has_script_body || has_helix || has_clearance || has_emboss ||
      has_boolean || has_helix_profile || has_sketch_pattern ||
      has_sketch_mirror || has_sketch_text || has_text_face ||
      has_layers || has_reversed_extrusion || has_assembly ||
      has_parameter_specs || has_parameter_bindings || has_full_root_fields) {
    bytes += ",\"parameters\":[";
    bool first_parameter = true;
    for (const auto& parameter : project.part->parameters) {
      if (!first_parameter) bytes += ',';
      first_parameter = false;
      bytes += "{\"name\":";
      if (!append_json_string(bytes, parameter.name)) return std::nullopt;
      bytes += ",\"expression\":";
      if (!append_json_string(bytes, parameter.expression)) return std::nullopt;
      bytes += '}';
    }
    bytes += ']';
  }
  if (emit_parameter_specs) {
    bytes += ",\"parameter_specs\":[";
    bool first_spec = true;
    for (const auto& spec : project.part->parameter_specs) {
      if (!first_spec) bytes += ',';
      first_spec = false;
      bytes += "{\"name\":";
      if (!append_json_string(bytes, spec.name)) return std::nullopt;
      bytes += ",\"label\":";
      if (!append_json_string(bytes, spec.label)) return std::nullopt;
      bytes += ",\"type\":\"";
      switch (spec.type) {
        case PartParameterType::kLength: bytes += "length"; break;
        case PartParameterType::kNumber: bytes += "number"; break;
        case PartParameterType::kInteger: bytes += "integer"; break;
        case PartParameterType::kBoolean: bytes += "boolean"; break;
        case PartParameterType::kEnum: bytes += "enum"; break;
        case PartParameterType::kString: bytes += "string"; break;
      }
      bytes += "\",\"role\":\"";
      bytes += spec.role == PartParameterRole::kDerived ? "derived" : "input";
      bytes += "\",\"unit\":";
      if (!append_json_string(bytes, spec.unit)) return std::nullopt;
      bytes += ",\"favorite\":";
      bytes += spec.favorite ? "true" : "false";
      bytes += ",\"group\":";
      if (!append_json_string(bytes, spec.group)) return std::nullopt;
      bytes += ",\"order\":" + std::to_string(spec.order);
      const auto append_optional = [&bytes](const char* key,
                                            const std::optional<double>& value) {
        bytes += ",\"";
        bytes += key;
        bytes += "\":";
        if (!value) {
          bytes += "null";
          return true;
        }
        const auto number = number_text(*value);
        if (!number) return false;
        bytes += *number;
        return true;
      };
      if (!append_optional("min", spec.minimum) ||
          !append_optional("max", spec.maximum) ||
          !append_optional("step", spec.step))
        return std::nullopt;
      bytes += ",\"values\":[";
      for (std::size_t index = 0; index < spec.enum_values.size(); ++index) {
        if (index) bytes += ',';
        if (!append_json_string(bytes, spec.enum_values[index]))
          return std::nullopt;
      }
      bytes += "]}";
    }
    bytes += ']';
  }
  if (has_parameter_bindings) {
    bytes += ",\"parameter_bindings\":[";
    bool first_binding = true;
    for (const auto& binding : project.part->parameter_bindings) {
      if (!first_binding) bytes += ',';
      first_binding = false;
      bytes += "{\"parameter\":";
      if (!append_json_string(bytes, binding.parameter)) return std::nullopt;
      bytes += ",\"target\":";
      if (!append_json_string(bytes, binding.target)) return std::nullopt;
      bytes += '}';
    }
    bytes += ']';
  }
  if (has_full_root_fields) {
    const auto append_vec3 = [&bytes](const std::array<double, 3>& values) {
      bytes += '[';
      for (std::size_t index = 0; index < 3; ++index) {
        const auto number = number_text(values[index]);
        if (!number) return false;
        if (index) bytes += ',';
        bytes += *number;
      }
      bytes += ']';
      return true;
    };
    bytes += ",\"assembly\":{\"bodies\":[";
    bool first_body = true;
    for (const auto& placement : project.part->assembly.bodies) {
      if (!first_body) bytes += ',';
      first_body = false;
      bytes += "{\"body\":\"" + std::to_string(placement.body) +
               "\",\"translation\":";
      if (!append_vec3(placement.translation)) return std::nullopt;
      bytes += ",\"rotation\":";
      if (!append_vec3(placement.rotation)) return std::nullopt;
      bytes += ",\"visible\":";
      bytes += placement.visible ? "true" : "false";
      bytes += '}';
    }
    bytes += "],\"meshes\":[";
    bool first_mesh = true;
    for (const auto& component : project.part->assembly.meshes) {
      if (!first_mesh) bytes += ',';
      first_mesh = false;
      bytes += "{\"id\":\"" + std::to_string(component.id) + "\",\"name\":";
      if (!append_json_string(bytes, component.name)) return std::nullopt;
      bytes += ",\"path\":";
      if (!append_json_string(bytes, component.path)) return std::nullopt;
      bytes += ",\"shell\":" + std::to_string(component.shell);
      bytes += ",\"translation\":";
      if (!append_vec3(component.translation)) return std::nullopt;
      bytes += ",\"rotation\":";
      if (!append_vec3(component.rotation)) return std::nullopt;
      bytes += ",\"visible\":";
      bytes += component.visible ? "true" : "false";
      bytes += '}';
    }
    bytes += "],\"next_mesh_id\":\"" +
             std::to_string(project.part->assembly.next_mesh_id) + "\"";
    if (needs_model_fields) {
      bytes += ",\"models\":[";
      bool first_model = true;
      for (const auto& component : project.part->assembly.models) {
        if (!first_model) bytes += ',';
        first_model = false;
        bytes += "{\"id\":\"" + std::to_string(component.id) +
                 "\",\"name\":";
        if (!append_json_string(bytes, component.name)) return std::nullopt;
        bytes += ",\"path\":";
        if (!append_json_string(bytes, component.path)) return std::nullopt;
        bytes += ",\"translation\":";
        if (!append_vec3(component.translation)) return std::nullopt;
        bytes += ",\"rotation\":";
        if (!append_vec3(component.rotation)) return std::nullopt;
        bytes += ",\"visible\":";
        bytes += component.visible ? "true" : "false";
        bytes += '}';
      }
      bytes += "],\"next_model_id\":\"" +
               std::to_string(project.part->assembly.next_model_id) + "\"";
    }
    if (has_constraints || needs_model_fields || has_new_body_extrusion ||
        has_taper_extrusion) {
      bytes += ",\"constraints\":[";
      bool first_constraint = true;
      for (const auto& constraint : project.part->assembly.constraints) {
        if (!first_constraint) bytes += ',';
        first_constraint = false;
        bytes += "{\"id\":\"" + std::to_string(constraint.id) +
                 "\",\"kind\":";
        if (!append_json_string(bytes, constraint_kind_text(constraint.kind)))
          return std::nullopt;
        bytes += ",\"first\":";
        if (!append_json_string(bytes, component_text(constraint.first)))
          return std::nullopt;
        bytes += ",\"second\":";
        if (!append_json_string(bytes, component_text(constraint.second)))
          return std::nullopt;
        bytes += ",\"first_axis\":";
        if (!append_json_string(bytes, axis_text(constraint.first_axis)))
          return std::nullopt;
        bytes += ",\"second_axis\":";
        if (!append_json_string(bytes, axis_text(constraint.second_axis)))
          return std::nullopt;
        const auto value = number_text(constraint.value);
        if (!value) return std::nullopt;
        bytes += ",\"value\":" + *value;
        if (constraint.first_reference.kind != AssemblyReferenceKind::kNone &&
            constraint.second_reference.kind != AssemblyReferenceKind::kNone) {
          const auto append_reference = [&](const AssemblyReference& reference) {
            bytes += "{\"kind\":";
            if (!append_json_string(bytes, reference_kind_text(reference.kind)))
              return false;
            bytes += ",\"point\":";
            if (!append_vec3(reference.point)) return false;
            bytes += ",\"direction\":";
            if (!append_vec3(reference.direction)) return false;
            bytes += '}';
            return true;
          };
          bytes += ",\"first_reference\":";
          if (!append_reference(constraint.first_reference))
            return std::nullopt;
          bytes += ",\"second_reference\":";
          if (!append_reference(constraint.second_reference))
            return std::nullopt;
        }
        bytes += "}";
      }
      bytes += "],\"next_constraint_id\":\"" +
               std::to_string(project.part->assembly.next_constraint_id) +
               "\"";
    }
    bytes += "}";
  }
  bytes += ",\"features\":[";
  const bool writes_rotation = has_rotation || has_duplicate ||
                               has_parameter_specs || has_parameter_bindings;
  const auto append_rotation = [&bytes](const std::array<double, 3>& rotation) {
    bytes += ",\"rotation\":[";
    for (std::size_t index = 0; index < 3; ++index) {
      const auto text = number_text(rotation[index]);
      if (!text) return false;
      if (index) bytes += ',';
      bytes += *text;
    }
    bytes += ']';
    return true;
  };
  const auto append_length = [](std::string& out, const Length& value) {
    if (value.is_expression())
      return append_json_string(out, value.expression());
    const auto number = number_text(value.millimetres());
    if (!number) return false;
    out += *number;
    return true;
  };
  bool first = true;
  for (const auto& f : project.part->features) {
    if (!first) bytes += ',';
    first = false;
    bytes += "{\"id\":\"" + std::to_string(f.id) + "\",\"kind\":\"";
    if (const auto* s = std::get_if<PartSketch>(&f.operation)) {
      records += s->sketch.entities().size() + s->sketch.constraints().size();
      const auto nested = encode_project({s->sketch, 0});
      const auto support = support_text(s->support);
      if (!nested || support.empty()) return std::nullopt;
      bytes += "sketch\",\"support\":" + support + ",\"sketch\":" + *nested + "}";
    } else if (const auto* e = std::get_if<PartExtrusion>(&f.operation)) {
      bytes += "extrusion\",\"source\":\"" + std::to_string(e->sketch) +
               "\",\"height\":";
      if (!append_length(bytes, e->height)) return std::nullopt;
      if (e->reversed) bytes += ",\"reversed\":true";
      if (e->new_body) bytes += ",\"new_body\":true";
      if (e->top_scale != 1.0) {
        const auto scale = number_text(e->top_scale);
        if (!scale) return std::nullopt;
        bytes += ",\"top_scale\":" + *scale;
      }
      bytes += "}";
    } else if (const auto* fillet = std::get_if<PartFilletAllEdges>(&f.operation)) {
      char number[64];
      const auto result = std::to_chars(number, number + sizeof(number), fillet->radius);
      if (result.ec != std::errc{}) return std::nullopt;
      bytes += "fillet_all\",\"body\":\"" + std::to_string(fillet->body) +
               "\",\"radius\":" + std::string(number, result.ptr) + "}";
    } else if (const auto* fillet = std::get_if<PartFilletEdges>(&f.operation)) {
      char number[64];
      const auto radius = std::to_chars(number, number + sizeof(number), fillet->radius);
      if (radius.ec != std::errc{}) return std::nullopt;
      bytes += "fillet_edges\",\"body\":\"" + std::to_string(fillet->body) +
               "\",\"radius\":" + std::string(number, radius.ptr) + ",\"edges\":[";
      bool first_edge = true;
      for (const auto& reference : fillet->edges) {
        if (!first_edge) bytes += ',';
        first_edge = false;
        bytes += '[';
        bool first_value = true;
        for (const double value : reference) {
          if (!first_value) bytes += ',';
          first_value = false;
          const auto cell = std::to_chars(number, number + sizeof(number), value);
          if (cell.ec != std::errc{}) return std::nullopt;
          bytes += std::string(number, cell.ptr);
        }
        bytes += ']';
        ++records;
      }
      bytes += "]}";
    } else if (const auto* chamfer = std::get_if<PartChamferAllEdges>(&f.operation)) {
      char number[64];
      const auto result = std::to_chars(number, number + sizeof(number), chamfer->distance);
      if (result.ec != std::errc{}) return std::nullopt;
      bytes += "chamfer_all\",\"body\":\"" + std::to_string(chamfer->body) +
               "\",\"distance\":" + std::string(number, result.ptr) + "}";
    } else if (const auto* chamfer = std::get_if<PartChamferEdges>(&f.operation)) {
      char number[64];
      const auto distance = std::to_chars(number, number + sizeof(number), chamfer->distance);
      if (distance.ec != std::errc{}) return std::nullopt;
      bytes += "chamfer_edges\",\"body\":\"" + std::to_string(chamfer->body) +
               "\",\"distance\":" + std::string(number, distance.ptr) + ",\"edges\":[";
      bool first_edge = true;
      for (const auto& reference : chamfer->edges) {
        if (!first_edge) bytes += ',';
        first_edge = false;
        bytes += '[';
        bool first_value = true;
        for (const double value : reference) {
          if (!first_value) bytes += ',';
          first_value = false;
          const auto cell = std::to_chars(number, number + sizeof(number), value);
          if (cell.ec != std::errc{}) return std::nullopt;
          bytes += std::string(number, cell.ptr);
        }
        bytes += ']';
        ++records;
      }
      bytes += "]}";
    } else if (const auto* shell = std::get_if<PartShell>(&f.operation)) {
      char number[64];
      const auto thickness =
          std::to_chars(number, number + sizeof(number), shell->thickness);
      if (thickness.ec != std::errc{}) return std::nullopt;
      const char* opening = "top";
      if (shell->opening == BodyFace::kBottom) opening = "bottom";
      else if (shell->opening == BodyFace::kFront) opening = "front";
      else if (shell->opening == BodyFace::kBack) opening = "back";
      else if (shell->opening == BodyFace::kRight) opening = "right";
      else if (shell->opening == BodyFace::kLeft) opening = "left";
      bytes += "shell\",\"body\":\"" + std::to_string(shell->body) +
               "\",\"thickness\":" + std::string(number, thickness.ptr) +
               ",\"opening\":\"" + opening + "\"}";
    } else if (const auto* cut = std::get_if<PartBoundedCut>(&f.operation)) {
      bytes += "cut_depth\",\"source\":\"" + std::to_string(cut->sketch) +
               "\",\"body\":\"" + std::to_string(cut->body) +
               "\",\"depth\":";
      if (!append_length(bytes, cut->depth)) return std::nullopt;
      bytes += "}";
    } else if (const auto* cut = std::get_if<PartThroughCut>(&f.operation)) {
      bytes += "through_cut\",\"source\":\"" + std::to_string(cut->sketch) +
               "\",\"body\":\"" + std::to_string(cut->body) + "\"}";
    } else if (const auto* mirror = std::get_if<PartMirror>(&f.operation)) {
      bytes += "mirror\",\"body\":\"" + std::to_string(mirror->body) +
               "\",\"axis\":\"" + axis_text(mirror->axis) + "\"}";
      ++records;
    } else if (const auto* pattern = std::get_if<PartPattern>(&f.operation)) {
      const auto step_x = number_text(pattern->step_x);
      const auto step_y = number_text(pattern->step_y);
      if (!step_x || !step_y) return std::nullopt;
      bytes += "pattern\",\"body\":\"" + std::to_string(pattern->body) +
               "\",\"count_x\":" + std::to_string(pattern->count_x) +
               ",\"count_y\":" + std::to_string(pattern->count_y) +
               ",\"step_x\":" + *step_x + ",\"step_y\":" + *step_y + "}";
      ++records;
    } else if (const auto* mirror =
                   std::get_if<PartBodyMirror>(&f.operation)) {
      bytes += "body_mirror\",\"body\":\"" +
               std::to_string(mirror->body) + "\",\"axis\":\"" +
               axis_text(mirror->axis) + "\"}";
      ++records;
    } else if (const auto* pattern =
                   std::get_if<PartBodyPattern>(&f.operation)) {
      const auto step_x = number_text(pattern->step_x);
      const auto step_y = number_text(pattern->step_y);
      if (!step_x || !step_y) return std::nullopt;
      bytes += "body_pattern\",\"body\":\"" +
               std::to_string(pattern->body) +
               "\",\"count_x\":" + std::to_string(pattern->count_x) +
               ",\"count_y\":" + std::to_string(pattern->count_y) +
               ",\"step_x\":" + *step_x + ",\"step_y\":" + *step_y + "}";
      ++records;
    } else if (const auto* box = std::get_if<PartBoxPrimitive>(&f.operation)) {
      bytes += "box\",\"body\":\"" + std::to_string(box->body) +
               "\",\"cut\":" + (box->cut ? "true" : "false");
      const char* fields[] = {"x", "y", "z", "hx", "hy", "hz"};
      const double values[] = {box->center[0], box->center[1], box->center[2],
                               box->half_extents[0], box->half_extents[1],
                               box->half_extents[2]};
      for (int i = 0; i < 6; ++i) {
        const auto text = number_text(values[i]);
        if (!text) return std::nullopt;
        bytes += ",\"" + std::string(fields[i]) + "\":" + *text;
      }
      if (writes_rotation && !append_rotation(box->rotation))
        return std::nullopt;
      bytes += "}";
    } else if (const auto* ellipsoid =
                   std::get_if<PartEllipsoidPrimitive>(&f.operation)) {
      bytes += "ellipsoid\",\"body\":\"" +
               std::to_string(ellipsoid->body) +
               "\",\"cut\":" + (ellipsoid->cut ? "true" : "false");
      const char* fields[] = {"x", "y", "z", "rx", "ry", "rz"};
      const double values[] = {
          ellipsoid->center[0], ellipsoid->center[1], ellipsoid->center[2],
          ellipsoid->radii[0], ellipsoid->radii[1], ellipsoid->radii[2]};
      for (int i = 0; i < 6; ++i) {
        const auto text = number_text(values[i]);
        if (!text) return std::nullopt;
        bytes += ",\"" + std::string(fields[i]) + "\":" + *text;
      }
      if (writes_rotation && !append_rotation(ellipsoid->rotation))
        return std::nullopt;
      bytes += "}";
    } else if (const auto* cylinder =
                   std::get_if<PartCylinderPrimitive>(&f.operation)) {
      const auto x = number_text(cylinder->center[0]);
      const auto y = number_text(cylinder->center[1]);
      const auto z = number_text(cylinder->center[2]);
      const auto radius = number_text(cylinder->radius);
      const auto height = number_text(cylinder->height);
      if (!x || !y || !z || !radius || !height) return std::nullopt;
      bytes += "cylinder\",\"body\":\"" +
               std::to_string(cylinder->body) +
               "\",\"cut\":" + (cylinder->cut ? "true" : "false") +
               ",\"x\":" + *x + ",\"y\":" + *y + ",\"z\":" + *z +
               ",\"radius\":" + *radius + ",\"height\":" + *height +
               ",\"axis\":\"" + axis_text(cylinder->axis) + "\"";
      if (writes_rotation && !append_rotation(cylinder->rotation))
        return std::nullopt;
      bytes += "}";
    } else if (const auto* wool = std::get_if<PartWoolPrimitive>(&f.operation)) {
      const auto x = number_text(wool->center[0]);
      const auto y = number_text(wool->center[1]);
      const auto z = number_text(wool->center[2]);
      const auto rx = number_text(wool->radii[0]);
      const auto ry = number_text(wool->radii[1]);
      const auto rz = number_text(wool->radii[2]);
      const auto bump = number_text(wool->bump_radius);
      if (!x || !y || !z || !rx || !ry || !rz || !bump)
        return std::nullopt;
      bytes += "wool\",\"body\":\"" + std::to_string(wool->body) +
               "\",\"x\":" + *x + ",\"y\":" + *y + ",\"z\":" + *z +
               ",\"rx\":" + *rx + ",\"ry\":" + *ry + ",\"rz\":" + *rz +
               ",\"bump_radius\":" + *bump + ",\"rings\":" +
               std::to_string(wool->rings) + ",\"segments\":" +
               std::to_string(wool->segments);
      if (writes_rotation && !append_rotation(wool->rotation))
        return std::nullopt;
      bytes += "}";
    } else if (const auto* torus =
                   std::get_if<PartTorusPrimitive>(&f.operation)) {
      const auto x = number_text(torus->center[0]);
      const auto y = number_text(torus->center[1]);
      const auto z = number_text(torus->center[2]);
      const auto major = number_text(torus->major_radius);
      const auto minor = number_text(torus->minor_radius);
      if (!x || !y || !z || !major || !minor) return std::nullopt;
      bytes += "torus\",\"body\":\"" + std::to_string(torus->body) +
               "\",\"cut\":" + (torus->cut ? "true" : "false") +
               ",\"x\":" + *x + ",\"y\":" + *y + ",\"z\":" + *z +
               ",\"major_radius\":" + *major + ",\"minor_radius\":" +
               *minor + ",\"axis\":\"" + axis_text(torus->axis) + "\"";
      if (writes_rotation && !append_rotation(torus->rotation))
        return std::nullopt;
      bytes += "}";
    } else if (const auto* helix = std::get_if<PartHelixSweep>(&f.operation)) {
      const auto radius = number_text(helix->radius);
      const auto pitch = number_text(helix->pitch);
      const auto height = number_text(helix->height);
      const auto width = number_text(helix->width);
      const auto thickness = number_text(helix->thickness);
      if (!radius || !pitch || !height || !width || !thickness)
        return std::nullopt;
      bytes += "helix\",\"radius\":" + *radius + ",\"pitch\":" + *pitch +
               ",\"height\":" + *height + ",\"width\":" + *width +
               ",\"thickness\":" + *thickness +
               ",\"right_handed\":" +
               (helix->right_handed ? "true" : "false");
      if (has_helix_profile)
        bytes += ",\"profile\":\"" + std::to_string(helix->profile) + "\"";
      bytes += "}";
    } else if (const auto* text = std::get_if<PartSketchText>(&f.operation)) {
      bytes += "sketch_text\",\"body\":\"" + std::to_string(text->body) +
               "\",\"text\":";
      if (!append_json_string(bytes, text->text)) return std::nullopt;
      bytes += ",\"height\":" + *number_text(text->height);
      if (has_text_face) {
        bytes += ",\"face\":\"";
        bytes += text->face == BodyFace::kBottom ? "bottom"
                 : text->face == BodyFace::kFront ? "front"
                 : text->face == BodyFace::kBack ? "back"
                 : text->face == BodyFace::kRight ? "right"
                 : text->face == BodyFace::kLeft ? "left" : "top";
        bytes += "\"";
      }
      bytes += "}";
    } else if (const auto* mirror =
                   std::get_if<PartSketchMirror>(&f.operation)) {
      bytes += "sketch_mirror\",\"source\":\"" +
               std::to_string(mirror->source) + "\",\"mirror_x\":" +
               (mirror->mirror_x ? "true" : "false") + ",\"seeds\":[";
      bool first_seed = true;
      for (const EntityId seed : mirror->seeds) {
        if (!first_seed) bytes += ',';
        first_seed = false;
        bytes += "\"" + std::to_string(seed) + "\"";
      }
      bytes += "]}";
    } else if (const auto* pattern =
                   std::get_if<PartSketchPattern>(&f.operation)) {
      bytes += "sketch_pattern\",\"source\":\"" +
               std::to_string(pattern->source) + "\",\"circular\":" +
               (pattern->circular ? "true" : "false") +
               ",\"count\":" + std::to_string(pattern->count) +
               ",\"count_y\":" + std::to_string(pattern->count_y) +
               ",\"step_x\":" + *number_text(pattern->step_x) +
               ",\"step_y\":" + *number_text(pattern->step_y) +
               ",\"step_degrees\":" + *number_text(pattern->step_degrees) +
               ",\"center\":[" + *number_text(pattern->center.x) + "," +
               *number_text(pattern->center.y) + "],\"seeds\":[";
      bool first_seed = true;
      for (const EntityId seed : pattern->seeds) {
        if (!first_seed) bytes += ',';
        first_seed = false;
        bytes += "\"" + std::to_string(seed) + "\"";
      }
      bytes += "]}";
    } else if (const auto* boolean = std::get_if<PartBoolean>(&f.operation)) {
      bytes += "boolean\",\"operation\":\"" +
               std::string(boolean->operation == BooleanOperation::kCut
                               ? "cut"
                               : "union") +
               "\",\"body_a\":\"" + std::to_string(boolean->body_a) +
               "\",\"body_b\":\"" + std::to_string(boolean->body_b) + "\"}";
    } else if (const auto* emboss = std::get_if<PartEmboss>(&f.operation)) {
      bytes += "emboss\",\"sketch\":\"" + std::to_string(emboss->sketch) +
               "\",\"body\":\"" + std::to_string(emboss->body) +
               "\",\"height\":";
      if (!append_length(bytes, emboss->height)) return std::nullopt;
      bytes += "}";
    } else if (const auto* script = std::get_if<PartScriptBody>(&f.operation)) {
      bytes += "script_body\",\"solid\":" + std::to_string(script->solid) +
               ",\"script\":";
      if (!append_json_string(bytes, script->script)) return std::nullopt;
      bytes += "}";
      ++records;
    } else {
      return std::nullopt;
    }
    if (records > kProjectMaxRecords || bytes.size() > kProjectMaxBytes)
      return std::nullopt;
  }
  bytes += "]}";
  if (bytes.size() > kProjectMaxBytes) return std::nullopt;
  return bytes;
}
}  // namespace sketchcad
