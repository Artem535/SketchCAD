#pragma once

#include <functional>
#include <optional>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "sketchcad/model_builder.h"

namespace sketchcad {

struct ProviderToolCall {
  ProviderToolCall(std::string call_name, std::string arguments,
                   std::string call_id = {})
      : name(std::move(call_name)),
        arguments_json(std::move(arguments)),
        id(std::move(call_id)) {}
  std::string name;
  std::string arguments_json;
  std::string id;
};

struct ProviderMessage {
  std::string role;
  std::string content;
  std::vector<ProviderToolCall> tool_calls;
  std::string tool_call_id;
  // DeepSeek reasoning models require the assistant's reasoning to be
  // replayed with the message; an otherwise empty assistant entry is rejected.
  std::string reasoning;
};

struct ProviderStreamEvent {
  std::string content;
  std::string reasoning;
};
using ProviderStreamCallback = std::function<void(const ProviderStreamEvent&)>;

struct ProviderRequest {
  ProviderRequest(std::string request_goal, std::string observation,
                  std::string schema, std::vector<std::string> request_feedback,
                  std::vector<ProviderMessage> request_history = {},
                  std::vector<std::string> request_images = {})
      : goal(std::move(request_goal)),
        observation_json(std::move(observation)),
        tool_schema_json(std::move(schema)),
        feedback(std::move(request_feedback)),
        history(std::move(request_history)),
        images(std::move(request_images)) {}
  std::string goal;
  std::string observation_json;
  std::string tool_schema_json;
  std::vector<std::string> feedback;
  std::vector<ProviderMessage> history;
  std::vector<std::string> images;
  // Optional request-local system prompt and tool schema. Empty keeps the
  // part-building default so existing callers are unchanged.
  std::string system_prompt;
  // Called for each streamed delta while the request is in flight.
  ProviderStreamCallback stream_callback;
};

struct ProviderResponse {
  std::string text;
  std::vector<ProviderToolCall> calls;
  bool done = false;
  std::string error;
  std::string reasoning;
};

// Provider boundary: no document access, no network in the mock, no commits.
class AiProvider {
 public:
  virtual ~AiProvider() = default;
  virtual ProviderResponse complete(const ProviderRequest& request) = 0;
};

struct ToolParseResult {
  bool ok = false;
  std::string error;
  std::optional<ModelTool> tool;
};

ToolParseResult parse_tool_call(std::string_view name,
                                std::string_view arguments_json);
struct ToolDefinition {
  std::string name;
  std::string parameters_json;
};
std::vector<ToolDefinition> tool_definitions();
std::string tool_schema_json();
std::string observation_json(const ModelObservation& observation);

struct GeometryCheck {
  bool ok = false;
  std::string error;
  std::optional<GeometryObservation> observation;
};
using GeometryValidator = std::function<GeometryCheck(const PartDefinition&)>;

// Counts the solids produced by a script for the AI workflow. The app supplies
// this from the modeling layer so the AI never has to guess solid/count.
struct ScriptBodyCount {
  int solids = 0;
  std::string error;
};
using ScriptBodyCounter = std::function<ScriptBodyCount(const std::string&)>;

struct AgentStep {
  int step = 0;
  std::string tool;
  std::string arguments;
  bool ok = false;
  std::string name;
  std::string error;
};
using AgentProgress = std::function<void(const AgentStep&)>;
// Produces a data URL of the current model preview for the next request.
using SnapshotProvider = std::function<std::optional<std::string>()>;

struct AgentResult {
  bool ok = false;
  bool done = false;
  bool step_limit_reached = false;
  std::string text;
  // All non-empty assistant texts from the run (design brief, validation
  // notes); the GUI shows them as the assistant's reasoning.
  std::string notes;
  std::vector<std::string> errors;
  int steps = 0;
  ModelObservation observation;
};

class AiModelAgent {
 public:
  AiModelAgent(AiProvider& provider, ModelSession& session,
               GeometryValidator validator = {}, AgentProgress progress = {});
  // Called before each provider request; the last image is the current model.
  void set_snapshot_provider(SnapshotProvider provider) {
    snapshot_provider_ = std::move(provider);
  }
  // The dimensioned drawing sheet is attached before the shaded render, so
  // the last image stays the visual-validation render.
  void set_drawing_provider(SnapshotProvider provider) {
    drawing_provider_ = std::move(provider);
  }
  // Seeds geometry for the first request of a chat over an existing part.
  void set_initial_geometry(std::optional<GeometryObservation> geometry) {
    geometry_ = std::move(geometry);
  }
  // Adds one final request with the rendered model attached: the model must
  // either confirm DONE or fix defects with tools before the run is accepted.
  void set_visual_validation(bool enabled) {
    visual_validation_ = enabled;
  }
  // When set, script_import/script_revise always import every solid of the
  // script; the model's solid/all/count fields are ignored.
  void set_script_body_counter(ScriptBodyCounter counter) {
    script_body_counter_ = std::move(counter);
  }
  using TokenCallback = std::function<void(std::string content,
                                           std::string reasoning)>;
  void set_token_callback(TokenCallback callback) {
    token_callback_ = std::move(callback);
  }
  AgentResult run(std::string goal, int max_steps = 16,
                  std::vector<std::string> images = {});

 private:
  AiProvider& provider_;
  ModelSession& session_;
  GeometryValidator validator_;
  AgentProgress progress_;
  SnapshotProvider snapshot_provider_;
  SnapshotProvider drawing_provider_;
  ScriptBodyCounter script_body_counter_;
  bool visual_validation_ = false;
  TokenCallback token_callback_;
  std::optional<GeometryObservation> geometry_;
};

}  // namespace sketchcad
