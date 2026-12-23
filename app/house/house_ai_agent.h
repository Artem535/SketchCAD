#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "house/house_ai_types.h"
#include "sketchcad/ai_provider.h"

namespace sketchcad::house_ai {

struct HouseAiAgentResult {
  bool ok = false;
  bool done = false;
  bool step_limit_reached = false;
  std::string text;
  std::string arguments_json;
  // Complete house-decl text when the model chose set_house_declaration.
  std::string declaration;
  // Last validated measurement brief used for the generated house.
  std::string measurements_json;
  std::vector<std::string> errors;
  int steps = 0;
};

// Domain agent for the house tool loop. The worker owns transport and
// attachments; this class owns the provider loop, working state, tool results,
// plan images, snapshots and progress.
class HouseAiAgent {
 public:
  using TokenCallback =
      std::function<void(std::string content, std::string reasoning)>;
  // Applies and validates a candidate working state in the application. An
  // empty error means the state was accepted; snapshot is the latest render.
  using ApplyProvider =
      std::function<HouseAiApplyResult(const HouseAiState& state)>;
  HouseAiAgent(sketchcad::AiProvider& provider, std::string goal,
               std::vector<std::string> images,
               sketchcad::AgentProgress progress = {},
               TokenCallback token_callback = {});
  void set_apply_provider(ApplyProvider provider) {
    apply_provider_ = std::move(provider);
  }
  // Starts a run from a previously accepted state (for iterative repair).
  void set_initial_state(HouseAiState state) {
    initial_state_ = std::move(state);
  }
  HouseAiAgentResult run(int max_steps = 60);

 private:
  sketchcad::AiProvider& provider_;
  std::string goal_;
  std::vector<std::string> images_;
  sketchcad::AgentProgress progress_;
  TokenCallback token_callback_;
  ApplyProvider apply_provider_;
  HouseAiState initial_state_;
};

}  // namespace sketchcad::house_ai
