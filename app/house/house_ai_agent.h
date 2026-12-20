#pragma once

#include <string>
#include <vector>

#include "sketchcad/ai_provider.h"

namespace sketchcad::house_ai {

struct HouseAiAgentResult {
  bool ok = false;
  bool done = false;
  std::string text;
  std::string arguments_json;
  std::vector<std::string> errors;
  int steps = 0;
};

// Domain agent for the house plan-first loop. The worker owns transport and
// attachments; this class owns the provider loop, tool results, plan images
// and progress.
class HouseAiAgent {
 public:
  HouseAiAgent(sketchcad::AiProvider& provider, std::string goal,
               std::vector<std::string> images,
               sketchcad::AgentProgress progress = {});
  HouseAiAgentResult run(int max_detail_steps = 6);

 private:
  sketchcad::AiProvider& provider_;
  std::string goal_;
  std::vector<std::string> images_;
  sketchcad::AgentProgress progress_;
};

}  // namespace sketchcad::house_ai
