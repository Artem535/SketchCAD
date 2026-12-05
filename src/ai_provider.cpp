#include "sketchcad/ai_provider.h"

#include <yyjson.h>

#include <charconv>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>

namespace sketchcad {
namespace {

struct JsonDoc {
  std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> value{
      nullptr, yyjson_doc_free};
};

bool valid_length(double value) {
  return std::isfinite(value) && value > 1e-5 && value <= 1e6;
}

std::string json_number(double value) {
  char buffer[64];
  const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
  if (result.ec != std::errc{}) return "0";
  return std::string(buffer, result.ptr);
}

std::string escape(std::string_view text) {
  std::string result;
  result.reserve(text.size() + 2);
  for (const char c : text) {
    switch (c) {
      case '"': result += "\\\""; break;
      case '\\': result += "\\\\"; break;
      case '\n': result += "\\n"; break;
      case '\r': result += "\\r"; break;
      case '\t': result += "\\t"; break;
      default:
        if (static_cast<unsigned char>(c) < 0x20) {
          char buffer[8];
          std::snprintf(buffer, sizeof(buffer), "\\u%04x",
                        static_cast<unsigned char>(c));
          result += buffer;
        } else {
          result += c;
        }
    }
  }
  return result;
}

ToolParseResult fail(std::string message) {
  return {false, std::move(message), std::nullopt};
}

ToolParseResult success(ModelTool tool) {
  return {true, {}, std::move(tool)};
}

std::optional<std::string> string_value(yyjson_val* object, const char* key,
                                        std::string& error) {
  auto* value = yyjson_obj_get(object, key);
  if (!value || !yyjson_is_str(value)) {
    error = std::string("missing or non-string field: ") + key;
    return std::nullopt;
  }
  return std::string(yyjson_get_str(value), yyjson_get_len(value));
}

std::optional<double> number_value(yyjson_val* object, const char* key,
                                   std::string& error) {
  auto* value = yyjson_obj_get(object, key);
  if (!value || !yyjson_is_num(value)) {
    error = std::string("missing or non-number field: ") + key;
    return std::nullopt;
  }
  const double number = yyjson_get_num(value);
  if (!std::isfinite(number)) {
    error = std::string("non-finite field: ") + key;
    return std::nullopt;
  }
  return number;
}

std::optional<std::string> optional_string(yyjson_val* object, const char* key,
                                           std::string& error) {
  auto* value = yyjson_obj_get(object, key);
  if (!value) return std::string{};
  if (!yyjson_is_str(value)) {
    error = std::string("non-string field: ") + key;
    return std::nullopt;
  }
  return std::string(yyjson_get_str(value), yyjson_get_len(value));
}

std::optional<SketchSupportRef> parse_support(yyjson_val* root,
                                              std::string& error) {
  auto* support = yyjson_obj_get(root, "support");
  if (!support || !yyjson_is_obj(support)) {
    error = "missing or non-object support";
    return std::nullopt;
  }
  const auto kind = string_value(support, "kind", error);
  if (!kind) return std::nullopt;
  if (*kind == "plane") {
    const auto plane = string_value(support, "plane", error);
    if (!plane) return std::nullopt;
    if (*plane == "xy") return SketchSupportRef::plane(SketchPlane::kXy);
    if (*plane == "xz") return SketchSupportRef::plane(SketchPlane::kXz);
    if (*plane == "yz") return SketchSupportRef::plane(SketchPlane::kYz);
    error = "unknown plane";
    return std::nullopt;
  }
  if (*kind == "body") {
    const auto body = string_value(support, "body", error);
    const auto face = string_value(support, "face", error);
    if (!body || !face) return std::nullopt;
    const std::pair<std::string_view, BodyFace> faces[] = {
        {"top", BodyFace::kTop},       {"bottom", BodyFace::kBottom},
        {"front", BodyFace::kFront},   {"back", BodyFace::kBack},
        {"right", BodyFace::kRight},   {"left", BodyFace::kLeft}};
    for (const auto& entry : faces)
      if (*face == entry.first)
        return SketchSupportRef::body_face(*body, entry.second);
    error = "unknown body face";
    return std::nullopt;
  }
  error = "unknown support kind";
  return std::nullopt;
}

std::optional<EdgeReference> parse_edge(yyjson_val* value, std::string& error) {
  if (!value || !yyjson_is_arr(value) || yyjson_arr_size(value) != 6) {
    error = "edge reference must be an array of six numbers";
    return std::nullopt;
  }
  EdgeReference reference{};
  std::size_t index = 0;
  yyjson_val* cell = nullptr;
  yyjson_arr_iter iter = yyjson_arr_iter_with(value);
  while ((cell = yyjson_arr_iter_next(&iter))) {
    if (!yyjson_is_num(cell)) {
      error = "edge reference contains a non-number";
      return std::nullopt;
    }
    reference[index] = yyjson_get_num(cell);
    if (!std::isfinite(reference[index])) {
      error = "edge reference contains a non-finite number";
      return std::nullopt;
    }
    ++index;
  }
  return reference;
}

}  // namespace

ToolParseResult parse_tool_call(std::string_view name,
                                std::string_view arguments_json) {
  JsonDoc document{std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>(
      yyjson_read(arguments_json.data(), arguments_json.size(), 0),
      yyjson_doc_free)};
  if (!document.value) return fail("invalid JSON");
  auto* root = yyjson_doc_get_root(document.value.get());
  if (!root || !yyjson_is_obj(root)) return fail("tool arguments must be an object");
  std::string error;

  if (name == "sketch.create") {
    const auto sketch_name = string_value(root, "name", error);
    if (!sketch_name) return fail(error);
    const auto support = parse_support(root, error);
    if (!support) return fail(error);
    return success(CreateSketchTool{*sketch_name, *support});
  }
  if (name == "sketch.rectangle") {
    const auto sketch = string_value(root, "sketch", error);
    const auto x = number_value(root, "x", error);
    const auto y = number_value(root, "y", error);
    const auto width = number_value(root, "width", error);
    const auto height = number_value(root, "height", error);
    if (!sketch || !x || !y || !width || !height) return fail(error);
    if (!valid_length(*width) || !valid_length(*height))
      return fail("rectangle width and height must be positive lengths");
    return success(AddRectangleTool{*sketch, *x, *y, *width, *height});
  }
  if (name == "sketch.circle") {
    const auto sketch = string_value(root, "sketch", error);
    const auto x = number_value(root, "x", error);
    const auto y = number_value(root, "y", error);
    const auto radius = number_value(root, "radius", error);
    if (!sketch || !x || !y || !radius) return fail(error);
    if (!valid_length(*radius)) return fail("circle radius must be a positive length");
    return success(AddCircleTool{*sketch, *x, *y, *radius});
  }
  if (name == "feature.extrude") {
    const auto sketch = string_value(root, "sketch", error);
    const auto height = number_value(root, "height", error);
    const auto feature_name = optional_string(root, "name", error);
    if (!sketch || !height || !feature_name) return fail(error);
    if (!valid_length(*height)) return fail("height must be a positive length");
    return success(ExtrudeTool{*sketch, *feature_name, *height});
  }
  if (name == "feature.cut_through") {
    const auto sketch = string_value(root, "sketch", error);
    const auto feature_name = optional_string(root, "name", error);
    if (!sketch || !feature_name) return fail(error);
    return success(CutThroughTool{*sketch, *feature_name});
  }
  if (name == "feature.cut_depth") {
    const auto sketch = string_value(root, "sketch", error);
    const auto depth = number_value(root, "depth", error);
    const auto feature_name = optional_string(root, "name", error);
    if (!sketch || !depth || !feature_name) return fail(error);
    if (!valid_length(*depth)) return fail("depth must be a positive length");
    return success(CutDepthTool{*sketch, *feature_name, *depth});
  }
  if (name == "feature.fillet_all") {
    const auto radius = number_value(root, "radius", error);
    const auto feature_name = optional_string(root, "name", error);
    if (!radius || !feature_name) return fail(error);
    if (!valid_length(*radius)) return fail("radius must be a positive length");
    return success(FilletAllTool{*feature_name, *radius});
  }
  if (name == "feature.fillet_edges") {
    const auto radius = number_value(root, "radius", error);
    const auto feature_name = optional_string(root, "name", error);
    auto* edges = yyjson_obj_get(root, "edges");
    if (!radius || !feature_name) return fail(error);
    if (!edges || !yyjson_is_arr(edges)) return fail("edges must be an array");
    if (!valid_length(*radius)) return fail("radius must be a positive length");
    std::vector<EdgeReference> references;
    std::size_t index = 0, count = 0;
    yyjson_val* edge = nullptr;
    yyjson_arr_foreach(edges, index, count, edge) {
      const auto reference = parse_edge(edge, error);
      if (!reference) return fail(error);
      references.push_back(*reference);
    }
    return success(FilletEdgesTool{*feature_name, *radius, references});
  }
  return fail("unknown tool: " + std::string(name));
}

std::string tool_schema_json() {
  std::string result = "{\"tools\":[";
  bool first = true;
  for (const auto& tool : model_tool_schema()) {
    if (!first) result += ',';
    first = false;
    result += "{\"name\":\"" + escape(tool.name) + "\",\"required\":[";
    bool first_argument = true;
    for (const auto& argument : tool.required_arguments) {
      if (!first_argument) result += ',';
      first_argument = false;
      result += "\"" + escape(argument) + "\"";
    }
    result += "]}";
  }
  result += "]}";
  return result;
}

std::string observation_json(const ModelObservation& observation) {
  std::string result = "{\"structurally_valid\":";
  result += observation.structurally_valid ? "true" : "false";
  result += ",\"features\":[";
  bool first = true;
  for (const auto& feature : observation.features) {
    if (!first) result += ',';
    first = false;
    result += "{\"id\":" + std::to_string(feature.id) + ",\"name\":\"" +
              escape(feature.name) + "\",\"kind\":\"" + escape(feature.kind) +
              "\",\"support\":\"" + escape(feature.support) + "\",\"parameters\":{";
    bool first_parameter = true;
    for (const auto& [key, value] : feature.parameters) {
      if (!first_parameter) result += ',';
      first_parameter = false;
      result += "\"" + escape(key) + "\":" + json_number(value);
    }
    result += "}}";
  }
  result += "],\"sketches\":[";
  first = true;
  for (const auto& sketch : observation.sketches) {
    if (!first) result += ',';
    first = false;
    result += "{\"id\":" + std::to_string(sketch.id) + ",\"name\":\"" +
              escape(sketch.name) + "\",\"entities\":" +
              std::to_string(sketch.entities) + ",\"constraints\":" +
              std::to_string(sketch.constraints) + ",\"dof\":" +
              std::to_string(sketch.dof) + ",\"solved\":" +
              (sketch.solved ? "true" : "false") + ",\"profile_ready\":" +
              (sketch.profile_ready ? "true" : "false") + ",\"profiles\":" +
              std::to_string(sketch.profiles) + "}";
  }
  result += "]";
  if (observation.tip) result += ",\"tip\":" + std::to_string(*observation.tip);
  if (observation.geometry) {
    result += ",\"geometry\":{\"volume\":" +
              json_number(observation.geometry->volume) + ",\"solids\":" +
              std::to_string(observation.geometry->solids) + ",\"bounds\":[";
    for (std::size_t i = 0; i < 6; ++i) {
      if (i) result += ',';
      result += json_number(observation.geometry->bounds[i]);
    }
    result += "]}";
  }
  result += "}";
  return result;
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
