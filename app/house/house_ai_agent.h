#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "sketchcad/ai_provider.h"

namespace sketchcad::house_ai {

struct HouseAiAgentResult {
  bool ok = false;
  bool done = false;
  std::string text;
  std::string arguments_json;
  // Complete house-decl text when the model chose set_house_declaration.
  std::string declaration;
  std::vector<std::string> errors;
  int steps = 0;
};

// Domain agent for the house plan-first loop. The worker owns transport and
// attachments; this class owns the provider loop, tool results, plan images
// and progress.
class HouseAiAgent {
 public:
  using TokenCallback =
      std::function<void(std::string content, std::string reasoning)>;
  using SnapshotProvider = std::function<std::optional<std::string>(
      const std::string& plan_json)>;
  HouseAiAgent(sketchcad::AiProvider& provider, std::string goal,
               std::vector<std::string> images,
               sketchcad::AgentProgress progress = {},
               TokenCallback token_callback = {});
  void set_snapshot_provider(SnapshotProvider provider) {
    snapshot_provider_ = std::move(provider);
  }
  HouseAiAgentResult run(int max_detail_steps = 6);

 private:
  sketchcad::AiProvider& provider_;
  std::string goal_;
  std::vector<std::string> images_;
  sketchcad::AgentProgress progress_;
  TokenCallback token_callback_;
  SnapshotProvider snapshot_provider_;
};

}  // namespace sketchcad::house_ai
