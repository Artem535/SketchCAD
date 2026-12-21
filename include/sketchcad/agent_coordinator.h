#pragma once

#include <functional>
#include <string>
#include <vector>

#include "sketchcad/ai_provider.h"

namespace sketchcad {

struct CoordinatorDelegateResult {
  bool ok = false;
  bool preview_pending = false;
  std::string summary;
  std::string error;
};

using CoordinatorWorkspaceFn =
    std::function<bool(const std::string& workspace, std::string* error)>;
using CoordinatorDelegateFn = std::function<CoordinatorDelegateResult(
    const std::string& goal, const std::vector<std::string>& images)>;
using CoordinatorObservationFn = std::function<std::string()>;
using CoordinatorMaterialsFn = std::function<bool(
    const std::string& slot, const std::string& material_id,
    std::string* error)>;
using CoordinatorPhotoFn = std::function<bool(
    int width, int height, int samples, std::string* error)>;
using CoordinatorTokenCallback =
    std::function<void(std::string content, std::string reasoning)>;

struct CoordinatorResult {
  bool ok = false;
  bool done = false;
  bool step_limit_reached = false;
  std::string text;
  std::vector<std::string> errors;
  int steps = 0;
};

// Application-level coordinator. It only has high-level workspace/delegation
// tools; house and part agents keep their own prompts and tool schemas.
class AgentCoordinator {
 public:
  AgentCoordinator(AiProvider& provider, std::string goal,
                   std::vector<std::string> images,
                   CoordinatorWorkspaceFn workspace,
                   CoordinatorDelegateFn house,
                   CoordinatorDelegateFn part,
                   CoordinatorObservationFn observation = {},
                   AgentProgress progress = {});
  CoordinatorResult run(int max_steps = 8);
  void set_history(std::vector<ProviderMessage> history) {
    history_ = std::move(history);
  }
  void set_materials_provider(CoordinatorMaterialsFn provider) {
    materials_ = std::move(provider);
  }
  void set_photo_provider(CoordinatorPhotoFn provider) {
    photo_ = std::move(provider);
  }
  void set_token_callback(CoordinatorTokenCallback callback) {
    token_callback_ = std::move(callback);
  }
  static std::string system_prompt();
  static std::string tool_schema_json();

 private:
  AiProvider& provider_;
  std::string goal_;
  std::vector<std::string> images_;
  CoordinatorWorkspaceFn workspace_;
  CoordinatorDelegateFn house_;
  CoordinatorDelegateFn part_;
  CoordinatorObservationFn observation_;
  AgentProgress progress_;
  CoordinatorMaterialsFn materials_;
  CoordinatorPhotoFn photo_;
  CoordinatorTokenCallback token_callback_;
  std::vector<ProviderMessage> history_;
};

}  // namespace sketchcad
