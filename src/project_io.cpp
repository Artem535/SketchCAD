#include "sketchcad/project_io.h"

#include <yyjson.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <memory>
#include <rfl.hpp>
#include <rfl/json.hpp>

#include "house_project_io.h"
#include "json_strict.h"
#include "part_project_io.h"
#include "sketchcad/part_feature.h"
#include "sketchcad/sketch_profile.h"
#include "sketchcad/solver.h"

namespace sketchcad {
// Named (not anonymous) so reflect-cpp wire types have external linkage on
// Clang/Android as well as GCC. The namespace name is unique per source file.
namespace project_io_detail {
// Persistence never repairs derived arc caches: bound contacts must already
// coincide with the stored arc endpoints within the geometric length tolerance.
bool valid_bound_arc_endpoints(const Sketch& sketch) {
  for (const auto& [id, c] : sketch.constraints()) {
    if (c.kind != ConstraintKind::kTangentStart &&
        c.kind != ConstraintKind::kTangentEnd)
      continue;
    // Called only after snapshot/reference validation.
    const auto line = std::get<SketchLine>(*sketch.entity(c.first));
    const auto arc = std::get<SketchArc>(*sketch.entity(c.second));
    const auto contact =
        std::get<SketchPoint>(
            *sketch.entity(c.side == 1 ? line.start : line.end))
            .position;
    const auto center =
        std::get<SketchPoint>(*sketch.entity(arc.center)).position;
    const double angle =
        arc.start_angle +
        (c.kind == ConstraintKind::kTangentEnd ? arc.sweep_angle : 0);
    const double error =
        std::hypot(contact.x - center.x - arc.radius * std::cos(angle),
                   contact.y - center.y - arc.radius * std::sin(angle));
    if (!std::isfinite(error) || error > kLengthTolerance) return false;
  }
  return true;
}
struct WirePoint {
  using Tag = rfl::Literal<"point">;
  std::string id;
  bool construction;
  double x;
  double y;
};
struct WireLine {
  using Tag = rfl::Literal<"line">;
  std::string id;
  bool construction;
  std::string start;
  std::string end;
};
struct WireCircle {
  using Tag = rfl::Literal<"circle">;
  std::string id;
  bool construction;
  std::string center;
  double radius;
};
struct WireArc {
  using Tag = rfl::Literal<"arc">;
  std::string id;
  bool construction;
  std::string center;
  double radius;
  double start_angle;
  double sweep_angle;
};

struct WireSpline {
  using Tag = rfl::Literal<"spline">;
  std::string id;
  bool construction;
  std::vector<std::string> points;
  bool closed;
};
using WireEntity = rfl::TaggedUnion<"kind", WirePoint, WireLine, WireCircle,
                                    WireArc, WireSpline>;
struct WirePosition {
  double x;
  double y;
};
struct WirePlacement {
  double offset;
  double along;
  double angle;
};
struct WireConstraint {
  std::string id;
  std::string kind;
  std::string first;
  std::string second;
  WirePosition target;
  bool internal;
  double value;
  int side;
  std::optional<WirePlacement> placement;
  bool reference;
};
struct WireProject {
  std::string format;
  unsigned version;
  std::string units;
  std::string revision;
  std::string next_id;
  std::vector<WireEntity> entities;
  std::vector<WireConstraint> constraints;
};
// V4 keeps the v1/v2 root and adds a required formula string to every
// constraint record (empty for non-dimensions and literal dimensions).
struct WireConstraintV4 {
  std::string id;
  std::string kind;
  std::string first;
  std::string second;
  WirePosition target;
  bool internal;
  double value;
  int side;
  std::optional<WirePlacement> placement;
  bool reference;
  std::string expression;
};
struct WireProjectV4 {
  std::string format;
  unsigned version;
  std::string units;
  std::string revision;
  std::string next_id;
  std::vector<WireEntity> entities;
  std::vector<WireConstraintV4> constraints;
};
// V3 adds one required extrusion object to the v1/v2 root. Its nested sketch
// payload keeps the same entity/constraint records (including v2 bindings).
struct WireExtrusion {
  std::string kind;
  double height;
};
struct WireProjectV3 {
  std::string format;
  unsigned version;
  std::string units;
  std::string revision;
  std::string next_id;
  std::vector<WireEntity> entities;
  std::vector<WireConstraint> constraints;
  WireExtrusion extrusion;
};
constexpr std::array<std::pair<ConstraintKind, std::string_view>, 15> kKinds = {
    {
        {ConstraintKind::kCoincident, "coincident"},
        {ConstraintKind::kHorizontal, "horizontal"},
        {ConstraintKind::kVertical, "vertical"},
        {ConstraintKind::kParallel, "parallel"},
        {ConstraintKind::kPerpendicular, "perpendicular"},
        {ConstraintKind::kTangent, "tangent"},
        {ConstraintKind::kTangentStart, "tangent_start"},
        {ConstraintKind::kTangentEnd, "tangent_end"},
        {ConstraintKind::kEqual, "equal"},
        {ConstraintKind::kFix, "fix"},
        {ConstraintKind::kOnCurve, "on_curve"},
        {ConstraintKind::kLength, "length"},
        {ConstraintKind::kDistance, "distance"},
        {ConstraintKind::kAngle, "angle"},
        {ConstraintKind::kRadius, "radius"},
    }};
using namespace json_strict;
bool entity_shape(yyjson_val* e) {
  using T = Type;
  const auto kind = text(yyjson_obj_get(e, "kind"));
  if (kind == "point")
    return shape(e, {{"kind", T::kString},
                     {"id", T::kString},
                     {"construction", T::kBoolean},
                     {"x", T::kNumber},
                     {"y", T::kNumber}});
  if (kind == "line")
    return shape(e, {{"kind", T::kString},
                     {"id", T::kString},
                     {"construction", T::kBoolean},
                     {"start", T::kString},
                     {"end", T::kString}});
  if (kind == "circle")
    return shape(e, {{"kind", T::kString},
                     {"id", T::kString},
                     {"construction", T::kBoolean},
                     {"center", T::kString},
                     {"radius", T::kNumber}});
  if (kind == "arc")
    return shape(e, {{"kind", T::kString},
                     {"id", T::kString},
                     {"construction", T::kBoolean},
                     {"center", T::kString},
                     {"radius", T::kNumber},
                     {"start_angle", T::kNumber},
                     {"sweep_angle", T::kNumber}});
  if (kind == "spline")
    return shape(e, {{"kind", T::kString},
                     {"id", T::kString},
                     {"construction", T::kBoolean},
                     {"points", T::kArray},
                     {"closed", T::kBoolean}});
  return false;
}
bool constraint_shape(yyjson_val* c, unsigned version) {
  using T = Type;
  const bool formula = version >= 4;
  if (formula ? !shape(c, {{"id", T::kString},
                           {"kind", T::kString},
                           {"first", T::kString},
                           {"second", T::kString},
                           {"target", T::kObject},
                           {"internal", T::kBoolean},
                           {"value", T::kNumber},
                           {"side", T::kInteger},
                           {"placement", T::kNullableObject},
                           {"reference", T::kBoolean},
                           {"expression", T::kString}})
              : !shape(c, {{"id", T::kString},
                           {"kind", T::kString},
                           {"first", T::kString},
                           {"second", T::kString},
                           {"target", T::kObject},
                           {"internal", T::kBoolean},
                           {"value", T::kNumber},
                           {"side", T::kInteger},
                           {"placement", T::kNullableObject},
                           {"reference", T::kBoolean}}))
    return false;
  if (!shape(yyjson_obj_get(c, "target"),
             {{"x", T::kNumber}, {"y", T::kNumber}}))
    return false;
  auto* side = yyjson_obj_get(c, "side");
  // reflect-cpp's integer conversion narrows; validate before converting.
  if (!(yyjson_is_uint(side) && yyjson_get_uint(side) == 1) &&
      !(yyjson_is_sint(side) && yyjson_get_sint(side) == -1))
    return false;
  auto* placement = yyjson_obj_get(c, "placement");
  return yyjson_is_null(placement) || shape(placement, {{"offset", T::kNumber},
                                                        {"along", T::kNumber},
                                                        {"angle", T::kNumber}});
}
}  // namespace project_io_detail

using namespace project_io_detail;

ProjectDecodeResult decode_project(std::string_view bytes) {
  if (bytes.size() > kProjectMaxBytes) return ProjectError::kTooLarge;
  const auto invalid = ProjectError::kInvalidProject;
  try {
    std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> doc(
        yyjson_read(bytes.data(), bytes.size(), 0), yyjson_doc_free);
    if (!doc) return invalid;
    auto* root = yyjson_doc_get_root(doc.get());
    using T = Type;
    if (!bounded_tree(root) || !yyjson_is_obj(root) ||
        text(yyjson_obj_get(root, "format")) != "SketchCAD")
      return invalid;
    auto* version = yyjson_obj_get(root, "version");
    if (!yyjson_is_uint(version)) return invalid;
    const auto format_version = yyjson_get_uint(version);
    // Part versions start at 4 (ordered feature chain, V5 supports, V6-V8
    // fillets/cuts, V9-V11 primitives/duplication, V12 parameters). Sketch
    // versions 1-4 share the numbering, so route by the root shape: a part
    // envelope always has a feature list, a sketch envelope has entities. A
    // future sketch version stays unsupported rather than being parsed as a
    // part by accident.
    const bool has_features = yyjson_obj_get(root, "features") != nullptr;
    if (has_features) {
      if (format_version < 4 || format_version > 39)
        return ProjectError::kUnsupportedVersion;
      return decode_part_project(root);
    }
    if (yyjson_obj_get(root, "house") != nullptr) {
      if (format_version != 38 && format_version != 39 &&
          format_version != 40 && format_version != 41 &&
          format_version != 42 && format_version != 43 &&
          format_version != 44 && format_version != 45 &&
          format_version != 46 && format_version != 47 &&
          format_version != 48 && format_version != 49 &&
          format_version != 50 && format_version != 51 &&
          format_version != 52 && format_version != 53 &&
          format_version != 54 && format_version != 55 &&
          format_version != 56 && format_version != 57 &&
          format_version != 58 && format_version != 59 &&
          format_version != 60 && format_version != 61 && format_version != 62 &&
          format_version != 63 && format_version != 64)
        return ProjectError::kUnsupportedVersion;
      return decode_house_project(root);
    }
    if (format_version < 1 || format_version > 4)
      return ProjectError::kUnsupportedVersion;
    const bool root_shape = format_version == 3
                                ? shape(root, {{"format", T::kString},
                                               {"version", T::kInteger},
                                               {"units", T::kString},
                                               {"revision", T::kString},
                                               {"next_id", T::kString},
                                               {"entities", T::kArray},
                                               {"constraints", T::kArray},
                                               {"extrusion", T::kObject}})
                                : shape(root, {{"format", T::kString},
                                               {"version", T::kInteger},
                                               {"units", T::kString},
                                               {"revision", T::kString},
                                               {"next_id", T::kString},
                                               {"entities", T::kArray},
                                               {"constraints", T::kArray}});
    if (!root_shape) return invalid;
    if (text(yyjson_obj_get(root, "units")) != "mm") return invalid;
    auto* entities = yyjson_obj_get(root, "entities");
    auto* constraints = yyjson_obj_get(root, "constraints");
    if (yyjson_arr_size(entities) + yyjson_arr_size(constraints) >
        kProjectMaxRecords)
      return ProjectError::kTooLarge;
    std::size_t i, count;
    yyjson_val* value;
    yyjson_arr_foreach(entities, i, count, value) {
      if (!entity_shape(value)) return invalid;
    }
    yyjson_arr_foreach(constraints, i, count, value) {
      if (!constraint_shape(value, format_version)) return invalid;
    }
    WireProject wire;
    std::vector<std::string> expressions;
    std::optional<double> extrusion_height;
    if (format_version == 3) {
      if (!shape(yyjson_obj_get(root, "extrusion"),
                 {{"kind", T::kString}, {"height", T::kNumber}}))
        return invalid;
      auto parsed = rfl::json::read<WireProjectV3, rfl::NoExtraFields>(
          rfl::json::InputVarType(root));
      if (!parsed) return invalid;
      auto v3 = std::move(parsed.value());
      if (v3.extrusion.kind != "extrusion" ||
          !valid_extrusion_height(v3.extrusion.height))
        return invalid;
      extrusion_height = v3.extrusion.height;
      wire = {std::move(v3.format),     v3.version,
              std::move(v3.units),      std::move(v3.revision),
              std::move(v3.next_id),    std::move(v3.entities),
              std::move(v3.constraints)};
    } else if (format_version == 4) {
      auto parsed = rfl::json::read<WireProjectV4, rfl::NoExtraFields>(
          rfl::json::InputVarType(root));
      if (!parsed) return invalid;
      auto v4 = std::move(parsed.value());
      expressions.reserve(v4.constraints.size());
      for (const auto& c : v4.constraints) expressions.push_back(c.expression);
      wire = {std::move(v4.format),
              v4.version,
              std::move(v4.units),
              std::move(v4.revision),
              std::move(v4.next_id),
              std::move(v4.entities),
              {}};
      for (auto& c : v4.constraints) {
        wire.constraints.push_back(
            {std::move(c.id), std::move(c.kind), std::move(c.first),
             std::move(c.second), std::move(c.target), c.internal, c.value,
             c.side, std::move(c.placement), c.reference});
      }
    } else {
      auto parsed = rfl::json::read<WireProject, rfl::NoExtraFields>(
          rfl::json::InputVarType(root));
      if (!parsed) return invalid;
      wire = std::move(parsed.value());
    }
    const auto revision = decimal(wire.revision), next = decimal(wire.next_id);
    if (!revision || *revision == UINT64_MAX || !next) return invalid;
    SketchSnapshot snapshot;
    snapshot.next_id = *next;
    bool valid_ids = true;
    const auto id = [&](const std::string& s) {
      const auto result = decimal(s);
      if (!result) valid_ids = false;
      return result.value_or(0);
    };
    for (const auto& entity : wire.entities) {
      snapshot.entities.push_back(entity.visit([&](const auto& v) -> Entity {
        using W = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<W, WirePoint>)
          return SketchPoint{id(v.id), {v.x, v.y}, v.construction};
        else if constexpr (std::is_same_v<W, WireLine>)
          return SketchLine{id(v.id), id(v.start), id(v.end), v.construction};
        else if constexpr (std::is_same_v<W, WireCircle>)
          return SketchCircle{id(v.id), id(v.center), v.radius, v.construction};
        else if constexpr (std::is_same_v<W, WireSpline>) {
          std::vector<EntityId> points;
          points.reserve(v.points.size());
          for (const auto& point : v.points) points.push_back(id(point));
          return SketchSpline{id(v.id), std::move(points), v.closed,
                              v.construction};
        } else
          return SketchArc{id(v.id),      id(v.center),  v.radius,
                           v.start_angle, v.sweep_angle, v.construction};
      }));
    }
    std::size_t expression_index = 0;
    for (const auto& v : wire.constraints) {
      const auto kind = std::find_if(
          kKinds.begin(), kKinds.end(),
          [&](const auto& entry) { return entry.second == v.kind; });
      if (kind == kKinds.end()) return invalid;
      if (format_version == 1 &&
          (kind->first == ConstraintKind::kTangentStart ||
           kind->first == ConstraintKind::kTangentEnd))
        return invalid;
      Constraint c{};
      c.id = id(v.id);
      c.kind = kind->first;
      c.first = id(v.first);
      c.second = id(v.second);
      c.target = {v.target.x, v.target.y};
      c.internal = v.internal;
      c.value = v.value;
      c.side = v.side;
      c.reference = v.reference;
      if (v.placement)
        c.placement = DimensionPlacement{
            v.placement->offset, v.placement->along, v.placement->angle};
      if (expression_index < expressions.size() &&
          !expressions[expression_index].empty()) {
        if (!is_dimension(c.kind) || c.reference) return invalid;
        c.expression = expressions[expression_index];
      }
      ++expression_index;
      snapshot.constraints.push_back(c);
    }
    if (!valid_ids) return invalid;
    auto sketch = Sketch::from_snapshot(snapshot);
    if (!sketch || !valid_bound_arc_endpoints(*sketch) ||
        check_constraints(*sketch).status != SolveStatus::kSolved)
      return invalid;
    if (extrusion_height) {
      const auto profiles = analyze_profiles(*sketch);
      if (!profiles.ready_for_extrude() || profiles.faces.size() != 1)
        return invalid;
    }
    return ProjectData{std::move(*sketch), *revision, extrusion_height};
  } catch (const std::exception&) {
    return invalid;
  }
}

std::optional<std::string> encode_project(const ProjectData& project) {
  try {
    if (project.house) return encode_house_project(project);
    if (project.part) return encode_part_project(project);
    // Undo can restore a pre-promotion sketch while retaining consumed feature
    // IDs. Persist that watermark without changing the in-memory history.
    if (project.next_feature_id != 3) {
      ProjectData promoted = project;
      promoted.part = PartDefinition{
          {{1, PartSketch{project.sketch,
                          SketchSupport::plane(SketchPlane::kXy)}}}};
      if (project.extrusion_height)
        promoted.part->features.push_back(
            {2, PartExtrusion{1, *project.extrusion_height}});
      return encode_part_project(promoted);
    }
    if (project.extrusion_height) {
      const auto profiles = analyze_profiles(project.sketch);
      if (!valid_extrusion_height(*project.extrusion_height) ||
          !profiles.ready_for_extrude() || profiles.faces.size() != 1)
        return std::nullopt;
    }
    const auto snapshot = project.sketch.snapshot();
    if (snapshot.entities.size() + snapshot.constraints.size() >
            kProjectMaxRecords ||
        project.revision == UINT64_MAX || !Sketch::from_snapshot(snapshot) ||
        !valid_bound_arc_endpoints(project.sketch) ||
        check_constraints(project.sketch).status != SolveStatus::kSolved)
      return std::nullopt;
    const bool has_expression =
        std::any_of(snapshot.constraints.begin(), snapshot.constraints.end(),
                    [](const Constraint& c) { return !c.expression.empty(); });
    if (has_expression && project.extrusion_height) return std::nullopt;
    const bool has_bindings =
        std::any_of(snapshot.constraints.begin(), snapshot.constraints.end(),
                    [](const Constraint& c) {
                      return c.kind == ConstraintKind::kTangentStart ||
                             c.kind == ConstraintKind::kTangentEnd;
                    });
    WireProject wire{"SketchCAD",
                     project.extrusion_height ? 3u
                     : has_expression         ? 4u
                     : has_bindings           ? 2u
                                              : 1u,
                     "mm",
                     std::to_string(project.revision),
                     std::to_string(snapshot.next_id),
                     {},
                     {}};
    for (const auto& entity : snapshot.entities) {
      wire.entities.push_back(std::visit(
          [](const auto& v) -> WireEntity {
            using E = std::decay_t<decltype(v)>;
            const auto id = std::to_string(v.id);
            if constexpr (std::is_same_v<E, SketchPoint>)
              return WirePoint{id, v.construction, v.position.x, v.position.y};
            else if constexpr (std::is_same_v<E, SketchLine>)
              return WireLine{id, v.construction, std::to_string(v.start),
                              std::to_string(v.end)};
            else if constexpr (std::is_same_v<E, SketchCircle>)
              return WireCircle{id, v.construction, std::to_string(v.center),
                                v.radius};
            else if constexpr (std::is_same_v<E, SketchSpline>) {
              std::vector<std::string> point_ids;
              point_ids.reserve(v.points.size());
              for (const EntityId point : v.points)
                point_ids.push_back(std::to_string(point));
              return WireSpline{id, v.construction, std::move(point_ids),
                                v.closed};
            } else
              return WireArc{id,       v.construction, std::to_string(v.center),
                             v.radius, v.start_angle,  v.sweep_angle};
          },
          entity));
    }
    for (const auto& c : snapshot.constraints) {
      const auto kind = std::find_if(
          kKinds.begin(), kKinds.end(),
          [&](const auto& entry) { return entry.first == c.kind; });
      if (kind == kKinds.end()) return std::nullopt;
      WireConstraint v{std::to_string(c.id),
                       std::string(kind->second),
                       std::to_string(c.first),
                       std::to_string(c.second),
                       {c.target.x, c.target.y},
                       c.internal,
                       c.value,
                       c.side,
                       std::nullopt,
                       c.reference};
      if (c.placement)
        v.placement = WirePlacement{c.placement->offset, c.placement->along,
                                    c.placement->angle};
      wire.constraints.push_back(v);
    }
    if (has_expression) {
      std::vector<WireConstraintV4> constraints;
      constraints.reserve(wire.constraints.size());
      for (std::size_t index = 0; index < wire.constraints.size(); ++index) {
        auto& v = wire.constraints[index];
        constraints.push_back({std::move(v.id), std::move(v.kind),
                               std::move(v.first), std::move(v.second),
                               v.target, v.internal, v.value, v.side,
                               std::move(v.placement), v.reference,
                               snapshot.constraints[index].expression});
      }
      WireProjectV4 out{std::move(wire.format),  4u,
                        std::move(wire.units),   std::move(wire.revision),
                        std::move(wire.next_id), std::move(wire.entities),
                        std::move(constraints)};
      const auto bytes = rfl::json::write<rfl::NoOptionals>(out);
      if (bytes.size() > kProjectMaxBytes) return std::nullopt;
      return bytes;
    }
    auto bytes = rfl::json::write<rfl::NoOptionals>(wire);
    if (project.extrusion_height) {
      // V3 adds one required extrusion object to the same root.
      std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> parsed_doc(
          yyjson_read(bytes.data(), bytes.size(), 0), yyjson_doc_free);
      if (!parsed_doc) return std::nullopt;
      std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)> doc(
          yyjson_mut_doc_new(nullptr), yyjson_mut_doc_free);
      if (!doc) return std::nullopt;
      auto* root =
          yyjson_val_mut_copy(doc.get(), yyjson_doc_get_root(parsed_doc.get()));
      if (!root || !yyjson_mut_is_obj(root)) return std::nullopt;
      yyjson_mut_doc_set_root(doc.get(), root);
      auto* extrusion = yyjson_mut_obj(doc.get());
      if (!extrusion) return std::nullopt;
      yyjson_mut_obj_add_str(doc.get(), extrusion, "kind", "extrusion");
      yyjson_mut_obj_add_real(doc.get(), extrusion, "height",
                              *project.extrusion_height);
      if (!yyjson_mut_obj_add_val(doc.get(), root, "extrusion", extrusion))
        return std::nullopt;
      std::unique_ptr<char, decltype(&std::free)> out(
          yyjson_mut_write(doc.get(), YYJSON_WRITE_NOFLAG, nullptr), std::free);
      if (!out) return std::nullopt;
      bytes = out.get();
    }
    if (bytes.size() > kProjectMaxBytes) return std::nullopt;
    return bytes;
  } catch (const std::exception&) {
    return std::nullopt;
  }
}
}  // namespace sketchcad
