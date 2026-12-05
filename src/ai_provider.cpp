#include "sketchcad/ai_provider.h"

#include <rfl/json.hpp>

#include <array>
#include <cmath>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace sketchcad {
namespace {

bool valid_length(double value) {
  return std::isfinite(value) && value > 1e-5 && value <= 1e6;
}

// Wire structs are the structured-output contract. reflect-cpp generates the
// JSON schema and parses tool arguments; the domain ModelTool is built only
// after the wire value passed type/range checks.
struct SupportArgs {
  rfl::Field<"kind", std::string> kind;
  rfl::Field<"plane", std::optional<std::string>> plane;
  rfl::Field<"body", std::optional<std::string>> body;
  rfl::Field<"face", std::optional<std::string>> face;
};

struct CreateSketchArgs {
  rfl::Field<"name", std::string> name;
  rfl::Field<"support", SupportArgs> support;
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

struct ExtrudeArgs {
  rfl::Field<"sketch", std::string> sketch;
  rfl::Field<"height", double> height;
  rfl::Field<"name", std::optional<std::string>> name;
};

struct CutThroughArgs {
  rfl::Field<"sketch", std::string> sketch;
  rfl::Field<"name", std::optional<std::string>> name;
};

struct CutDepthArgs {
  rfl::Field<"sketch", std::string> sketch;
  rfl::Field<"depth", double> depth;
  rfl::Field<"name", std::optional<std::string>> name;
};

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
};

struct WireGeometry {
  double volume;
  std::array<double, 6> bounds;
  int solids;
};

struct WireObservation {
  bool structurally_valid;
  std::vector<WireFeature> features;
  std::vector<WireSketch> sketches;
  std::optional<uint64_t> tip;
  std::optional<WireGeometry> geometry;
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

std::optional<SketchSupportRef> parse_support(const SupportArgs& support,
                                              std::string& error) {
  const auto kind = support.kind.get();
  if (kind == "plane") {
    if (!support.plane.get()) {
      error = "plane support requires a plane";
      return std::nullopt;
    }
    const auto& plane = *support.plane.get();
    if (plane == "xy") return SketchSupportRef::plane(SketchPlane::kXy);
    if (plane == "xz") return SketchSupportRef::plane(SketchPlane::kXz);
    if (plane == "yz") return SketchSupportRef::plane(SketchPlane::kYz);
    error = "unknown plane";
    return std::nullopt;
  }
  if (kind == "body") {
    if (!support.body.get() || !support.face.get()) {
      error = "body support requires body and face";
      return std::nullopt;
    }
    const std::pair<std::string_view, BodyFace> faces[] = {
        {"top", BodyFace::kTop},       {"bottom", BodyFace::kBottom},
        {"front", BodyFace::kFront},   {"back", BodyFace::kBack},
        {"right", BodyFace::kRight},   {"left", BodyFace::kLeft}};
    for (const auto& entry : faces)
      if (*support.face.get() == entry.first)
        return SketchSupportRef::body_face(*support.body.get(), entry.second);
    error = "unknown body face";
    return std::nullopt;
  }
  error = "unknown support kind";
  return std::nullopt;
}

bool valid_edge(const EdgeArray& edge) {
  for (const double value : edge)
    if (!std::isfinite(value) || value < 0 || value > 1) return false;
  return true;
}

WireObservation to_wire(const ModelObservation& observation) {
  WireObservation wire;
  wire.structurally_valid = observation.structurally_valid;
  for (const auto& feature : observation.features) {
    wire.features.push_back({feature.id, feature.name, feature.kind,
                             feature.support, feature.parameters});
  }
  for (const auto& sketch : observation.sketches) {
    wire.sketches.push_back({sketch.id, sketch.name, sketch.entities,
                             sketch.constraints, sketch.dof, sketch.solved,
                             sketch.profile_ready, sketch.profiles});
  }
  wire.tip = observation.tip;
  if (observation.geometry)
    wire.geometry = WireGeometry{observation.geometry->volume,
                                 observation.geometry->bounds,
                                 observation.geometry->solids};
  return wire;
}

}  // namespace

ToolParseResult parse_tool_call(std::string_view name,
                                std::string_view arguments_json) {
  std::string error;
  if (name == "sketch.create") {
    const auto args = read_args<CreateSketchArgs>(arguments_json, error);
    if (!args) return fail(error);
    const auto support = parse_support(args->support.get(), error);
    if (!support) return fail(error);
    return success(CreateSketchTool{args->name.get(), *support});
  }
  if (name == "sketch.rectangle") {
    const auto args = read_args<RectangleArgs>(arguments_json, error);
    if (!args) return fail(error);
    if (!valid_length(args->width.get()) || !valid_length(args->height.get()))
      return fail("rectangle width and height must be positive lengths");
    return success(AddRectangleTool{args->sketch.get(), args->x.get(),
                                    args->y.get(), args->width.get(),
                                    args->height.get()});
  }
  if (name == "sketch.circle") {
    const auto args = read_args<CircleArgs>(arguments_json, error);
    if (!args) return fail(error);
    if (!valid_length(args->radius.get()))
      return fail("circle radius must be a positive length");
    return success(AddCircleTool{args->sketch.get(), args->x.get(),
                                 args->y.get(), args->radius.get()});
  }
  if (name == "feature.extrude") {
    const auto args = read_args<ExtrudeArgs>(arguments_json, error);
    if (!args) return fail(error);
    if (!valid_length(args->height.get()))
      return fail("height must be a positive length");
    return success(ExtrudeTool{args->sketch.get(), args->name.get().value_or(""),
                               args->height.get()});
  }
  if (name == "feature.cut_through") {
    const auto args = read_args<CutThroughArgs>(arguments_json, error);
    if (!args) return fail(error);
    return success(
        CutThroughTool{args->sketch.get(), args->name.get().value_or("")});
  }
  if (name == "feature.cut_depth") {
    const auto args = read_args<CutDepthArgs>(arguments_json, error);
    if (!args) return fail(error);
    if (!valid_length(args->depth.get()))
      return fail("depth must be a positive length");
    return success(CutDepthTool{args->sketch.get(), args->name.get().value_or(""),
                                args->depth.get()});
  }
  if (name == "feature.fillet_all") {
    const auto args = read_args<FilletAllArgs>(arguments_json, error);
    if (!args) return fail(error);
    if (!valid_length(args->radius.get()))
      return fail("radius must be a positive length");
    return success(
        FilletAllTool{args->name.get().value_or(""), args->radius.get()});
  }
  if (name == "feature.fillet_edges") {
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

std::string tool_schema_json() {
  const auto entry = [](std::string_view name, std::string schema) {
    return "{\"name\":\"" + std::string(name) + "\",\"parameters\":" +
           std::move(schema) + "}";
  };
  const std::array<std::string, 8> entries = {
      entry("sketch.create", rfl::json::to_schema<CreateSketchArgs>()),
      entry("sketch.rectangle", rfl::json::to_schema<RectangleArgs>()),
      entry("sketch.circle", rfl::json::to_schema<CircleArgs>()),
      entry("feature.extrude", rfl::json::to_schema<ExtrudeArgs>()),
      entry("feature.cut_through", rfl::json::to_schema<CutThroughArgs>()),
      entry("feature.cut_depth", rfl::json::to_schema<CutDepthArgs>()),
      entry("feature.fillet_all", rfl::json::to_schema<FilletAllArgs>()),
      entry("feature.fillet_edges", rfl::json::to_schema<FilletEdgesArgs>()),
  };
  std::string result = "{\"tools\":[";
  for (std::size_t i = 0; i < entries.size(); ++i) {
    if (i) result += ',';
    result += entries[i];
  }
  result += "]}";
  return result;
}

std::string observation_json(const ModelObservation& observation) {
  return rfl::json::write(to_wire(observation));
}

AiModelAgent::AiModelAgent(AiProvider& provider, ModelSession& session)
    : provider_(provider), session_(session) {}

AgentResult AiModelAgent::run(std::string goal, int max_steps) {
  AgentResult result;
  std::vector<std::string> feedback;
  for (int step = 0; step < max_steps; ++step) {
    ProviderRequest request{goal, observation_json(session_.observe()),
                            tool_schema_json(), feedback};
    auto response = provider_.complete(request);
    ++result.steps;
    result.text = response.text;
    result.done = response.done;
    bool failed = false;
    for (const auto& call : response.calls) {
      const auto parsed = parse_tool_call(call.name, call.arguments_json);
      if (!parsed.ok) {
        result.errors.push_back(parsed.error);
        feedback.push_back(parsed.error);
        failed = true;
        break;
      }
      const auto applied = session_.apply(*parsed.tool);
      if (!applied.ok) {
        result.errors.push_back(applied.error);
        feedback.push_back(applied.error);
        failed = true;
        break;
      }
    }
    if (!failed && (response.done || response.calls.empty())) break;
    if (failed && step + 1 >= max_steps) break;
    if (!failed && response.calls.empty() && !response.done)
      feedback.push_back("provider returned no calls and no completion");
  }
  result.observation = session_.observe();
  result.ok = result.done && !session_.definition().features.empty() &&
              result.observation.structurally_valid;
  return result;
}

}  // namespace sketchcad
