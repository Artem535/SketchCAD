#include "sketchcad/model_builder.h"

#include "sketchcad/sketch_text.h"

#include "sketchcad/sketch_fill.h"
#include "sketchcad/sketch_import.h"

#include <fstream>
#include <sstream>
#include <iomanip>
#include <iterator>

#include "sketchcad/sketch_pattern.h"

#include <algorithm>

#include "sketchcad/script_model.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <span>
#include <limits>
#include <type_traits>
#include <utility>

#include "sketchcad/diagnostics.h"
#include "sketchcad/part_feature.h"
#include "sketchcad/sketch_profile.h"
#include "sketchcad/solver.h"

namespace sketchcad {
namespace {

bool finite_number(double value) { return std::isfinite(value); }

bool valid_length(double value) { return valid_extrusion_height(value); }

bool valid_coordinate(double value) {
  return finite_number(value) && std::abs(value) <= 1e6;
}

bool valid_rotation(const std::array<double, 3>& rotation) {
  for (const double angle : rotation)
    if (!finite_number(angle) || std::abs(angle) > 3600) return false;
  return true;
}

std::string face_name(BodyFace face) {
  switch (face) {
    case BodyFace::kTop: return "top";
    case BodyFace::kBottom: return "bottom";
    case BodyFace::kFront: return "front";
    case BodyFace::kBack: return "back";
    case BodyFace::kRight: return "right";
    case BodyFace::kLeft: return "left";
    default: return "unknown";
  }
}

std::string plane_name(SketchPlane plane) {
  switch (plane) {
    case SketchPlane::kXy: return "XY";
    case SketchPlane::kXz: return "XZ";
    case SketchPlane::kYz: return "YZ";
    default: return "unknown";
  }
}

}  // namespace

SketchSupportRef SketchSupportRef::plane(SketchPlane value) {
  SketchSupportRef reference;
  reference.kind = Kind::kPlane;
  reference.datum = value;
  return reference;
}

SketchSupportRef SketchSupportRef::body_face(std::string body_name,
                                             BodyFace value) {
  SketchSupportRef reference;
  reference.kind = Kind::kBody;
  reference.body = std::move(body_name);
  reference.face = value;
  return reference;
}

std::string parameter_error_text(const ParameterFailure& failure) {
  const std::string name = failure.name.empty() ? "?" : failure.name;
  switch (failure.reason) {
    case ParameterError::kInvalidName:
      return "parameter " + name + ": invalid name";
    case ParameterError::kDuplicateName:
      return "parameter " + name + ": duplicate name";
    case ParameterError::kEmptyExpression:
      return "parameter " + name + ": empty expression";
    case ParameterError::kLimit:
      return "parameter " + name + ": limit exceeded";
    case ParameterError::kSyntax:
      return "parameter " + name + ": syntax error";
    case ParameterError::kUnknownName:
      return "parameter " + name + ": unknown name " + failure.reference;
    case ParameterError::kCycle:
      return "parameter " + name + ": cycle through " + failure.reference;
    case ParameterError::kDivisionByZero:
      return "parameter " + name + ": division by zero";
    case ParameterError::kNotFinite:
      return "parameter " + name + ": result is not finite";
    case ParameterError::kOutOfRange:
      return "parameter " + name + ": value out of range";
    case ParameterError::kNone:
      break;
  }
  return "parameter " + name + ": invalid";
}

std::string_view model_tool_name(ModelToolKind kind) {
  switch (kind) {
    case ModelToolKind::kCreateSketch: return "sketch_create";
    case ModelToolKind::kAddRectangle: return "sketch_rectangle";
    case ModelToolKind::kAddCircle: return "sketch_circle";
    case ModelToolKind::kAddLine: return "sketch_line";
    case ModelToolKind::kAddPolyline: return "sketch_polyline";
    case ModelToolKind::kAddSpline: return "sketch_spline";
    case ModelToolKind::kTraceImage: return "sketch_trace";
    case ModelToolKind::kAddBox: return "solid_box";
    case ModelToolKind::kAddEllipsoid: return "solid_ellipsoid";
    case ModelToolKind::kAddCylinder: return "solid_cylinder";
    case ModelToolKind::kAddTorus: return "solid_torus";
    case ModelToolKind::kAddWool: return "solid_wool";
    case ModelToolKind::kMirror: return "solid_mirror";
    case ModelToolKind::kPattern: return "solid_pattern";
    case ModelToolKind::kAddArc: return "sketch_arc";
    case ModelToolKind::kExtrude: return "feature_extrude";
    case ModelToolKind::kCutThrough: return "feature_cut_through";
    case ModelToolKind::kCutDepth: return "feature_cut_depth";
    case ModelToolKind::kFilletAll: return "feature_fillet_all";
    case ModelToolKind::kFilletEdges: return "feature_fillet_edges";
    case ModelToolKind::kSetParameter: return "set_parameter";
    case ModelToolKind::kScriptImport: return "script_import";
    case ModelToolKind::kScriptRevise: return "script_revise";
    case ModelToolKind::kHelix: return "solid_helix";
    case ModelToolKind::kSketchPattern: return "sketch_pattern";
    case ModelToolKind::kSketchMirror: return "sketch_mirror";
    case ModelToolKind::kSetClearance: return "set_clearance";
    case ModelToolKind::kSketchImport: return "sketch_import";
    case ModelToolKind::kText: return "feature_text";
    case ModelToolKind::kBoolean: return "solid_boolean";
    case ModelToolKind::kSketchFill: return "sketch_fill";
    case ModelToolKind::kSketchHoneycomb: return "sketch_honeycomb";
  }
  return {};
}

std::vector<ToolSchema> model_tool_schema() {
  return {
      {"sketch_create", {"name", "support"}},
      {"sketch_rectangle", {"sketch", "x", "y", "width", "height"}},
      {"sketch_circle", {"sketch", "x", "y", "radius"}},
      {"sketch_line", {"sketch", "x1", "y1", "x2", "y2"}},
      {"sketch_polyline", {"sketch", "points", "closed"}},
      {"sketch_spline", {"sketch", "points"}},
      {"sketch_trace", {"sketch"}},
      {"solid_primitive", {"shape", "x", "y", "z"}},
      {"solid_mirror", {"axis"}},
      {"solid_pattern", {"count_x", "step_x"}},
      {"sketch_arc",
       {"sketch", "x", "y", "radius", "start_degrees", "sweep_degrees"}},
      {"feature_extrude", {"sketch", "height"}},
      {"feature_cut_through", {"sketch"}},
      {"feature_cut_depth", {"sketch", "depth"}},
      {"feature_fillet_all", {"radius"}},
      {"feature_fillet_edges", {"radius", "edges"}},
      {"set_parameter", {"name", "expression"}},
      {"script_import", {"script"}},
      {"script_revise", {"script"}},
      {"solid_helix", {"radius", "pitch", "height", "width", "thickness"}},
      {"sketch_pattern", {"sketch", "count_x", "step_x", "count_y", "step_y"}},
      {"sketch_mirror", {"sketch", "axis"}},
      {"set_clearance", {"millimetres"}},
      {"sketch_import", {"sketch", "path"}},
      {"feature_text", {"text", "height", "depth"}},
      {"solid_boolean", {"operation", "body_a", "body_b"}},
      {"sketch_fill", {"sketch", "step_x", "step_y", "width", "height"}},
      {"sketch_honeycomb", {"sketch", "cell", "wall"}},
  };
}

std::optional<FeatureId> ModelSession::allocate() {
  if (next_id_ == 0 || next_id_ == std::numeric_limits<FeatureId>::max())
    return std::nullopt;
  return next_id_++;
}

bool ModelSession::available(const std::string& name) const {
  return !name.empty() && names_.find(name) == names_.end();
}

std::string ModelSession::auto_name(std::string_view prefix) {
  for (std::size_t index = 1;; ++index) {
    const auto candidate = std::string(prefix) + std::to_string(index);
    if (available(candidate)) return candidate;
  }
}

PartSketch* ModelSession::sketch_named(const std::string& name) {
  const auto found = names_.find(name);
  if (found == names_.end()) return nullptr;
  for (auto& feature : part_.features)
    if (feature.id == found->second)
      return std::get_if<PartSketch>(&feature.operation);
  return nullptr;
}

bool ModelSession::profile_named(const std::string& name) const {
  const auto found = names_.find(name);
  if (found == names_.end()) return false;
  for (const auto& feature : part_.features) {
    if (feature.id != found->second) continue;
    return std::holds_alternative<PartSketch>(feature.operation) ||
           std::holds_alternative<PartSketchPattern>(feature.operation) ||
           std::holds_alternative<PartSketchMirror>(feature.operation);
  }
  return false;
}

void ModelSession::seed(const PartDefinition& definition) {
  part_ = definition;
  names_.clear();
  names_by_id_.clear();
  next_id_ = 1;
  tip_ = 0;
  touched_ = false;
  for (const auto& feature : part_.features) {
    if (feature.id == std::numeric_limits<FeatureId>::max()) {
      next_id_ = 0;
    } else if (next_id_ != 0 && feature.id >= next_id_) {
      next_id_ = feature.id + 1;
    }
    if (!std::holds_alternative<PartSketch>(feature.operation))
      tip_ = feature.id;
    const auto name = "F" + std::to_string(feature.id);
    names_[name] = feature.id;
    names_by_id_[feature.id] = name;
  }
}

std::optional<FeatureId> ModelSession::find(const std::string& name) const {
  const auto found = names_.find(name);
  if (found == names_.end()) return std::nullopt;
  return found->second;
}

ToolResult ModelSession::apply(const ModelTool& tool) {
  const auto backup_part = part_;
  const auto backup_names = names_;
  const auto backup_by_id = names_by_id_;
  const auto backup_tip = tip_;
  const auto backup_next = next_id_;
  const bool backup_touched = touched_;
  const auto fail = [&](std::string error) {
    part_ = backup_part;
    names_ = backup_names;
    names_by_id_ = backup_by_id;
    tip_ = backup_tip;
    next_id_ = backup_next;
    touched_ = backup_touched;
    return ToolResult{false, std::move(error), {}, std::nullopt};
  };
  const auto finish = [&](FeatureId id, std::string name) {
    touched_ = true;
    return ToolResult{true, {}, std::move(name), id};
  };

  return std::visit(
      [&](const auto& value) -> ToolResult {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, BooleanTool>) {
          const auto a = find(value.body_a);
          const auto b = find(value.body_b);
          if (!a || !b || *a == *b) return fail("boolean needs two bodies");
          const auto id = allocate();
          if (!id) return fail("feature id exhausted");
          const auto name = auto_name("Bool");
          part_.features.push_back(
              {*id, PartBoolean{*a, *b, value.cut ? BooleanOperation::kCut
                                                  : BooleanOperation::kUnion}});
          if (!valid_part_definition(part_)) return fail("invalid boolean order");
          names_[name] = *id;
          names_by_id_[*id] = name;
          tip_ = *id;
          return finish(*id, name);
        } else if constexpr (std::is_same_v<T, TextTool>) {
          if (value.text.empty() || !(value.height > 0) ||
              !(value.depth > 0) || tip_ == 0)
            return fail("invalid text parameters");
          FeatureId target = tip_;
          if (!value.body.empty()) {
            const auto found = names_.find(value.body);
            if (found == names_.end()) return fail("unknown text body");
            target = found->second;
          }
          const auto sketch_id = allocate();
          if (!sketch_id) return fail("feature id exhausted");
          const auto cut_id = allocate();
          if (!cut_id) return fail("feature id exhausted");
          names_["T" + std::to_string(*sketch_id)] = *sketch_id;
          names_by_id_[*sketch_id] = "T" + std::to_string(*sketch_id);
          names_["Text" + std::to_string(*cut_id)] = *cut_id;
          names_by_id_[*cut_id] = "Text" + std::to_string(*cut_id);
          part_.features.push_back(
              {*sketch_id, PartSketchText{target, value.text, value.height,
                                          value.face}});
          if (!valid_part_definition(part_))
            return fail("invalid text body or face");
          if (value.raised)
            part_.features.push_back(
                {*cut_id, PartEmboss{*sketch_id, target, Length(value.depth)}});
          else
            part_.features.push_back(
                {*cut_id, PartBoundedCut{*sketch_id, target, Length(value.depth)}});
          if (!valid_part_definition(part_))
            return fail("invalid text feature");
          tip_ = *cut_id;
          return finish(*cut_id, "Text" + std::to_string(*cut_id));
        } else if constexpr (std::is_same_v<T, SketchImportTool>) {
          auto* sketch = sketch_named(value.sketch);
          const auto id = find(value.sketch);
          if (!sketch || !id) return fail("unknown sketch");
          std::ifstream file(value.path, std::ios::binary);
          if (!file) return fail("cannot open contour file");
          std::string text((std::istreambuf_iterator<char>(file)),
                           std::istreambuf_iterator<char>());
          const auto format = value.format.empty()
                                  ? (value.path.size() > 4 &&
                                             value.path.substr(value.path.size() - 4) == ".svg"
                                         ? "svg"
                                         : "dxf")
                                  : value.format;
          const auto imported = format == "svg" ? import_svg(text)
                                                : import_dxf(text);
          if (const auto* message = std::get_if<std::string>(&imported))
            return fail(*message);
          if (!append_sketch(sketch->sketch, std::get<Sketch>(imported)))
            return fail("cannot append contour");
          touched_ = true;
          return ToolResult{true, {}, value.sketch, *id};
        } else if constexpr (std::is_same_v<T, SetClearanceTool>) {
          if (!std::isfinite(value.millimetres) || value.millimetres < 0 ||
              value.millimetres > 100)
            return fail("clearance must be between 0 and 100 mm");
          part_.clearance = value.millimetres;
          touched_ = true;
          return ToolResult{true, {}, "clearance", 0};
        } else if constexpr (std::is_same_v<T, SketchPatternTool>) {
          if (value.count_x < 1 || value.count_y < 1)
            return fail("pattern counts must be positive");
          auto* sketch = sketch_named(value.sketch);
          const auto id = find(value.sketch);
          if (!sketch || !id) return fail("unknown sketch");
          std::vector<EntityId> seeds;
          for (const auto& [entity_id, entity] : sketch->sketch.entities()) {
            (void)entity;
            seeds.push_back(entity_id);
          }
          if (seeds.empty()) return fail("empty sketch");
          const auto feature = allocate();
          if (!feature) return fail("feature id exhausted");
          const auto name = auto_name("SP");
          part_.features.push_back(
              {*feature, PartSketchPattern{*id, seeds, false, value.count_x,
                                           value.count_y, value.step_x,
                                           value.step_y, 0, {0, 0}}});
          if (!valid_part_definition(part_))
            return fail("invalid sketch pattern");
          names_[name] = *feature;
          names_by_id_[*feature] = name;
          return finish(*feature, name);
        } else if constexpr (std::is_same_v<T, SketchFillTool>) {
          auto* sketch = sketch_named(value.sketch);
          const auto id = find(value.sketch);
          if (!sketch || !id) return fail("unknown sketch");
          if (!sketch->support.is_body() && !sketch->support.is_fixed())
            return fail("sketch_fill needs a body-face or fixed-plane sketch");
          const sketchcad::DiamondFillParams params{
              value.step_x, value.step_y, value.width, value.height,
              value.margin};
          const auto filled =
              sketchcad::diamond_fill(sketch->sketch, {}, params);
          if (!filled) return fail("cannot fill the closed area with diamonds");
          const auto feature = allocate();
          if (!feature) return fail("feature id exhausted");
          const auto name = auto_name("Fill");
          const auto support = sketch->support;
          part_.features.push_back(
              {*feature, PartSketch{std::move(*filled), support}});
          if (!valid_part_definition(part_))
            return fail("invalid diamond fill sketch");
          names_[name] = *feature;
          names_by_id_[*feature] = name;
          return finish(*feature, name);
        } else if constexpr (std::is_same_v<T, HoneycombTool>) {
          auto* sketch = sketch_named(value.sketch);
          const auto id = find(value.sketch);
          if (!sketch || !id) return fail("unknown sketch");
          if (!sketch->support.is_body() && !sketch->support.is_fixed())
            return fail("sketch_honeycomb needs a body-face or fixed-plane sketch");
          const sketchcad::HoneycombFillParams params{
              value.cell, value.wall, value.margin, value.flat_top};
          const auto filled =
              sketchcad::honeycomb_fill(sketch->sketch, {}, params);
          if (!filled) return fail("cannot fill the closed area with honeycomb");
          const auto feature = allocate();
          if (!feature) return fail("feature id exhausted");
          const auto name = auto_name("Honeycomb");
          const auto support = sketch->support;
          part_.features.push_back(
              {*feature, PartSketch{std::move(*filled), support}});
          if (!valid_part_definition(part_))
            return fail("invalid honeycomb fill sketch");
          names_[name] = *feature;
          names_by_id_[*feature] = name;
          return finish(*feature, name);
        } else if constexpr (std::is_same_v<T, SketchMirrorTool>) {
          auto* sketch = sketch_named(value.sketch);
          const auto id = find(value.sketch);
          if (!sketch || !id) return fail("unknown sketch");
          if (value.axis != "x" && value.axis != "y")
            return fail("axis must be x or y");
          std::vector<EntityId> seeds;
          for (const auto& [entity_id, entity] : sketch->sketch.entities()) {
            (void)entity;
            seeds.push_back(entity_id);
          }
          if (seeds.empty()) return fail("empty sketch");
          const auto feature = allocate();
          if (!feature) return fail("feature id exhausted");
          const auto name = auto_name("SM");
          part_.features.push_back(
              {*feature, PartSketchMirror{*id, seeds, value.axis == "x"}});
          if (!valid_part_definition(part_))
            return fail("invalid sketch mirror");
          names_[name] = *feature;
          names_by_id_[*feature] = name;
          return finish(*feature, name);
        } else if constexpr (std::is_same_v<T, HelixTool>) {
          const bool has_body = std::any_of(
              part_.features.begin(), part_.features.end(),
              [](const PartFeature& feature) {
                return !std::holds_alternative<PartSketch>(feature.operation);
              });
          if (has_body)
            return fail("solid_helix must start before any body");
          const auto positive = [](double value) {
            return std::isfinite(value) && value > 0;
          };
          if (!positive(value.radius) || !positive(value.pitch) ||
              !positive(value.height) ||
              (value.profile.empty() &&
               (!positive(value.width) || !positive(value.thickness))))
            return fail("helix dimensions must be positive");
          FeatureId profile_id = 0;
          if (!value.profile.empty()) {
            const auto found = find(value.profile);
            if (!found) return fail("unknown helix profile sketch");
            profile_id = *found;
          }
          const auto id = allocate();
          if (!id) return fail("feature id exhausted");
          const auto name = auto_name("H");
          part_.features.push_back(
              {*id, PartHelixSweep{value.radius, value.pitch, value.height,
                                   value.width, value.thickness,
                                   value.right_handed, profile_id}});
          names_[name] = *id;
          names_by_id_[*id] = name;
          tip_ = *id;
          return finish(*id, name);
        } else if constexpr (std::is_same_v<T, ScriptImportTool>) {
          if (touched_)
            return fail("script_import must be the first tool call");
          if (value.all) {
            if (value.count < 1 || value.count > kMaxScriptBodies)
              return fail("script count must be between 1 and 64");
          } else if (value.solid < 0) {
            return fail("solid index must be non-negative");
          }
          const auto parsed = parse_script(value.script);
          if (const auto* error = std::get_if<ScriptFailure>(&parsed))
            return fail(error->message);
          const int solids = value.all ? value.count : 1;
          PartDefinition candidate;
          candidate.parameters = part_.parameters;
          names_.clear();
          names_by_id_.clear();
          FeatureId last_id = 0;
          std::string last_name;
          for (int index = 0; index < solids; ++index) {
            const auto id = allocate();
            if (!id) return fail("feature id exhausted");
            const auto name = auto_name("S");
            candidate.features.push_back(
                {*id, PartScriptBody{value.script,
                                     value.all ? index : value.solid}});
            names_[name] = *id;
            names_by_id_[*id] = name;
            last_id = *id;
            last_name = name;
          }
          if (!valid_part_definition(candidate))
            return fail("invalid script body");
          part_ = std::move(candidate);
          tip_ = last_id;
          return finish(last_id, last_name);
        } else if constexpr (std::is_same_v<T, ScriptReviseTool>) {
          if (part_.features.empty())
            return fail("script_revise needs an existing part");
          if (value.all) {
            if (value.count < 1 || value.count > kMaxScriptBodies)
              return fail("script count must be between 1 and 64");
          } else if (value.solid < 0) {
            return fail("solid index must be non-negative");
          }
          const auto parsed = parse_script(value.script);
          if (const auto* error = std::get_if<ScriptFailure>(&parsed))
            return fail(error->message);
          const int solids = value.all ? value.count : 1;
          PartDefinition candidate;
          candidate.parameters = part_.parameters;
          names_.clear();
          names_by_id_.clear();
          FeatureId last_id = 0;
          std::string last_name;
          for (int index = 0; index < solids; ++index) {
            const auto id = allocate();
            if (!id) return fail("feature id exhausted");
            const auto name = auto_name("S");
            candidate.features.push_back(
                {*id, PartScriptBody{value.script,
                                     value.all ? index : value.solid}});
            names_[name] = *id;
            names_by_id_[*id] = name;
            last_id = *id;
            last_name = name;
          }
          if (!valid_part_definition(candidate))
            return fail("invalid script body");
          part_ = std::move(candidate);
          tip_ = last_id;
          return finish(last_id, last_name);
        } else if constexpr (std::is_same_v<T, CreateSketchTool>) {
          if (!available(value.name)) return fail("duplicate or empty sketch name");
          SketchSupport support;
          if (value.support.kind == SketchSupportRef::Kind::kPlane) {
            support = SketchSupport::plane(value.support.datum);
          } else {
            if (!tip_) return fail("no body for a body-supported sketch");
            const auto body = names_.find(value.support.body);
            if (body == names_.end()) return fail("unknown body support");
            bool is_solid = false;
            for (const auto& feature : part_.features)
              is_solid = is_solid || (feature.id == body->second &&
                                      !std::holds_alternative<PartSketch>(
                                          feature.operation));
            if (!is_solid)
              return fail("body support name refers to a sketch");
            // Single-body chain: a named ancestor solid is the same support as
            // the current tip; the face is semantic on the current body.
            support = SketchSupport::body(tip_, value.support.face);
          }
          const auto id = allocate();
          if (!id) return fail("feature id exhausted");
          part_.features.push_back({*id, PartSketch{Sketch{}, support}});
          names_[value.name] = *id;
          names_by_id_[*id] = value.name;
          if (!valid_part_definition(part_))
            return fail("invalid sketch support or ordering");
          return finish(*id, value.name);
        } else if constexpr (std::is_same_v<T, AddRectangleTool>) {
          if (!valid_coordinate(value.x) || !valid_coordinate(value.y) ||
              !valid_length(value.width) || !valid_length(value.height))
            return fail("invalid rectangle dimensions");
          auto* sketch = sketch_named(value.sketch);
          if (!sketch) return fail("unknown sketch");
          Sketch updated = sketch->sketch;
          if (!updated.create_rectangle({value.x, value.y}, value.width,
                                        value.height))
            return fail("cannot create rectangle");
          sketch->sketch = std::move(updated);
          if (!valid_part_definition(part_)) return fail("invalid profile");
          return finish(names_.at(value.sketch), value.sketch);
        } else if constexpr (std::is_same_v<T, AddCircleTool>) {
          if (!valid_coordinate(value.x) || !valid_coordinate(value.y) ||
              !valid_length(value.radius))
            return fail("invalid circle dimensions");
          auto* sketch = sketch_named(value.sketch);
          if (!sketch) return fail("unknown sketch");
          Sketch updated = sketch->sketch;
          const auto center = updated.create_point({value.x, value.y});
          if (!center || !updated.create_circle(*center, value.radius))
            return fail("cannot create circle");
          sketch->sketch = std::move(updated);
          if (!valid_part_definition(part_)) return fail("invalid profile");
          return finish(names_.at(value.sketch), value.sketch);
        } else if constexpr (std::is_same_v<T, AddLineTool>) {
          if (!valid_coordinate(value.x1) || !valid_coordinate(value.y1) ||
              !valid_coordinate(value.x2) || !valid_coordinate(value.y2))
            return fail("invalid line coordinates");
          if (std::abs(value.x1 - value.x2) < 1e-9 &&
              std::abs(value.y1 - value.y2) < 1e-9)
            return fail("line endpoints must differ");
          auto* sketch = sketch_named(value.sketch);
          if (!sketch) return fail("unknown sketch");
          Sketch updated = sketch->sketch;
          const auto first = updated.create_point({value.x1, value.y1});
          const auto second = updated.create_point({value.x2, value.y2});
          if (!first || !second || !updated.create_line(*first, *second))
            return fail("cannot create line");
          sketch->sketch = std::move(updated);
          if (!valid_part_definition(part_)) return fail("invalid profile");
          return finish(names_.at(value.sketch), value.sketch);
        } else if constexpr (std::is_same_v<T, AddPolylineTool>) {
          if (value.points.size() < (value.closed ? 3u : 2u))
            return fail("polyline needs at least two points (three if closed)");
          std::vector<Position> points;
          points.reserve(value.points.size());
          for (const auto& point : value.points) {
            if (!valid_coordinate(point[0]) || !valid_coordinate(point[1]))
              return fail("invalid polyline point");
            points.push_back({point[0], point[1]});
          }
          auto* sketch = sketch_named(value.sketch);
          if (!sketch) return fail("unknown sketch");
          Sketch updated = sketch->sketch;
          if (!updated.create_polyline(points, value.closed))
            return fail("cannot create polyline");
          sketch->sketch = std::move(updated);
          if (!valid_part_definition(part_)) return fail("invalid profile");
          return finish(names_.at(value.sketch), value.sketch);
        } else if constexpr (std::is_same_v<T, AddSplineTool>) {
          if (value.points.size() < (value.closed ? 3u : 2u))
            return fail("spline needs at least two points (three if closed)");
          std::vector<Position> points;
          points.reserve(value.points.size());
          for (const auto& point : value.points) {
            if (!valid_coordinate(point[0]) || !valid_coordinate(point[1]))
              return fail("invalid spline point");
            points.push_back({point[0], point[1]});
          }
          auto* sketch = sketch_named(value.sketch);
          if (!sketch) return fail("unknown sketch");
          Sketch updated = sketch->sketch;
          if (!updated.create_spline(points, value.closed))
            return fail("cannot create spline");
          sketch->sketch = std::move(updated);
          if (!valid_part_definition(part_)) return fail("invalid profile");
          return finish(names_.at(value.sketch), value.sketch);
        } else if constexpr (std::is_same_v<T, TraceImageTool>) {
          if (!valid_length(value.width))
            return fail("trace width must be a positive length");
          if (!trace_provider_)
            return fail("reference image tracing is not available");
          const auto contours = trace_provider_(value.width);
          if (!contours || contours->outer.size() < 3)
            return fail("cannot trace the reference image");
          auto* sketch = sketch_named(value.sketch);
          if (!sketch) return fail("unknown sketch");
          Sketch updated = sketch->sketch;
          if (!updated.create_spline(contours->outer, true))
            return fail("cannot create the traced outline");
          for (const auto& hole : contours->holes) {
            if (hole.size() < 3) continue;
            if (!updated.create_spline(hole, true))
              return fail("cannot create a traced hole");
          }
          sketch->sketch = std::move(updated);
          if (!valid_part_definition(part_)) return fail("invalid profile");
          return finish(names_.at(value.sketch), value.sketch);
        } else if constexpr (std::is_same_v<T, AddArcTool>) {
          if (!valid_coordinate(value.x) || !valid_coordinate(value.y) ||
              !valid_length(value.radius) ||
              !std::isfinite(value.start_degrees) ||
              !std::isfinite(value.sweep_degrees) ||
              value.sweep_degrees == 0)
            return fail("invalid arc parameters");
          auto* sketch = sketch_named(value.sketch);
          if (!sketch) return fail("unknown sketch");
          Sketch updated = sketch->sketch;
          const auto center = updated.create_point({value.x, value.y});
          constexpr double kDegrees = std::numbers::pi_v<double> / 180.0;
          if (!center ||
              !updated.create_arc(*center, value.radius,
                                  value.start_degrees * kDegrees,
                                  value.sweep_degrees * kDegrees))
            return fail("cannot create arc");
          sketch->sketch = std::move(updated);
          if (!valid_part_definition(part_)) return fail("invalid profile");
          return finish(names_.at(value.sketch), value.sketch);
        } else if constexpr (std::is_same_v<T, ExtrudeTool>) {
          const auto evaluated = evaluate_parameters(part_.parameters);
          if (const auto* failure = std::get_if<ParameterFailure>(&evaluated))
            return fail(parameter_error_text(*failure));
          const auto resolved =
              value.height.resolve(std::get<ParameterValues>(evaluated));
          if (const auto* failure = std::get_if<ParameterFailure>(&resolved))
            return fail(parameter_error_text(*failure));
          if (!valid_length(std::get<double>(resolved)))
            return fail("height must be a positive length");
          if (!sketch_named(value.sketch)) return fail("unknown sketch");
          const auto id = allocate();
          if (!id) return fail("feature id exhausted");
          const auto name =
              value.name.empty() ? auto_name("B") : value.name;
          if (!available(name)) return fail("duplicate feature name");
          part_.features.push_back(
              {*id, PartExtrusion{names_.at(value.sketch), value.height,
                                  value.inward}});
          names_[name] = *id;
          names_by_id_[*id] = name;
          tip_ = *id;
          if (!valid_part_definition(part_))
            return fail("invalid extrusion order");
          return finish(*id, name);
        } else if constexpr (std::is_same_v<T, CutThroughTool>) {
          if (!tip_) return fail("no body for cut");
          if (!profile_named(value.sketch)) return fail("unknown sketch");
          const auto id = allocate();
          if (!id) return fail("feature id exhausted");
          const auto name =
              value.name.empty() ? auto_name("C") : value.name;
          if (!available(name)) return fail("duplicate feature name");
          part_.features.push_back(
              {*id, PartThroughCut{names_.at(value.sketch), tip_}});
          names_[name] = *id;
          names_by_id_[*id] = name;
          tip_ = *id;
          if (!valid_part_definition(part_))
            return fail("invalid cut order");
          return finish(*id, name);
        } else if constexpr (std::is_same_v<T, CutDepthTool>) {
          if (!tip_) return fail("no body for cut");
          const auto evaluated = evaluate_parameters(part_.parameters);
          if (const auto* failure = std::get_if<ParameterFailure>(&evaluated))
            return fail(parameter_error_text(*failure));
          const auto resolved =
              value.depth.resolve(std::get<ParameterValues>(evaluated));
          if (const auto* failure = std::get_if<ParameterFailure>(&resolved))
            return fail(parameter_error_text(*failure));
          if (!valid_length(std::get<double>(resolved)))
            return fail("depth must be a positive length");
          if (!profile_named(value.sketch)) return fail("unknown sketch");
          const auto id = allocate();
          if (!id) return fail("feature id exhausted");
          const auto name =
              value.name.empty() ? auto_name("C") : value.name;
          if (!available(name)) return fail("duplicate feature name");
          part_.features.push_back(
              {*id, PartBoundedCut{names_.at(value.sketch), tip_, value.depth}});
          names_[name] = *id;
          names_by_id_[*id] = name;
          tip_ = *id;
          if (!valid_part_definition(part_))
            return fail("invalid bounded cut order");
          return finish(*id, name);
        } else if constexpr (std::is_same_v<T, SetParameterTool>) {
          PartDefinition candidate = part_;
          const auto found = std::find_if(
              candidate.parameters.begin(), candidate.parameters.end(),
              [&](const PartParameter& parameter) {
                return parameter.name == value.name;
              });
          if (found == candidate.parameters.end())
            candidate.parameters.push_back({value.name, value.expression});
          else
            found->expression = value.expression;
          const auto evaluated = evaluate_parameters(candidate.parameters);
          if (const auto* failure = std::get_if<ParameterFailure>(&evaluated))
            return fail(parameter_error_text(*failure));
          if (!candidate.features.empty() && !valid_part_definition(candidate))
            return fail("parameter makes the part invalid");
          part_ = std::move(candidate);
          touched_ = true;
          return ToolResult{true, {}, "parameter " + value.name, std::nullopt};
        } else if constexpr (std::is_same_v<T, AddBoxTool>) {
          if (!tip_ && value.cut) return fail("cut needs a body");
          for (const double value : value.center)
            if (!valid_coordinate(value)) return fail("invalid center");
          for (const double value : value.half_extents)
            if (!valid_length(value)) return fail("invalid box half extents");
          if (!valid_rotation(value.rotation))
            return fail("invalid box rotation");
          const auto id = allocate();
          if (!id) return fail("feature id exhausted");
          const auto name = auto_name("P");
          part_.features.push_back(
              {*id, PartBoxPrimitive{tip_, value.center, value.half_extents,
                                     value.cut, value.rotation}});
          names_[name] = *id;
          names_by_id_[*id] = name;
          tip_ = *id;
          if (!valid_part_definition(part_))
            return fail("invalid box primitive");
          return finish(*id, name);
        } else if constexpr (std::is_same_v<T, AddEllipsoidTool>) {
          if (!tip_ && value.cut) return fail("cut needs a body");
          for (const double value : value.center)
            if (!valid_coordinate(value)) return fail("invalid center");
          for (const double value : value.radii)
            if (!valid_length(value)) return fail("invalid ellipsoid radii");
          if (!valid_rotation(value.rotation))
            return fail("invalid ellipsoid rotation");
          const auto id = allocate();
          if (!id) return fail("feature id exhausted");
          const auto name = auto_name("P");
          part_.features.push_back(
              {*id, PartEllipsoidPrimitive{tip_, value.center, value.radii,
                                           value.cut, value.rotation}});
          names_[name] = *id;
          names_by_id_[*id] = name;
          tip_ = *id;
          if (!valid_part_definition(part_))
            return fail("invalid ellipsoid primitive");
          return finish(*id, name);
        } else if constexpr (std::is_same_v<T, AddCylinderTool>) {
          if (!tip_ && value.cut) return fail("cut needs a body");
          for (const double value : value.center)
            if (!valid_coordinate(value)) return fail("invalid center");
          if (!valid_length(value.radius) || !valid_length(value.height))
            return fail("invalid cylinder dimensions");
          if (!valid_rotation(value.rotation))
            return fail("invalid cylinder rotation");
          const auto id = allocate();
          if (!id) return fail("feature id exhausted");
          const auto name = auto_name("P");
          part_.features.push_back(
              {*id, PartCylinderPrimitive{tip_, value.center, value.radius,
                                          value.height, value.axis, value.cut,
                                          value.rotation}});
          names_[name] = *id;
          names_by_id_[*id] = name;
          tip_ = *id;
          if (!valid_part_definition(part_))
            return fail("invalid cylinder primitive");
          return finish(*id, name);
        } else if constexpr (std::is_same_v<T, AddTorusTool>) {
          if (!tip_ && value.cut) return fail("cut needs a body");
          for (const double value : value.center)
            if (!valid_coordinate(value)) return fail("invalid center");
          if (!valid_length(value.major_radius) ||
              !valid_length(value.minor_radius) ||
              value.minor_radius >= value.major_radius)
            return fail("invalid torus radii");
          if (!valid_rotation(value.rotation))
            return fail("invalid torus rotation");
          const auto id = allocate();
          if (!id) return fail("feature id exhausted");
          const auto name = auto_name("P");
          part_.features.push_back(
              {*id, PartTorusPrimitive{tip_, value.center, value.major_radius,
                                       value.minor_radius, value.axis,
                                       value.cut, value.rotation}});
          names_[name] = *id;
          names_by_id_[*id] = name;
          tip_ = *id;
          if (!valid_part_definition(part_))
            return fail("invalid torus primitive");
          return finish(*id, name);
        } else if constexpr (std::is_same_v<T, AddWoolTool>) {
          if (!tip_) return fail("no body for wool");
          for (const double value : value.center)
            if (!valid_coordinate(value)) return fail("invalid wool center");
          for (const double value : value.radii)
            if (!valid_length(value)) return fail("invalid wool radii");
          if (!valid_length(value.bump_radius))
            return fail("invalid wool bump radius");
          if (value.rings < 2 || value.rings > 32 || value.segments < 4 ||
              value.segments > 64 || value.rings * value.segments > 256)
            return fail("invalid wool density");
          if (!valid_rotation(value.rotation))
            return fail("invalid wool rotation");
          const auto id = allocate();
          if (!id) return fail("feature id exhausted");
          const auto name = auto_name("W");
          part_.features.push_back(
              {*id, PartWoolPrimitive{tip_, value.center, value.radii,
                                      value.bump_radius, value.rings,
                                      value.segments, value.rotation}});
          names_[name] = *id;
          names_by_id_[*id] = name;
          tip_ = *id;
          if (!valid_part_definition(part_))
            return fail("invalid wool primitive");
          return finish(*id, name);
        } else if constexpr (std::is_same_v<T, MirrorTool>) {
          if (!tip_) return fail("no body to mirror");
          const auto id = allocate();
          if (!id) return fail("feature id exhausted");
          const auto name = auto_name("M");
          part_.features.push_back({*id, PartMirror{tip_, value.axis}});
          names_[name] = *id;
          names_by_id_[*id] = name;
          tip_ = *id;
          if (!valid_part_definition(part_))
            return fail("the previous step cannot be mirrored");
          return finish(*id, name);
        } else if constexpr (std::is_same_v<T, PatternTool>) {
          if (!tip_) return fail("no body to pattern");
          if (value.count_x < 1 || value.count_y < 1 || value.count_x > 32 ||
              value.count_y > 32 || value.count_x * value.count_y < 2 ||
              value.count_x * value.count_y > 64)
            return fail("invalid pattern counts");
          if (!finite_number(value.step_x) || !finite_number(value.step_y) ||
              std::abs(value.step_x) > 1000 || std::abs(value.step_y) > 1000)
            return fail("invalid pattern steps");
          if ((value.count_x > 1 && value.step_x == 0) ||
              (value.count_y > 1 && value.step_y == 0))
            return fail("pattern steps must be non-zero");
          const auto id = allocate();
          if (!id) return fail("feature id exhausted");
          const auto name = auto_name("M");
          part_.features.push_back(
              {*id, PartPattern{tip_, value.count_x, value.count_y,
                                value.step_x, value.step_y}});
          names_[name] = *id;
          names_by_id_[*id] = name;
          tip_ = *id;
          if (!valid_part_definition(part_))
            return fail("the previous step cannot be patterned");
          return finish(*id, name);
        } else if constexpr (std::is_same_v<T, FilletAllTool>) {
          if (!tip_) return fail("no body for fillet");
          if (!valid_length(value.radius)) return fail("invalid fillet radius");
          const auto id = allocate();
          if (!id) return fail("feature id exhausted");
          const auto name =
              value.name.empty() ? auto_name("F") : value.name;
          if (!available(name)) return fail("duplicate feature name");
          part_.features.push_back({*id, PartFilletAllEdges{tip_, value.radius}});
          names_[name] = *id;
          names_by_id_[*id] = name;
          tip_ = *id;
          if (!valid_part_definition(part_))
            return fail("invalid fillet order");
          return finish(*id, name);
        } else {
          if (!tip_) return fail("no body for fillet");
          if (!valid_length(value.radius)) return fail("invalid fillet radius");
          if (value.edges.empty()) return fail("empty edge selection");
          for (const auto& edge : value.edges)
            for (const double number : edge)
              if (!finite_number(number) || number < 0 || number > 1)
                return fail("invalid edge reference");
          const auto id = allocate();
          if (!id) return fail("feature id exhausted");
          const auto name =
              value.name.empty() ? auto_name("F") : value.name;
          if (!available(name)) return fail("duplicate feature name");
          part_.features.push_back(
              {*id, PartFilletEdges{tip_, value.radius, value.edges}});
          names_[name] = *id;
          names_by_id_[*id] = name;
          tip_ = *id;
          if (!valid_part_definition(part_))
            return fail("invalid selected-edge fillet order");
          return finish(*id, name);
        }
      },
      tool);
}

ModelObservation ModelSession::observe(
    std::optional<GeometryObservation> geometry) const {
  return observe_model(part_, names_by_id_, std::move(geometry));
}

bool ModelSession::commit(Document& document, std::string label) const {
  if (part_.features.empty()) return false;
  return document.set_part(part_, std::move(label));
}

namespace {

const char* constraint_kind_name(ConstraintKind kind) {
  switch (kind) {
    case ConstraintKind::kCoincident: return "coincident";
    case ConstraintKind::kHorizontal: return "horizontal";
    case ConstraintKind::kVertical: return "vertical";
    case ConstraintKind::kParallel: return "parallel";
    case ConstraintKind::kPerpendicular: return "perpendicular";
    case ConstraintKind::kTangent: return "tangent";
    case ConstraintKind::kTangentStart: return "tangent_start";
    case ConstraintKind::kTangentEnd: return "tangent_end";
    case ConstraintKind::kEqual: return "equal";
    case ConstraintKind::kFix: return "fix";
    case ConstraintKind::kOnCurve: return "on_curve";
    case ConstraintKind::kLength: return "length";
    case ConstraintKind::kDistance: return "distance";
    case ConstraintKind::kAngle: return "angle";
    case ConstraintKind::kRadius: return "radius";
  }
  return "unknown";
}

std::string describe_sketch(const Sketch& sketch) {
  std::ostringstream out;
  out << std::fixed << std::setprecision(4);
  out << "entities:";
  for (const auto& [id, entity] : sketch.entities()) {
    if (const auto* point = std::get_if<SketchPoint>(&entity))
      out << " P" << id << "=(" << point->position.x << ","
          << point->position.y << ")";
    else if (const auto* line = std::get_if<SketchLine>(&entity))
      out << " L" << id << "=P" << line->start << "-P" << line->end;
    else if (const auto* circle = std::get_if<SketchCircle>(&entity))
      out << " C" << id << "=P" << circle->center << " r=" << circle->radius;
    else if (const auto* arc = std::get_if<SketchArc>(&entity))
      out << " A" << id << "=P" << arc->center << " r=" << arc->radius
          << " start=" << arc->start_angle << " sweep=" << arc->sweep_angle;
    else if (const auto* spline = std::get_if<SketchSpline>(&entity)) {
      out << " S" << id << "=[";
      for (std::size_t index = 0; index < spline->points.size(); ++index) {
        if (index) out << ",";
        out << "P" << spline->points[index];
      }
      out << "] closed=" << (spline->closed ? "true" : "false");
    }
  }
  out << "\nconstraints:";
  for (const auto& [id, constraint] : sketch.constraints())
    out << " " << constraint_kind_name(constraint.kind) << "#" << id
        << "(" << constraint.first << "," << constraint.second
        << ") value=" << constraint.value;
  return out.str();
}

}  // namespace

std::vector<DimensionObservation> collect_dimensions(
    const PartDefinition& definition,
    const std::map<FeatureId, std::string>& names,
    std::optional<std::array<double, 6>> bounds) {
  std::vector<DimensionObservation> dimensions;
  const auto add = [&](std::string kind, std::string label, double value,
                       std::string unit, std::string feature,
                       std::string detail = {}) {
    dimensions.push_back({std::move(kind), std::move(label), value,
                          std::move(unit), std::move(feature),
                          std::move(detail)});
  };
  const auto name_of = [&](FeatureId id) {
    const auto found = names.find(id);
    return found == names.end() ? "F" + std::to_string(id) : found->second;
  };
  const auto compact_number = [](double value) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(3) << value;
    std::string text = out.str();
    while (!text.empty() && text.back() == '0') text.pop_back();
    if (!text.empty() && text.back() == '.') text.pop_back();
    return text;
  };
  if (bounds) {
    add("overall_x", "X", (*bounds)[3] - (*bounds)[0], "mm", "part");
    add("overall_y", "Y", (*bounds)[4] - (*bounds)[1], "mm", "part");
    add("overall_z", "Z", (*bounds)[5] - (*bounds)[2], "mm", "part");
  }
  const auto evaluated = evaluate_parameters(definition.parameters);
  const auto resolved_length = [&](const Length& value) {
    if (const auto* values = std::get_if<ParameterValues>(&evaluated)) {
      const auto resolved = value.resolve(*values);
      if (const auto* number = std::get_if<double>(&resolved)) return *number;
    }
    return value.millimetres();
  };
  for (const auto& feature : definition.features) {
    const auto feature_name = name_of(feature.id);
    if (const auto* sketch = std::get_if<PartSketch>(&feature.operation)) {
      std::map<double, int> circles;
      std::map<double, int> arcs;
      for (const auto& [entity_id, entity] : sketch->sketch.entities()) {
        (void)entity_id;
        if (const auto* circle = std::get_if<SketchCircle>(&entity))
          ++circles[2.0 * circle->radius];
        else if (const auto* arc = std::get_if<SketchArc>(&entity))
          ++arcs[arc->radius];
      }
      for (const auto& [diameter, count] : circles) {
        add("circle", "diameter", diameter, "mm", feature_name,
            count > 1 ? "count=" + std::to_string(count) : "");
      }
      for (const auto& [radius, count] : arcs) {
        add("arc", "radius", radius, "mm", feature_name,
            count > 1 ? "count=" + std::to_string(count) : "");
      }
      for (const auto& group : detect_diamond_groups(sketch->sketch)) {
        std::string detail =
            "count=" + std::to_string(group.centers.size());
        if (group.pitch_x > 0)
          detail += "; pitch_x=" + compact_number(group.pitch_x);
        if (group.pitch_y > 0)
          detail += "; pitch_y=" + compact_number(group.pitch_y);
        add("diamond", "width", group.width, "mm", feature_name, detail);
        add("diamond", "height", group.height, "mm", feature_name, detail);
      }
      for (const auto& [constraint_id, constraint] :
           sketch->sketch.constraints()) {
        if (!is_dimension(constraint.kind)) continue;
        const bool angle = constraint.kind == ConstraintKind::kAngle;
        const double value = angle
                                 ? constraint.value * 180.0 /
                                       std::numbers::pi_v<double>
                                 : constraint.value;
        add("sketch", constraint_kind_name(constraint.kind), value,
            angle ? "deg" : "mm", feature_name,
            "constraint#" + std::to_string(constraint_id));
      }
    } else if (const auto* text =
                   std::get_if<PartSketchText>(&feature.operation)) {
      add("text", "height", text->height, "mm", feature_name);
    } else if (const auto* extrusion =
                   std::get_if<PartExtrusion>(&feature.operation)) {
      add("extrusion", "height", resolved_length(extrusion->height), "mm",
          feature_name, extrusion->reversed ? "direction=inward" : "");
    } else if (const auto* cut =
                   std::get_if<PartBoundedCut>(&feature.operation)) {
      add("cut_depth", "depth", resolved_length(cut->depth), "mm",
          feature_name);
    } else if (const auto* emboss =
                   std::get_if<PartEmboss>(&feature.operation)) {
      add("emboss", "height", resolved_length(emboss->height), "mm",
          feature_name);
    } else if (const auto* fillet =
                   std::get_if<PartFilletAllEdges>(&feature.operation)) {
      add("fillet", "radius", fillet->radius, "mm", feature_name);
    } else if (const auto* fillet =
                   std::get_if<PartFilletEdges>(&feature.operation)) {
      add("fillet", "radius", fillet->radius, "mm", feature_name,
          "edges=" + std::to_string(fillet->edges.size()));
    } else if (const auto* chamfer =
                   std::get_if<PartChamferAllEdges>(&feature.operation)) {
      add("chamfer", "distance", chamfer->distance, "mm", feature_name);
    } else if (const auto* chamfer =
                   std::get_if<PartChamferEdges>(&feature.operation)) {
      add("chamfer", "distance", chamfer->distance, "mm", feature_name,
          "edges=" + std::to_string(chamfer->edges.size()));
    } else if (const auto* shell = std::get_if<PartShell>(&feature.operation)) {
      add("shell", "thickness", shell->thickness, "mm", feature_name,
          "opening=" + std::to_string(static_cast<int>(shell->opening)));
    } else if (const auto* box =
                   std::get_if<PartBoxPrimitive>(&feature.operation)) {
      add("box", "width", 2.0 * box->half_extents[0], "mm", feature_name);
      add("box", "depth", 2.0 * box->half_extents[1], "mm", feature_name);
      add("box", "height", 2.0 * box->half_extents[2], "mm", feature_name);
    } else if (const auto* ellipsoid =
                   std::get_if<PartEllipsoidPrimitive>(&feature.operation)) {
      add("ellipsoid", "rx", ellipsoid->radii[0], "mm", feature_name);
      add("ellipsoid", "ry", ellipsoid->radii[1], "mm", feature_name);
      add("ellipsoid", "rz", ellipsoid->radii[2], "mm", feature_name);
    } else if (const auto* cylinder =
                   std::get_if<PartCylinderPrimitive>(&feature.operation)) {
      add("cylinder", "diameter", 2.0 * cylinder->radius, "mm", feature_name);
      add("cylinder", "height", cylinder->height, "mm", feature_name);
    } else if (const auto* torus =
                   std::get_if<PartTorusPrimitive>(&feature.operation)) {
      add("torus", "major_diameter", 2.0 * torus->major_radius, "mm",
          feature_name);
      add("torus", "minor_diameter", 2.0 * torus->minor_radius, "mm",
          feature_name);
    } else if (const auto* wool =
                   std::get_if<PartWoolPrimitive>(&feature.operation)) {
      add("wool", "rx", wool->radii[0], "mm", feature_name);
      add("wool", "ry", wool->radii[1], "mm", feature_name);
      add("wool", "rz", wool->radii[2], "mm", feature_name);
      add("wool", "bump_radius", wool->bump_radius, "mm", feature_name);
    } else if (const auto* helix =
                   std::get_if<PartHelixSweep>(&feature.operation)) {
      add("helix", "radius", helix->radius, "mm", feature_name);
      add("helix", "pitch", helix->pitch, "mm", feature_name);
      add("helix", "height", helix->height, "mm", feature_name);
      add("helix", "width", helix->width, "mm", feature_name);
      add("helix", "thickness", helix->thickness, "mm", feature_name);
    }
  }
  return dimensions;
}

ModelObservation observe_model(
    const PartDefinition& definition,
    const std::map<FeatureId, std::string>& names,
    std::optional<GeometryObservation> geometry) {
  ModelObservation result;
  result.structurally_valid = valid_part_definition(definition);
  for (const auto& parameter : definition.parameters)
    result.parameters[parameter.name] = parameter.expression;
  result.geometry = std::move(geometry);
  result.dimensions = collect_dimensions(
      definition, names,
      result.geometry ? std::optional<std::array<double, 6>>(
                            result.geometry->bounds)
                      : std::nullopt);
  const auto parameter_values = evaluate_parameters(definition.parameters);
  const auto resolved_length = [&](const Length& value) {
    if (const auto* values = std::get_if<ParameterValues>(&parameter_values)) {
      const auto resolved = value.resolve(*values);
      if (const auto* number = std::get_if<double>(&resolved)) return *number;
    }
    return value.millimetres();
  };
  for (const auto& feature : definition.features) {
    FeatureObservation row;
    row.id = feature.id;
    const auto named = names.find(feature.id);
    if (named != names.end()) row.name = named->second;
    if (const auto* sketch = std::get_if<PartSketch>(&feature.operation)) {
      row.kind = "sketch";
      row.support = sketch->support.is_plane()
                        ? plane_name(sketch->support.datum)
                        : "body:" + face_name(sketch->support.face);
      SketchObservation snapshot;
      snapshot.id = feature.id;
      snapshot.name = row.name;
      snapshot.entities = sketch->sketch.entities().size();
      snapshot.constraints = sketch->sketch.constraints().size();
      snapshot.dof = diagnose(sketch->sketch).dof.value_or(-1);
      snapshot.solved =
          check_constraints(sketch->sketch).status == SolveStatus::kSolved;
      const auto profiles = analyze_profiles(sketch->sketch);
      snapshot.profile_ready = profiles.ready_for_extrude();
      snapshot.profiles = profiles.faces.size();
      snapshot.data = describe_sketch(sketch->sketch);
      result.sketches.push_back(std::move(snapshot));
    } else if (const auto* extrusion =
                   std::get_if<PartExtrusion>(&feature.operation)) {
      row.kind = "extrusion";
      row.parameters["height"] = resolved_length(extrusion->height);
      result.tip = feature.id;
    } else if (const auto* cut =
                   std::get_if<PartThroughCut>(&feature.operation)) {
      row.kind = "cut_through";
      row.parameters["body"] = double(cut->body);
      result.tip = feature.id;
    } else if (const auto* cut =
                   std::get_if<PartBoundedCut>(&feature.operation)) {
      row.kind = "cut_depth";
      row.parameters["depth"] = resolved_length(cut->depth);
      result.tip = feature.id;
    } else if (const auto* fillet =
                   std::get_if<PartFilletAllEdges>(&feature.operation)) {
      row.kind = "fillet_all";
      row.parameters["radius"] = fillet->radius;
      result.tip = feature.id;
    } else if (const auto* fillet =
                   std::get_if<PartFilletEdges>(&feature.operation)) {
      row.kind = "fillet_edges";
      row.parameters["radius"] = fillet->radius;
      row.parameters["edges"] = double(fillet->edges.size());
      result.tip = feature.id;
    } else if (const auto* chamfer =
                   std::get_if<PartChamferAllEdges>(&feature.operation)) {
      row.kind = "chamfer_all";
      row.parameters["distance"] = chamfer->distance;
      result.tip = feature.id;
    } else if (const auto* chamfer =
                   std::get_if<PartChamferEdges>(&feature.operation)) {
      row.kind = "chamfer_edges";
      row.parameters["distance"] = chamfer->distance;
      row.parameters["edges"] = double(chamfer->edges.size());
      result.tip = feature.id;
    } else if (const auto* shell = std::get_if<PartShell>(&feature.operation)) {
      row.kind = "shell";
      row.parameters["thickness"] = shell->thickness;
      row.parameters["opening"] = double(static_cast<int>(shell->opening));
      result.tip = feature.id;
    } else if (const auto* script =
                   std::get_if<PartScriptBody>(&feature.operation)) {
      row.kind = "script";
      row.parameters["solid"] = script->solid;
      row.parameters["script_bytes"] =
          static_cast<double>(script->script.size());
      result.tip = feature.id;
    } else if (const auto* box =
                   std::get_if<PartBoxPrimitive>(&feature.operation)) {
      row.kind = "box";
      row.parameters["x"] = box->center[0];
      row.parameters["y"] = box->center[1];
      row.parameters["z"] = box->center[2];
      row.parameters["hx"] = box->half_extents[0];
      row.parameters["hy"] = box->half_extents[1];
      row.parameters["hz"] = box->half_extents[2];
      row.parameters["cut"] = box->cut ? 1 : 0;
      row.parameters["rot_x"] = box->rotation[0];
      row.parameters["rot_y"] = box->rotation[1];
      row.parameters["rot_z"] = box->rotation[2];
      result.tip = feature.id;
    } else if (const auto* ellipsoid =
                   std::get_if<PartEllipsoidPrimitive>(&feature.operation)) {
      row.kind = "ellipsoid";
      row.parameters["x"] = ellipsoid->center[0];
      row.parameters["y"] = ellipsoid->center[1];
      row.parameters["z"] = ellipsoid->center[2];
      row.parameters["rx"] = ellipsoid->radii[0];
      row.parameters["ry"] = ellipsoid->radii[1];
      row.parameters["rz"] = ellipsoid->radii[2];
      row.parameters["cut"] = ellipsoid->cut ? 1 : 0;
      row.parameters["rot_x"] = ellipsoid->rotation[0];
      row.parameters["rot_y"] = ellipsoid->rotation[1];
      row.parameters["rot_z"] = ellipsoid->rotation[2];
      result.tip = feature.id;
    } else if (const auto* cylinder =
                   std::get_if<PartCylinderPrimitive>(&feature.operation)) {
      row.kind = "cylinder";
      row.parameters["x"] = cylinder->center[0];
      row.parameters["y"] = cylinder->center[1];
      row.parameters["z"] = cylinder->center[2];
      row.parameters["radius"] = cylinder->radius;
      row.parameters["height"] = cylinder->height;
      row.parameters["axis"] = double(static_cast<int>(cylinder->axis));
      row.parameters["cut"] = cylinder->cut ? 1 : 0;
      row.parameters["rot_x"] = cylinder->rotation[0];
      row.parameters["rot_y"] = cylinder->rotation[1];
      row.parameters["rot_z"] = cylinder->rotation[2];
      result.tip = feature.id;
    } else if (const auto* torus =
                   std::get_if<PartTorusPrimitive>(&feature.operation)) {
      row.kind = "torus";
      row.parameters["x"] = torus->center[0];
      row.parameters["y"] = torus->center[1];
      row.parameters["z"] = torus->center[2];
      row.parameters["major_radius"] = torus->major_radius;
      row.parameters["minor_radius"] = torus->minor_radius;
      row.parameters["axis"] = double(static_cast<int>(torus->axis));
      row.parameters["cut"] = torus->cut ? 1 : 0;
      row.parameters["rot_x"] = torus->rotation[0];
      row.parameters["rot_y"] = torus->rotation[1];
      row.parameters["rot_z"] = torus->rotation[2];
      result.tip = feature.id;
    } else if (const auto* mirror = std::get_if<PartMirror>(&feature.operation)) {
      row.kind = "mirror";
      row.parameters["axis"] = double(static_cast<int>(mirror->axis));
      result.tip = feature.id;
    } else if (const auto* pattern =
                   std::get_if<PartPattern>(&feature.operation)) {
      row.kind = "pattern";
      row.parameters["count_x"] = pattern->count_x;
      row.parameters["count_y"] = pattern->count_y;
      row.parameters["step_x"] = pattern->step_x;
      row.parameters["step_y"] = pattern->step_y;
      result.tip = feature.id;
    } else if (const auto* mirror =
                   std::get_if<PartBodyMirror>(&feature.operation)) {
      row.kind = "body_mirror";
      row.parameters["axis"] = double(static_cast<int>(mirror->axis));
      result.tip = feature.id;
    } else if (const auto* pattern =
                   std::get_if<PartBodyPattern>(&feature.operation)) {
      row.kind = "body_pattern";
      row.parameters["count_x"] = pattern->count_x;
      row.parameters["count_y"] = pattern->count_y;
      row.parameters["step_x"] = pattern->step_x;
      row.parameters["step_y"] = pattern->step_y;
      result.tip = feature.id;
    } else if (const auto* wool =
                   std::get_if<PartWoolPrimitive>(&feature.operation)) {
      row.kind = "wool";
      row.parameters["x"] = wool->center[0];
      row.parameters["y"] = wool->center[1];
      row.parameters["z"] = wool->center[2];
      row.parameters["rx"] = wool->radii[0];
      row.parameters["ry"] = wool->radii[1];
      row.parameters["rz"] = wool->radii[2];
      row.parameters["bump_radius"] = wool->bump_radius;
      row.parameters["bumps"] = wool->rings * wool->segments;
      row.parameters["rot_x"] = wool->rotation[0];
      row.parameters["rot_y"] = wool->rotation[1];
      row.parameters["rot_z"] = wool->rotation[2];
      result.tip = feature.id;
    } else if (const auto* text =
                   std::get_if<PartSketchText>(&feature.operation)) {
      row.kind = "text";
      row.support = "body:" + face_name(text->face);
      row.parameters["body"] = double(text->body);
      row.parameters["height"] = text->height;
    } else if (const auto* mirror =
                   std::get_if<PartSketchMirror>(&feature.operation)) {
      row.kind = "sketch_mirror";
      row.parameters["source"] = double(mirror->source);
      row.parameters["mirror_x"] = mirror->mirror_x ? 1 : 0;
      row.parameters["seeds"] = double(mirror->seeds.size());
    } else if (const auto* pattern =
                   std::get_if<PartSketchPattern>(&feature.operation)) {
      row.kind = "sketch_pattern";
      row.parameters["source"] = double(pattern->source);
      row.parameters["seeds"] = double(pattern->seeds.size());
      row.parameters["circular"] = pattern->circular ? 1 : 0;
      row.parameters["count"] = pattern->count;
      row.parameters["count_y"] = pattern->count_y;
      row.parameters["step_x"] = pattern->step_x;
      row.parameters["step_y"] = pattern->step_y;
      row.parameters["step_degrees"] = pattern->step_degrees;
      row.parameters["center_x"] = pattern->center.x;
      row.parameters["center_y"] = pattern->center.y;
    } else if (const auto* boolean =
                   std::get_if<PartBoolean>(&feature.operation)) {
      row.kind = "boolean";
      row.parameters["body_a"] = double(boolean->body_a);
      row.parameters["body_b"] = double(boolean->body_b);
      row.parameters["cut"] =
          boolean->operation == BooleanOperation::kCut ? 1 : 0;
      result.tip = feature.id;
    } else if (const auto* emboss =
                   std::get_if<PartEmboss>(&feature.operation)) {
      row.kind = "emboss";
      row.parameters["body"] = double(emboss->body);
      row.parameters["height"] = resolved_length(emboss->height);
      result.tip = feature.id;
    } else if (const auto* helix =
                   std::get_if<PartHelixSweep>(&feature.operation)) {
      row.kind = "helix";
      row.parameters["radius"] = helix->radius;
      row.parameters["pitch"] = helix->pitch;
      row.parameters["height"] = helix->height;
      row.parameters["width"] = helix->width;
      row.parameters["thickness"] = helix->thickness;
      row.parameters["right_handed"] = helix->right_handed ? 1 : 0;
      row.parameters["profile"] = double(helix->profile);
      result.tip = feature.id;
    } else {
      return result;
    }
    result.features.push_back(std::move(row));
  }
  return result;
}

AcceptanceResult evaluate_acceptance(const ModelObservation& observation,
                                     const AcceptanceCriteria& criteria) {
  AcceptanceResult result;
  const auto require_geometry = [&](std::string_view name) {
    if (!observation.geometry) {
      result.failures.push_back("missing geometry for " + std::string(name));
      return false;
    }
    return true;
  };
  if (criteria.bounds && require_geometry("bounds")) {
    for (std::size_t i = 0; i < criteria.bounds->size(); ++i)
      if (std::abs((*criteria.bounds)[i] - observation.geometry->bounds[i]) >
          criteria.bounds_tolerance) {
        result.failures.push_back("bounds mismatch at index " +
                                  std::to_string(i));
        break;
      }
  }
  if (criteria.volume && require_geometry("volume")) {
    const double tolerance =
        std::max(criteria.volume_tolerance,
                 std::abs(*criteria.volume) * 1e-9);
    if (std::abs(observation.geometry->volume - *criteria.volume) > tolerance)
      result.failures.push_back("volume mismatch");
  }
  if (criteria.solids && require_geometry("solids") &&
      observation.geometry->solids != *criteria.solids)
    result.failures.push_back("solid count mismatch");
  if (!criteria.feature_counts.empty()) {
    std::map<std::string, int> counts;
    for (const auto& feature : observation.features) ++counts[feature.kind];
    for (const auto& [kind, expected] : criteria.feature_counts)
      if (counts[kind] != expected)
        result.failures.push_back("feature count mismatch: " + kind);
  }
  for (const auto& sketch : observation.sketches) {
    if (criteria.require_solved_sketches && !sketch.solved)
      result.failures.push_back("unsolved sketch: " + sketch.name);
    if (criteria.require_ready_profiles && !sketch.profile_ready)
      result.failures.push_back("open profile: " + sketch.name);
  }
  result.ok = result.failures.empty();
  return result;
}

}  // namespace sketchcad
