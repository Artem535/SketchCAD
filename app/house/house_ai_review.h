#pragma once

#include <functional>
#include <QJsonObject>

#include <optional>
#include <string>
#include <vector>

#include "house/house_ai_agent.h"
#include "house/house_ai_types.h"
#include "sketchcad/ai_provider.h"

namespace sketchcad::house_ai {

struct HouseAiReviewRound {
  int round = 0;
  double score = -1.0;
  bool reached_target = false;
  std::string declaration;
  std::string arguments_json;
  std::string snapshot;
  std::string text;
  QJsonObject judge;
  std::vector<std::string> errors;
};

struct HouseAiReviewResult {
  bool ok = false;
  bool reached_target = false;
  int best_round = 0;
  double best_score = -1.0;
  HouseAiState best_state;
  std::string best_text;
  std::string summary;
  std::vector<HouseAiReviewRound> rounds;
  std::string error;
};

// Runs the house agent and an autonomous vision-judge repair loop. Every
// candidate is applied through `apply`; the best candidate is re-applied before
// run() returns. The loop stops at target_score, after max_rounds, or when the
// judge/image is unavailable.
class HouseAiReviewer {
 public:
  using Progress = std::function<void(const std::string&)>;
  using Token = std::function<void(std::string, std::string)>;
  HouseAiReviewer(sketchcad::AiProvider& provider, std::string goal,
                  std::vector<std::string> images,
                  HouseAiAgent::ApplyProvider apply, int target_score = 70,
                  int max_rounds = 3, int judge_samples = 3,
                  Progress progress = {}, Token token = {},
                  std::optional<HouseAiState> initial_state = std::nullopt,
                  std::string initial_snapshot = {});
  HouseAiReviewResult run();

 private:
  sketchcad::AiProvider& provider_;
  std::string goal_;
  std::vector<std::string> images_;
  HouseAiAgent::ApplyProvider apply_;
  int target_score_;
  int max_rounds_;
  int judge_samples_;
  Progress progress_;
  Token token_;
  std::optional<HouseAiState> initial_state_;
  std::string initial_snapshot_;
};

}  // namespace sketchcad::house_ai
