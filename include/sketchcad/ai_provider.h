#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "sketchcad/model_builder.h"

namespace sketchcad {

struct ProviderToolCall {
  std::string name;
  std::string arguments_json;
};

struct ProviderRequest {
  std::string goal;
  std::string observation_json;
  std::string tool_schema_json;
  std::vector<std::string> feedback;
};

struct ProviderResponse {
  std::string text;
  std::vector<ProviderToolCall> calls;
  bool done = false;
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
std::string tool_schema_json();
std::string observation_json(const ModelObservation& observation);

struct AgentResult {
  bool ok = false;
  bool done = false;
  std::string text;
  std::vector<std::string> errors;
  int steps = 0;
  ModelObservation observation;
};

class AiModelAgent {
 public:
  AiModelAgent(AiProvider& provider, ModelSession& session);
  AgentResult run(std::string goal, int max_steps = 16);

 private:
  AiProvider& provider_;
  ModelSession& session_;
};

}  // namespace sketchcad
