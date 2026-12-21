#include "sketchcad/ai_provider.h"

#include "sketchcad/script_model.h"

#include <rfl/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cctype>
#include <cmath>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace sketchcad {
// Named (not anonymous) so reflect-cpp wire types have external linkage:
// Clang rejects the library's constructibility probe through std::optional for
// internal-linkage types. The using-directive keeps the rest of this file
// unchanged; the namespace name is unique to this translation unit.
namespace ai_provider_detail {

bool valid_length(double value) {
  return std::isfinite(value) && value > 1e-5 && value <= 1e6;
}

bool valid_coordinate(double value) {
  return std::isfinite(value) && std::abs(value) <= 1e6;
}

// Wire structs are the structured-output contract. reflect-cpp generates the
// JSON schema and parses tool arguments; the domain ModelTool is built only
// after the wire value passed type/range checks.
struct PlaneSketchArgs {
  rfl::Field<"name", std::string> name;
  rfl::Field<"plane", std::string> plane;
};

struct BodySketchArgs {
  rfl::Field<"name", std::string> name;
  rfl::Field<"body", std::string> body;
  rfl::Field<"face", std::string> face;
};

struct RectangleArgs {
  rfl::Field<"sketch", std::string> sketch;
  rfl::Field<"x", double> x;
  rfl::Field<"y", double> y;
  rfl::Field<"width", double> width;
  rfl::Field<"height", double> height;
};

struct CircleArgs {
  rfl::Field<"sketch", std::string> sketch;
  rfl::Field<"x", double> x;
  rfl::Field<"y", double> y;
  rfl::Field<"radius", double> radius;
};

struct LineArgs {
  rfl::Field<"sketch", std::string> sketch;
  rfl::Field<"x1", double> x1;
  rfl::Field<"y1", double> y1;
  rfl::Field<"x2", double> x2;
  rfl::Field<"y2", double> y2;
};

using Point2 = std::array<double, 2>;

struct PolylineArgs {
  rfl::Field<"sketch", std::string> sketch;
  rfl::Field<"points", std::vector<Point2>> points;
  rfl::Field<"closed", std::optional<bool>> closed;
};

struct BoxArgs {
  rfl::Field<"x", double> x;
  rfl::Field<"y", double> y;
  rfl::Field<"z", double> z;
  rfl::Field<"hx", double> hx;
  rfl::Field<"hy", double> hy;
  rfl::Field<"hz", double> hz;
  rfl::Field<"cut", std::optional<bool>> cut;
};
struct EllipsoidArgs {
  rfl::Field<"x", double> x;
  rfl::Field<"y", double> y;
  rfl::Field<"z", double> z;
  rfl::Field<"rx", double> rx;
  rfl::Field<"ry", double> ry;
  rfl::Field<"rz", double> rz;
  rfl::Field<"cut", std::optional<bool>> cut;
};
struct CylinderArgs {
  rfl::Field<"x", double> x;
  rfl::Field<"y", double> y;
  rfl::Field<"z", double> z;
  rfl::Field<"radius", double> radius;
  rfl::Field<"height", double> height;
  rfl::Field<"axis", std::optional<std::string>> axis;
  rfl::Field<"cut", std::optional<bool>> cut;
};
struct TorusArgs {
  rfl::Field<"x", double> x;
  rfl::Field<"y", double> y;
  rfl::Field<"z", double> z;
  rfl::Field<"major_radius", double> major_radius;
  rfl::Field<"minor_radius", double> minor_radius;
  rfl::Field<"axis", std::optional<std::string>> axis;
  rfl::Field<"cut", std::optional<bool>> cut;
};

struct PrimitiveArgs {
  rfl::Field<"shape", std::string> shape;
  rfl::Field<"x", double> x;
  rfl::Field<"y", double> y;
  rfl::Field<"z", double> z;
  rfl::Field<"hx", std::optional<double>> hx;
  rfl::Field<"hy", std::optional<double>> hy;
  rfl::Field<"hz", std::optional<double>> hz;
  rfl::Field<"rx", std::optional<double>> rx;
  rfl::Field<"ry", std::optional<double>> ry;
  rfl::Field<"rz", std::optional<double>> rz;
  rfl::Field<"radius", std::optional<double>> radius;
  rfl::Field<"height", std::optional<double>> height;
  rfl::Field<"major_radius", std::optional<double>> major_radius;
  rfl::Field<"minor_radius", std::optional<double>> minor_radius;
  rfl::Field<"bump_radius", std::optional<double>> bump_radius;
  rfl::Field<"rings", std::optional<int>> rings;
  rfl::Field<"segments", std::optional<int>> segments;
  rfl::Field<"axis", std::optional<std::string>> axis;
  rfl::Field<"cut", std::optional<bool>> cut;
  rfl::Field<"rot_x", std::optional<double>> rot_x;
  rfl::Field<"rot_y", std::optional<double>> rot_y;
  rfl::Field<"rot_z", std::optional<double>> rot_z;
};

struct WoolArgs {
  rfl::Field<"x", double> x;
  rfl::Field<"y", double> y;
  rfl::Field<"z", double> z;
  rfl::Field<"rx", double> rx;
  rfl::Field<"ry", double> ry;
  rfl::Field<"rz", double> rz;
  rfl::Field<"bump_radius", double> bump_radius;
  rfl::Field<"rings", std::optional<int>> rings;
  rfl::Field<"segments", std::optional<int>> segments;
};

std::optional<PrimitiveAxis> parse_axis(const std::string& name) {
  if (name == "x" || name == "X") return PrimitiveAxis::kX;
  if (name == "y" || name == "Y") return PrimitiveAxis::kY;
  if (name == "z" || name == "Z") return PrimitiveAxis::kZ;
  return std::nullopt;
}

struct TraceArgs {
  rfl::Field<"sketch", std::string> sketch;
  rfl::Field<"width", std::optional<double>> width;
};

struct SplineArgs {
  rfl::Field<"sketch", std::string> sketch;
  rfl::Field<"points", std::vector<Point2>> points;
  rfl::Field<"closed", std::optional<bool>> closed;
};

struct ArcArgs {
  rfl::Field<"sketch", std::string> sketch;
  rfl::Field<"x", double> x;
  rfl::Field<"y", double> y;
  rfl::Field<"radius", double> radius;
  rfl::Field<"start_degrees", double> start_degrees;
  rfl::Field<"sweep_degrees", double> sweep_degrees;
};

struct MirrorArgs {
  rfl::Field<"axis", std::optional<std::string>> axis;
};

struct PatternArgs {
  rfl::Field<"count_x", int> count_x;
  rfl::Field<"count_y", std::optional<int>> count_y;
  rfl::Field<"step_x", double> step_x;
  rfl::Field<"step_y", std::optional<double>> step_y;
};

// A tool length is either a literal number or a formula over part parameters.
using LengthArg = std::variant<double, std::string>;

struct ExtrudeArgs {
  rfl::Field<"sketch", std::string> sketch;
  rfl::Field<"height", LengthArg> height;
  rfl::Field<"name", std::optional<std::string>> name;
  rfl::Field<"inward", std::optional<bool>> inward;
};

struct CutThroughArgs {
  rfl::Field<"sketch", std::string> sketch;
  rfl::Field<"name", std::optional<std::string>> name;
};

struct CutDepthArgs {
  rfl::Field<"sketch", std::string> sketch;
  rfl::Field<"depth", LengthArg> depth;
  rfl::Field<"name", std::optional<std::string>> name;
};

struct SetParameterArgs {
  rfl::Field<"name", std::string> name;
  rfl::Field<"expression", std::string> expression;
};

struct ScriptImportArgs {
  rfl::Field<"script", std::string> script;
  rfl::Field<"solid", std::optional<int>> solid;
  rfl::Field<"all", std::optional<bool>> all;
  rfl::Field<"count", std::optional<int>> count;
};

struct BooleanArgs {
  rfl::Field<"operation", std::string> operation;
  rfl::Field<"body_a", std::string> body_a;
  rfl::Field<"body_b", std::string> body_b;
};

struct TextArgs {
  rfl::Field<"text", std::string> text;
  rfl::Field<"height", double> height;
  rfl::Field<"depth", double> depth;
  rfl::Field<"raised", std::optional<bool>> raised;
  rfl::Field<"face", std::optional<std::string>> face;
  rfl::Field<"body", std::optional<std::string>> body;
};

struct SketchImportArgs {
  rfl::Field<"sketch", std::string> sketch;
  rfl::Field<"path", std::string> path;
  rfl::Field<"format", std::optional<std::string>> format;
};

struct SetClearanceArgs {
  rfl::Field<"millimetres", double> millimetres;
};

struct SketchMirrorArgs {
  rfl::Field<"sketch", std::string> sketch;
  rfl::Field<"axis", std::string> axis;
};

struct SketchPatternArgs {
  rfl::Field<"sketch", std::string> sketch;
  rfl::Field<"count_x", int> count_x;
  rfl::Field<"step_x", double> step_x;
  rfl::Field<"count_y", int> count_y;
  rfl::Field<"step_y", double> step_y;
};

struct SketchFillArgs {
  rfl::Field<"sketch", std::string> sketch;
  rfl::Field<"step_x", double> step_x;
  rfl::Field<"step_y", double> step_y;
  rfl::Field<"width", double> width;
  rfl::Field<"height", double> height;
  rfl::Field<"margin", std::optional<double>> margin;
};

struct HoneycombArgs {
  rfl::Field<"sketch", std::string> sketch;
  rfl::Field<"cell", double> cell;
  rfl::Field<"wall", double> wall;
  rfl::Field<"margin", std::optional<double>> margin;
  rfl::Field<"flat_top", std::optional<bool>> flat_top;
};

struct HelixArgs {
  rfl::Field<"radius", double> radius;
  rfl::Field<"pitch", double> pitch;
  rfl::Field<"height", double> height;
  rfl::Field<"width", std::optional<double>> width;
  rfl::Field<"thickness", std::optional<double>> thickness;
  rfl::Field<"right_handed", std::optional<bool>> right_handed;
  rfl::Field<"profile", std::optional<std::string>> profile;
};;

struct FilletAllArgs {
  rfl::Field<"radius", double> radius;
  rfl::Field<"name", std::optional<std::string>> name;
};

using EdgeArray = std::array<double, 6>;

struct FilletEdgesArgs {
  rfl::Field<"radius", double> radius;
  rfl::Field<"edges", std::vector<EdgeArray>> edges;
  rfl::Field<"name", std::optional<std::string>> name;
};

struct WireFeature {
  uint64_t id;
  std::string name;
  std::string kind;
  std::string support;
  std::map<std::string, double> parameters;
};

struct WireSketch {
  uint64_t id;
  std::string name;
  std::size_t entities;
  std::size_t constraints;
  int dof;
  bool solved;
  bool profile_ready;
  std::size_t profiles;
  std::string data;
};

struct WireGeometry {
  double volume;
  std::array<double, 6> bounds;
  int solids;
};

struct WireDimension {
  std::string kind;
  std::string label;
  double value;
  std::string unit;
  std::string feature;
  std::string detail;
};

struct WireObservation {
  std::map<std::string, std::string> parameters;
  bool structurally_valid;
  std::vector<WireFeature> features;
  std::vector<WireSketch> sketches;
  std::vector<WireDimension> dimensions;
  std::optional<uint64_t> tip;
  std::optional<WireGeometry> geometry;
};

struct ToolResultWire {
  bool ok;
  std::optional<uint64_t> feature;
  std::string name;
  std::string error;
};

ToolParseResult fail(std::string message) {
  return {false, std::move(message), std::nullopt};
}

ToolParseResult success(ModelTool tool) {
  return {true, {}, std::move(tool)};
}

template <class T>
std::optional<T> read_args(std::string_view json, std::string& error) {
  const auto parsed =
      rfl::json::read<T, rfl::NoExtraFields>(std::string(json));
  if (!parsed) {
    error = parsed.error().what();
    return std::nullopt;
  }
  return std::move(*parsed);
}

std::optional<Length> parse_length_arg(const LengthArg& value) {
  if (const auto* number = std::get_if<double>(&value)) {
    if (!valid_length(*number)) return std::nullopt;
    return Length(*number);
  }
  const auto& text = std::get<std::string>(value);
  if (text.empty() || text.size() > kParameterMaxExpressionLength)
    return std::nullopt;
  const auto parsed = Length::from_text(text);
  if (parsed.is_expression() && parsed.expression().empty()) return std::nullopt;
  return parsed;
}

std::string lower(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char c) { return char(std::tolower(c)); });
  return value;
}

std::string normalize_plane(std::string value) {
  value = lower(std::move(value));
  if (value.size() > 6 && value.substr(value.size() - 6) == "_plane")
    value.resize(value.size() - 6);
  return value;
}

std::optional<SketchPlane> parse_plane(std::string value) {
  value = normalize_plane(std::move(value));
  if (value == "xy") return SketchPlane::kXy;
  if (value == "xz") return SketchPlane::kXz;
  if (value == "yz") return SketchPlane::kYz;
  return std::nullopt;
}

std::optional<BodyFace> parse_face(std::string value) {
  value = lower(std::move(value));
  const std::pair<std::string_view, BodyFace> faces[] = {
      {"top", BodyFace::kTop},       {"bottom", BodyFace::kBottom},
      {"front", BodyFace::kFront},   {"back", BodyFace::kBack},
      {"right", BodyFace::kRight},   {"left", BodyFace::kLeft}};
  for (const auto& entry : faces)
    if (value == entry.first) return entry.second;
  return std::nullopt;
}

bool valid_edge(const EdgeArray& edge) {
  for (const double value : edge)
    if (!std::isfinite(value) || value < 0 || value > 1) return false;
  return true;
}

WireObservation to_wire(const ModelObservation& observation) {
  WireObservation wire;
  wire.parameters = observation.parameters;
  wire.structurally_valid = observation.structurally_valid;
  for (const auto& feature : observation.features) {
    wire.features.push_back({feature.id, feature.name, feature.kind,
                             feature.support, feature.parameters});
  }
  for (const auto& sketch : observation.sketches) {
    wire.sketches.push_back({sketch.id, sketch.name, sketch.entities,
                             sketch.constraints, sketch.dof, sketch.solved,
                             sketch.profile_ready, sketch.profiles,
                             sketch.data});
  }
  for (const auto& dimension : observation.dimensions) {
    wire.dimensions.push_back(
        {dimension.kind, dimension.label, dimension.value, dimension.unit,
         dimension.feature, dimension.detail});
  }
  wire.tip = observation.tip;
  if (observation.geometry)
    wire.geometry = WireGeometry{observation.geometry->volume,
                                 observation.geometry->bounds,
                                 observation.geometry->solids};
  return wire;
}

}  // namespace ai_provider_detail

using namespace ai_provider_detail;

ToolParseResult parse_tool_call(std::string_view name,
                                std::string_view arguments_json) {
  std::string error;
  if (name == "sketch_create") {
    const auto args = read_args<PlaneSketchArgs>(arguments_json, error);
    if (!args) return fail(error);
    const auto plane = parse_plane(args->plane.get());
    if (!plane) return fail("unknown plane: " + args->plane.get());
    return success(
        CreateSketchTool{args->name.get(), SketchSupportRef::plane(*plane)});
  }
  if (name == "sketch_create_on_body") {
    const auto args = read_args<BodySketchArgs>(arguments_json, error);
    if (!args) return fail(error);
    const auto face = parse_face(args->face.get());
    if (!face) return fail("unknown body face: " + args->face.get());
    return success(CreateSketchTool{
        args->name.get(), SketchSupportRef::body_face(args->body.get(), *face)});
  }
  if (name == "sketch_rectangle") {
    const auto args = read_args<RectangleArgs>(arguments_json, error);
    if (!args) return fail(error);
    if (!valid_length(args->width.get()) || !valid_length(args->height.get()))
      return fail("rectangle width and height must be positive lengths");
    return success(AddRectangleTool{args->sketch.get(), args->x.get(),
                                    args->y.get(), args->width.get(),
                                    args->height.get()});
  }
  if (name == "sketch_circle") {
    const auto args = read_args<CircleArgs>(arguments_json, error);
    if (!args) return fail(error);
    if (!valid_length(args->radius.get()))
      return fail("circle radius must be a positive length");
    return success(AddCircleTool{args->sketch.get(), args->x.get(),
                                 args->y.get(), args->radius.get()});
  }
  if (name == "sketch_line") {
    const auto args = read_args<LineArgs>(arguments_json, error);
    if (!args) return fail(error);
    if (!valid_coordinate(args->x1.get()) || !valid_coordinate(args->y1.get()) ||
        !valid_coordinate(args->x2.get()) || !valid_coordinate(args->y2.get()))
      return fail("line coordinates must be finite");
    if (std::abs(args->x1.get() - args->x2.get()) < 1e-9 &&
        std::abs(args->y1.get() - args->y2.get()) < 1e-9)
      return fail("line endpoints must differ");
    return success(AddLineTool{args->sketch.get(), args->x1.get(),
                               args->y1.get(), args->x2.get(),
                               args->y2.get()});
  }
  if (name == "sketch_polyline") {
    const auto args = read_args<PolylineArgs>(arguments_json, error);
    if (!args) return fail(error);
    const bool closed = args->closed.get().value_or(false);
    if (args->points.get().size() < (closed ? 3u : 2u))
      return fail("polyline needs at least two points (three if closed)");
    for (const auto& point : args->points.get())
      if (!valid_coordinate(point[0]) || !valid_coordinate(point[1]))
        return fail("polyline points must be finite");
    return success(AddPolylineTool{args->sketch.get(), args->points.get(), closed});
  }
  if (name == "sketch_spline") {
    const auto args = read_args<SplineArgs>(arguments_json, error);
    if (!args) return fail(error);
    const bool closed = args->closed.get().value_or(false);
    if (args->points.get().size() < (closed ? 3u : 2u))
      return fail("spline needs at least two points (three if closed)");
    for (const auto& point : args->points.get())
      if (!valid_coordinate(point[0]) || !valid_coordinate(point[1]))
        return fail("spline points must be finite");
    return success(
        AddSplineTool{args->sketch.get(), args->points.get(), closed});
  }
  if (name == "solid_mirror") {
    const auto args = read_args<MirrorArgs>(arguments_json, error);
    if (!args) return fail(error);
    const auto axis = args->axis.get().has_value()
                          ? parse_axis(*args->axis.get())
                          : std::optional<PrimitiveAxis>(PrimitiveAxis::kX);
    if (!axis) return fail("invalid mirror axis");
    return success(MirrorTool{*axis});
  }
  if (name == "solid_pattern") {
    const auto args = read_args<PatternArgs>(arguments_json, error);
    if (!args) return fail(error);
    if (args->count_x.get() < 1 || args->count_x.get() > 32)
      return fail("invalid pattern count_x");
    const int count_y = args->count_y.get().value_or(1);
    if (count_y < 1 || count_y > 32) return fail("invalid pattern count_y");
    if (!std::isfinite(args->step_x.get()) ||
        std::abs(args->step_x.get()) > 1000)
      return fail("invalid pattern step_x");
    const double step_y = args->step_y.get().value_or(0);
    if (!std::isfinite(step_y) || std::abs(step_y) > 1000)
      return fail("invalid pattern step_y");
    return success(PatternTool{args->count_x.get(), count_y,
                               args->step_x.get(), step_y});
  }
  if (name == "sketch_trace") {
    const auto args = read_args<TraceArgs>(arguments_json, error);
    if (!args) return fail(error);
    const double width = args->width.get().value_or(45.0);
    if (!valid_length(width))
      return fail("trace width must be a positive length");
    return success(TraceImageTool{args->sketch.get(), width});
  }
  if (name == "solid_primitive") {
    const auto args = read_args<PrimitiveArgs>(arguments_json, error);
    if (!args) return fail(error);
    const auto lower = [](std::string value) {
      std::transform(value.begin(), value.end(), value.begin(),
                     [](unsigned char c) { return std::tolower(c); });
      return value;
    };
    const auto shape = lower(args->shape.get());
    const bool cut = args->cut.get().value_or(false);
    const auto center = std::array<double, 3>{args->x.get(), args->y.get(),
                                              args->z.get()};
    for (const double value : center)
      if (!valid_coordinate(value)) return fail("invalid primitive center");
    const auto rotation = std::array<double, 3>{
        args->rot_x.get().value_or(0), args->rot_y.get().value_or(0),
        args->rot_z.get().value_or(0)};
    for (const double angle : rotation)
      if (!std::isfinite(angle) || std::abs(angle) > 3600)
        return fail("invalid primitive rotation");
    const auto require = [&](const std::optional<double>& value,
                             const char* name_of_field) {
      if (!value || !valid_length(*value)) {
        error = std::string("missing or invalid ") + name_of_field;
        return std::optional<double>();
      }
      return value;
    };
    if (shape == "box" || shape == "cube") {
      const auto hx = require(args->hx.get(), "hx");
      if (!hx) return fail(error);
      if (shape == "cube") {
        return success(AddBoxTool{center, {*hx, *hx, *hx}, cut, rotation});
      }
      const auto hy = require(args->hy.get(), "hy");
      const auto hz = require(args->hz.get(), "hz");
      if (!hy || !hz) return fail(error);
      return success(AddBoxTool{center, {*hx, *hy, *hz}, cut, rotation});
    }
    if (shape == "sphere") {
      const auto radius = require(args->radius.get(), "radius");
      if (!radius) return fail(error);
      return success(
          AddEllipsoidTool{center, {*radius, *radius, *radius}, cut,
                           rotation});
    }
    if (shape == "ellipsoid") {
      const auto rx = require(args->rx.get(), "rx");
      const auto ry = require(args->ry.get(), "ry");
      const auto rz = require(args->rz.get(), "rz");
      if (!rx || !ry || !rz) return fail(error);
      return success(AddEllipsoidTool{center, {*rx, *ry, *rz}, cut, rotation});
    }
    if (shape == "cylinder") {
      const auto radius = require(args->radius.get(), "radius");
      const auto height = require(args->height.get(), "height");
      const auto axis = args->axis.get().has_value()
                            ? parse_axis(*args->axis.get())
                            : std::optional<PrimitiveAxis>(PrimitiveAxis::kZ);
      if (!radius || !height || !axis) return fail("invalid cylinder");
      return success(
          AddCylinderTool{center, *radius, *height, *axis, cut, rotation});
    }
    if (shape == "torus") {
      const auto major = require(args->major_radius.get(), "major_radius");
      const auto minor = require(args->minor_radius.get(), "minor_radius");
      const auto axis = args->axis.get().has_value()
                            ? parse_axis(*args->axis.get())
                            : std::optional<PrimitiveAxis>(PrimitiveAxis::kZ);
      if (!major || !minor || !axis || *minor >= *major)
        return fail("invalid torus");
      return success(
          AddTorusTool{center, *major, *minor, *axis, cut, rotation});
    }
    if (shape == "wool") {
      const auto rx = require(args->rx.get(), "rx");
      const auto ry = require(args->ry.get(), "ry");
      const auto rz = require(args->rz.get(), "rz");
      const auto bump = require(args->bump_radius.get(), "bump_radius");
      if (!rx || !ry || !rz || !bump) return fail(error);
      const int rings = args->rings.get().value_or(5);
      const int segments = args->segments.get().value_or(8);
      if (cut) return fail("wool is additive");
      if (rings < 2 || rings > 32 || segments < 4 || segments > 64 ||
          rings * segments > 256)
        return fail("invalid wool density");
      return success(AddWoolTool{center, {*rx, *ry, *rz}, *bump, rings,
                                 segments, rotation});
    }
    return fail("unknown primitive shape: " + shape);
  }
  if (name == "solid_wool") {
    const auto args = read_args<WoolArgs>(arguments_json, error);
    if (!args) return fail(error);
    if (!valid_coordinate(args->x.get()) || !valid_coordinate(args->y.get()) ||
        !valid_coordinate(args->z.get()) || !valid_length(args->rx.get()) ||
        !valid_length(args->ry.get()) || !valid_length(args->rz.get()) ||
        !valid_length(args->bump_radius.get()))
      return fail("invalid wool dimensions");
    const int rings = args->rings.get().value_or(6);
    const int segments = args->segments.get().value_or(10);
    if (rings < 2 || rings > 32 || segments < 4 || segments > 64 ||
        rings * segments > 256)
      return fail("invalid wool density");
    return success(AddWoolTool{
        {args->x.get(), args->y.get(), args->z.get()},
        {args->rx.get(), args->ry.get(), args->rz.get()},
        args->bump_radius.get(), rings, segments});
  }
  if (name == "solid_box" || name == "solid_ellipsoid" ||
      name == "solid_cylinder" || name == "solid_torus") {
    const auto center_ok = [](double x, double y, double z) {
      return valid_coordinate(x) && valid_coordinate(y) && valid_coordinate(z);
    };
    if (name == "solid_box") {
      const auto args = read_args<BoxArgs>(arguments_json, error);
      if (!args) return fail(error);
      if (!center_ok(args->x.get(), args->y.get(), args->z.get()) ||
          !valid_length(args->hx.get()) || !valid_length(args->hy.get()) ||
          !valid_length(args->hz.get()))
        return fail("invalid box dimensions");
      return success(AddBoxTool{{args->x.get(), args->y.get(), args->z.get()},
                                {args->hx.get(), args->hy.get(),
                                 args->hz.get()},
                                args->cut.get().value_or(false)});
    }
    if (name == "solid_ellipsoid") {
      const auto args = read_args<EllipsoidArgs>(arguments_json, error);
      if (!args) return fail(error);
      if (!center_ok(args->x.get(), args->y.get(), args->z.get()) ||
          !valid_length(args->rx.get()) || !valid_length(args->ry.get()) ||
          !valid_length(args->rz.get()))
        return fail("invalid ellipsoid radii");
      return success(
          AddEllipsoidTool{{args->x.get(), args->y.get(), args->z.get()},
                           {args->rx.get(), args->ry.get(), args->rz.get()},
                           args->cut.get().value_or(false)});
    }
    if (name == "solid_cylinder") {
      const auto args = read_args<CylinderArgs>(arguments_json, error);
      if (!args) return fail(error);
      const auto axis = args->axis.get().has_value()
                            ? parse_axis(*args->axis.get())
                            : std::optional<PrimitiveAxis>(PrimitiveAxis::kZ);
      if (!center_ok(args->x.get(), args->y.get(), args->z.get()) ||
          !valid_length(args->radius.get()) ||
          !valid_length(args->height.get()) || !axis)
        return fail("invalid cylinder parameters");
      return success(AddCylinderTool{
          {args->x.get(), args->y.get(), args->z.get()},
          args->radius.get(), args->height.get(), *axis,
          args->cut.get().value_or(false)});
    }
    const auto args = read_args<TorusArgs>(arguments_json, error);
    if (!args) return fail(error);
    const auto axis = args->axis.get().has_value()
                          ? parse_axis(*args->axis.get())
                          : std::optional<PrimitiveAxis>(PrimitiveAxis::kZ);
    if (!center_ok(args->x.get(), args->y.get(), args->z.get()) ||
        !valid_length(args->major_radius.get()) ||
        !valid_length(args->minor_radius.get()) ||
        args->minor_radius.get() >= args->major_radius.get() || !axis)
      return fail("invalid torus parameters");
    return success(AddTorusTool{
        {args->x.get(), args->y.get(), args->z.get()},
        args->major_radius.get(), args->minor_radius.get(), *axis,
        args->cut.get().value_or(false)});
  }
  if (name == "sketch_arc") {
    const auto args = read_args<ArcArgs>(arguments_json, error);
    if (!args) return fail(error);
    if (!valid_coordinate(args->x.get()) || !valid_coordinate(args->y.get()) ||
        !valid_length(args->radius.get()) ||
        !std::isfinite(args->start_degrees.get()) ||
        !std::isfinite(args->sweep_degrees.get()) ||
        std::abs(args->sweep_degrees.get()) < 1e-9)
      return fail("arc needs a positive radius and a non-zero sweep");
    return success(AddArcTool{args->sketch.get(), args->x.get(), args->y.get(),
                              args->radius.get(), args->start_degrees.get(),
                              args->sweep_degrees.get()});
  }
  if (name == "feature_extrude") {
    const auto args = read_args<ExtrudeArgs>(arguments_json, error);
    if (!args) return fail(error);
    const auto height = parse_length_arg(args->height.get());
    if (!height)
      return fail("height must be a positive length or a parameter formula");
    return success(ExtrudeTool{args->sketch.get(), args->name.get().value_or(""),
                               *height, args->inward.get().value_or(false)});
  }
  if (name == "feature_cut_through") {
    const auto args = read_args<CutThroughArgs>(arguments_json, error);
    if (!args) return fail(error);
    return success(
        CutThroughTool{args->sketch.get(), args->name.get().value_or("")});
  }
  if (name == "feature_cut_depth") {
    const auto args = read_args<CutDepthArgs>(arguments_json, error);
    if (!args) return fail(error);
    const auto depth = parse_length_arg(args->depth.get());
    if (!depth)
      return fail("depth must be a positive length or a parameter formula");
    return success(CutDepthTool{args->sketch.get(), args->name.get().value_or(""),
                                *depth});
  }
  if (name == "script_revise") {
    const auto args = read_args<ScriptImportArgs>(arguments_json, error);
    if (!args) return fail(error);
    const auto& script = args->script.get();
    if (script.empty() || script.size() > kScriptMaxBytes)
      return fail("script is empty or larger than 256 KiB");
    const bool all = args->all.get().value_or(false);
    const int solid = args->solid.get().value_or(0);
    if (all) {
      const int count = args->count.get().value_or(0);
      if (count < 1 || count > 64)
        return fail("script count must be between 1 and 64");
      const auto parsed = parse_script(script);
      if (const auto* failure = std::get_if<ScriptFailure>(&parsed))
        return fail(failure->message);
      return success(ScriptReviseTool{script, 0, true, count});
    }
    if (solid < 0) return fail("script solid index must be non-negative");
    const auto parsed = parse_script(script);
    if (const auto* failure = std::get_if<ScriptFailure>(&parsed))
      return fail(failure->message);
    return success(ScriptReviseTool{script, solid});
  }
  if (name == "solid_boolean") {
    const auto args = read_args<BooleanArgs>(arguments_json, error);
    if (!args) return fail(error);
    if (args->operation.get() != "union" && args->operation.get() != "cut")
      return fail("operation must be union or cut");
    return success(BooleanTool{args->body_a.get(), args->body_b.get(),
                               args->operation.get() == "cut"});
  }
  if (name == "feature_text") {
    const auto args = read_args<TextArgs>(arguments_json, error);
    if (!args) return fail(error);
    if (args->text.get().empty() || !(args->height.get() > 0) ||
        !(args->depth.get() > 0))
      return fail("invalid text parameters");
    BodyFace face = BodyFace::kTop;
    const std::string face_name = args->face.get().value_or("top");
    if (face_name == "top") face = BodyFace::kTop;
    else if (face_name == "bottom") face = BodyFace::kBottom;
    else if (face_name == "front") face = BodyFace::kFront;
    else if (face_name == "back") face = BodyFace::kBack;
    else if (face_name == "right") face = BodyFace::kRight;
    else if (face_name == "left") face = BodyFace::kLeft;
    else return fail("face must be top/bottom/front/back/left/right");
    return success(TextTool{args->text.get(), args->height.get(),
                            args->depth.get(),
                            args->raised.get().value_or(false), face,
                            args->body.get().value_or("")});
  }
  if (name == "sketch_honeycomb") {
    const auto args = read_args<HoneycombArgs>(arguments_json, error);
    if (!args) return fail(error);
    const double margin = args->margin.get().value_or(2.0);
    const bool flat_top = args->flat_top.get().value_or(false);
    if (!(args->cell.get() > 0) || !(args->wall.get() > 0) ||
        !std::isfinite(margin) || margin < 0 ||
        !std::isfinite(args->cell.get()) || !std::isfinite(args->wall.get()))
      return fail("invalid honeycomb fill parameters");
    return success(HoneycombTool{args->sketch.get(), args->cell.get(),
                                 args->wall.get(), margin, flat_top});
  }
  if (name == "sketch_import") {
    const auto args = read_args<SketchImportArgs>(arguments_json, error);
    if (!args) return fail(error);
    return success(SketchImportTool{args->sketch.get(), args->path.get(),
                                    args->format.get().value_or("")});
  }
  if (name == "set_clearance") {
    const auto args = read_args<SetClearanceArgs>(arguments_json, error);
    if (!args) return fail(error);
    return success(SetClearanceTool{args->millimetres.get()});
  }
  if (name == "sketch_mirror") {
    const auto args = read_args<SketchMirrorArgs>(arguments_json, error);
    if (!args) return fail(error);
    if (args->axis.get() != "x" && args->axis.get() != "y")
      return fail("axis must be x or y");
    return success(SketchMirrorTool{args->sketch.get(), args->axis.get()});
  }
  if (name == "sketch_pattern") {
    const auto args = read_args<SketchPatternArgs>(arguments_json, error);
    if (!args) return fail(error);
    if (args->count_x.get() < 1 || args->count_y.get() < 1)
      return fail("pattern counts must be positive");
    return success(SketchPatternTool{
        args->sketch.get(), args->count_x.get(), args->count_y.get(),
        args->step_x.get(), args->step_y.get()});
  }
  if (name == "sketch_fill") {
    const auto args = read_args<SketchFillArgs>(arguments_json, error);
    if (!args) return fail(error);
    const double margin = args->margin.get().value_or(0.0);
    if (!(args->step_x.get() > 0) || !(args->step_y.get() > 0) ||
        !(args->width.get() > 0) || !(args->height.get() > 0) ||
        margin < 0 || args->width.get() >= args->step_x.get() ||
        args->height.get() >= args->step_y.get() ||
        !std::isfinite(margin))
      return fail("invalid diamond fill parameters");
    return success(SketchFillTool{args->sketch.get(), args->step_x.get(),
                                  args->step_y.get(), args->width.get(),
                                  args->height.get(), margin});
  }
  if (name == "solid_helix") {
    const auto args = read_args<HelixArgs>(arguments_json, error);
    if (!args) return fail(error);
    const auto positive = [](double value) {
      return std::isfinite(value) && value > 0;
    };
    const std::string profile = args->profile.get().value_or("");
    const double width = args->width.get().value_or(0);
    const double thickness = args->thickness.get().value_or(0);
    if (!positive(args->radius.get()) || !positive(args->pitch.get()) ||
        !positive(args->height.get()) ||
        (profile.empty() && (!positive(width) || !positive(thickness))))
      return fail("helix dimensions must be positive");
    return success(HelixTool{
        args->radius.get(), args->pitch.get(), args->height.get(), width,
        thickness, args->right_handed.get().value_or(true), profile});
  }
  if (name == "script_import") {
    const auto args = read_args<ScriptImportArgs>(arguments_json, error);
    if (!args) return fail(error);
    const auto& script = args->script.get();
    if (script.empty() || script.size() > kScriptMaxBytes)
      return fail("script is empty or larger than 256 KiB");
    const bool all = args->all.get().value_or(false);
    const int solid = args->solid.get().value_or(0);
    if (all) {
      const int count = args->count.get().value_or(0);
      if (count < 1 || count > 64)
        return fail("script count must be between 1 and 64");
      const auto parsed = parse_script(script);
      if (const auto* failure = std::get_if<ScriptFailure>(&parsed))
        return fail(failure->message);
      return success(ScriptImportTool{script, 0, true, count});
    }
    if (solid < 0) return fail("script solid index must be non-negative");
    const auto parsed = parse_script(script);
    if (const auto* failure = std::get_if<ScriptFailure>(&parsed))
      return fail(failure->message);
    return success(ScriptImportTool{script, solid});
  }
  if (name == "set_parameter") {
    const auto args = read_args<SetParameterArgs>(arguments_json, error);
    if (!args) return fail(error);
    return success(SetParameterTool{args->name.get(), args->expression.get()});
  }
  if (name == "feature_fillet_all") {
    const auto args = read_args<FilletAllArgs>(arguments_json, error);
    if (!args) return fail(error);
    if (!valid_length(args->radius.get()))
      return fail("radius must be a positive length");
    return success(
        FilletAllTool{args->name.get().value_or(""), args->radius.get()});
  }
  if (name == "feature_fillet_edges") {
    const auto args = read_args<FilletEdgesArgs>(arguments_json, error);
    if (!args) return fail(error);
    if (!valid_length(args->radius.get()))
      return fail("radius must be a positive length");
    std::vector<EdgeReference> edges;
    for (const auto& edge : args->edges.get()) {
      if (!valid_edge(edge)) return fail("invalid edge reference");
      edges.push_back(edge);
    }
    return success(FilletEdgesTool{args->name.get().value_or(""),
                                   args->radius.get(), std::move(edges)});
  }
  return fail("unknown tool: " + std::string(name));
}

std::vector<ToolDefinition> tool_definitions() {
  return {
      {"sketch_create", rfl::json::to_schema<PlaneSketchArgs>()},
      {"sketch_create_on_body", rfl::json::to_schema<BodySketchArgs>()},
      {"sketch_rectangle", rfl::json::to_schema<RectangleArgs>()},
      {"sketch_circle", rfl::json::to_schema<CircleArgs>()},
      {"sketch_line", rfl::json::to_schema<LineArgs>()},
      {"sketch_polyline", rfl::json::to_schema<PolylineArgs>()},
      {"sketch_spline", rfl::json::to_schema<SplineArgs>()},
      {"sketch_trace", rfl::json::to_schema<TraceArgs>()},
      {"solid_primitive", rfl::json::to_schema<PrimitiveArgs>()},
      {"solid_mirror", rfl::json::to_schema<MirrorArgs>()},
      {"solid_pattern", rfl::json::to_schema<PatternArgs>()},
      {"sketch_arc", rfl::json::to_schema<ArcArgs>()},
      {"feature_extrude", rfl::json::to_schema<ExtrudeArgs>()},
      {"feature_cut_through", rfl::json::to_schema<CutThroughArgs>()},
      {"feature_cut_depth", rfl::json::to_schema<CutDepthArgs>()},
      {"feature_fillet_all", rfl::json::to_schema<FilletAllArgs>()},
      {"feature_fillet_edges", rfl::json::to_schema<FilletEdgesArgs>()},
      {"set_parameter", rfl::json::to_schema<SetParameterArgs>()},
      {"solid_helix", rfl::json::to_schema<HelixArgs>()},
      {"sketch_pattern", rfl::json::to_schema<SketchPatternArgs>()},
      {"sketch_fill", rfl::json::to_schema<SketchFillArgs>()},
      {"sketch_honeycomb", rfl::json::to_schema<HoneycombArgs>()},
      {"sketch_mirror", rfl::json::to_schema<SketchMirrorArgs>()},
      {"set_clearance", rfl::json::to_schema<SetClearanceArgs>()},
      {"sketch_import", rfl::json::to_schema<SketchImportArgs>()},
      {"feature_text", rfl::json::to_schema<TextArgs>()},
      {"solid_boolean", rfl::json::to_schema<BooleanArgs>()},
      {"script_import", rfl::json::to_schema<ScriptImportArgs>()},
      {"script_revise", rfl::json::to_schema<ScriptImportArgs>()},
  };
}

std::string tool_schema_json() {
  std::string result = "{\"tools\":[";
  bool first = true;
  for (const auto& definition : tool_definitions()) {
    if (!first) result += ',';
    first = false;
    result += "{\"name\":\"" + definition.name +
              "\",\"parameters\":" + definition.parameters_json + "}";
  }
  result += "]}";
  return result;
}

std::string observation_json(const ModelObservation& observation) {
  return rfl::json::write(to_wire(observation));
}

std::string normalize_script_tool(ModelTool& tool,
                                  const ScriptBodyCounter& counter) {
  if (!counter) return {};
  const auto apply = [&](const std::string& script, bool& all, int& count,
                         int& solid) -> std::string {
    const auto counted = counter(script);
    if (!counted.error.empty()) return counted.error;
    if (counted.solids < 1 || counted.solids > kMaxScriptBodies)
      return "script produces " + std::to_string(counted.solids) +
             " solid(s); 1-" + std::to_string(kMaxScriptBodies) +
             " are supported";
    all = true;
    count = counted.solids;
    solid = 0;
    return {};
  };
  if (auto* value = std::get_if<ScriptImportTool>(&tool))
    return apply(value->script, value->all, value->count, value->solid);
  if (auto* value = std::get_if<ScriptReviseTool>(&tool))
    return apply(value->script, value->all, value->count, value->solid);
  return {};
}

AiModelAgent::AiModelAgent(AiProvider& provider, ModelSession& session,
                           GeometryValidator validator, AgentProgress progress)
    : provider_(provider),
      session_(session),
      validator_(std::move(validator)),
      progress_(std::move(progress)) {}

AgentResult AiModelAgent::run(std::string goal, int max_steps,
                              std::vector<std::string> images) {
  AgentResult result;
  std::vector<std::string> feedback;
  std::vector<ProviderMessage> history;
  bool unresolved_failure = false;
  bool completed = false;
  bool validation_sent = false;
  std::string build_text;
  int tool_step = 0;
  for (int step = 0; step < max_steps; ++step) {
    std::vector<std::string> request_images = images;
    if (drawing_provider_) {
      if (auto drawing = drawing_provider_())
        request_images.push_back(std::move(*drawing));
    }
    if (snapshot_provider_) {
      if (auto snapshot = snapshot_provider_())
        request_images.push_back(std::move(*snapshot));
    }
    ProviderRequest request{goal, observation_json(session_.observe(geometry_)),
                            tool_schema_json(), feedback, history,
                            std::move(request_images)};
    if (token_callback_) {
      request.stream_callback = [this](const ProviderStreamEvent& event) {
        token_callback_(event.content, event.reasoning);
      };
    }
    auto response = provider_.complete(request);
    ++result.steps;
    result.text = response.text;
    if (!response.text.empty()) {
      if (!result.notes.empty()) result.notes += "\n\n";
      result.notes += response.text;
    }
    if (!response.reasoning.empty()) {
      if (!result.notes.empty()) result.notes += "\n\n";
      result.notes += "[reasoning]\n" + response.reasoning;
    }
    result.done = response.done;
    if (!response.error.empty()) {
      result.errors.push_back(response.error);
      break;
    }
    for (std::size_t i = 0; i < response.calls.size(); ++i)
      if (response.calls[i].id.empty())
        response.calls[i].id =
            "call_" + std::to_string(step) + "_" + std::to_string(i);
    ProviderMessage assistant{"assistant", response.text, response.calls, {},
                              response.reasoning};
    history.push_back(std::move(assistant));

    bool failed = false;
    for (std::size_t i = 0; i < response.calls.size(); ++i) {
      const auto& call = response.calls[i];
      ++tool_step;
      ToolResultWire tool_result{false, std::nullopt, call.name, {}};
      const auto parsed = parse_tool_call(call.name, call.arguments_json);
      ModelTool tool;
      std::string inventory_error;
      if (parsed.ok) {
        tool = *parsed.tool;
        inventory_error = normalize_script_tool(tool, script_body_counter_);
      }
      if (!parsed.ok) {
        tool_result.error = parsed.error;
        result.errors.push_back(parsed.error);
        feedback.push_back(parsed.error);
        failed = true;
      } else if (!inventory_error.empty()) {
        tool_result.error = inventory_error;
        result.errors.push_back(inventory_error);
        feedback.push_back(inventory_error);
        failed = true;
      } else {
        const ModelSession backup_session = session_;
        const auto backup_geometry = geometry_;
        const auto applied = session_.apply(tool);
        if (!applied.ok) {
          tool_result.error = applied.error;
          result.errors.push_back(applied.error);
          feedback.push_back(applied.error);
          failed = true;
        } else if (validator_) {
          const auto check = validator_(session_.definition());
          if (!check.ok) {
            session_ = backup_session;
            geometry_ = backup_geometry;
            tool_result.error =
                check.error.empty() ? "geometry validation failed" : check.error;
            result.errors.push_back(tool_result.error);
            feedback.push_back(tool_result.error);
            failed = true;
          } else {
            geometry_ = check.observation;
            tool_result.ok = true;
            tool_result.feature = applied.feature;
            tool_result.name = applied.name;
          }
        } else {
          tool_result.ok = true;
          tool_result.feature = applied.feature;
          tool_result.name = applied.name;
        }
      }
      if (progress_) {
        AgentStep step;
        step.step = tool_step;
        step.tool = call.name;
        step.arguments = call.arguments_json;
        step.ok = tool_result.ok;
        step.name = tool_result.name;
        step.error = tool_result.error;
        progress_(step);
      }
      history.push_back(
          {"tool", rfl::json::write(tool_result), {}, call.id, {}});
      if (failed) {
        for (std::size_t j = i + 1; j < response.calls.size(); ++j) {
          const auto& skipped = response.calls[j];
          ++tool_step;
          const ToolResultWire not_run{
              false, std::nullopt, skipped.name,
              "not executed after previous failure"};
          if (progress_) {
            AgentStep step;
            step.step = tool_step;
            step.tool = skipped.name;
            step.arguments = skipped.arguments_json;
            step.ok = false;
            step.error = not_run.error;
            progress_(step);
          }
          history.push_back(
              {"tool", rfl::json::write(not_run), {}, skipped.id, {}});
        }
        break;
      }
    }
    if (failed) unresolved_failure = true;
    else if (!response.calls.empty()) unresolved_failure = false;
    if (!failed && visual_validation_) {
      bool script_step = false;
      for (const auto& call : response.calls)
        script_step = script_step || call.name == "script_import" ||
                      call.name == "script_revise" ||
                      call.name == "solid_helix";
      if (script_step) {
        feedback.clear();
        feedback.push_back(
            "STEP VALIDATION: the last attached image is the current stage. "
            "Check it against the brief and the checklist. If this stage is "
            "correct, continue with the next stage; otherwise fix it with "
            "tools before continuing. Do not rebuild the whole part unless a "
            "defect requires it.");
        continue;
      }
    }
    if (!failed && (response.done || response.calls.empty())) {
      if (visual_validation_ && snapshot_provider_ && !validation_sent) {
        validation_sent = true;
        build_text = result.text;
        feedback.clear();
        feedback.push_back(
            "VALIDATION: the last attached image is a render of the current "
            "model. Compare it with the design brief and the user's "
            "requirements. If it matches, reply with a short DONE and no tool "
            "calls. If it does not, list the defects and fix them with tools; "
            "do not rebuild from scratch.");
        continue;
      }
      if (validation_sent && response.calls.empty() && !build_text.empty())
        result.text = build_text;
      completed = response.done;
      break;
    }
    if (failed && step + 1 >= max_steps) break;
    if (!failed && response.calls.empty() && !response.done)
      feedback.push_back("provider returned no calls and no completion");
  }
  result.step_limit_reached = !completed && result.steps >= max_steps;
  result.observation = session_.observe(geometry_);
  result.ok = result.done && !unresolved_failure &&
              !session_.definition().features.empty() &&
              result.observation.structurally_valid;
  return result;
}

}  // namespace sketchcad
