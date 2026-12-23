#pragma once

#include <optional>
#include <string>

namespace sketchcad::house_ai {

// The agent's working state. Exactly one of the fields is authoritative:
// arguments_json holds the validated plan/facade/objects JSON, declaration
// holds a complete house-decl text that replaces the whole house.
struct HouseAiState {
  std::string arguments_json;
  std::string declaration;
  // Validated set_house_measurements JSON, kept across model revisions.
  std::string measurements_json;
};

// Result of validating and applying a working state in the application.
// snapshot is the latest 3D render used as visual feedback for the model.
struct HouseAiApplyResult {
  bool ok = false;
  std::string error;
  std::optional<std::string> snapshot;
};

}  // namespace sketchcad::house_ai
