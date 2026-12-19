#pragma once

#include <string>
#include <vector>

#include "sketchcad/ai_provider.h"
#include "sketchcad/facade_layout.h"

namespace sketchcad {

// Tool name and JSON schema for the house facade planner. The OpenAI-compatible
// provider accepts this request-local schema in place of the part-building
// tools (openai_provider.cpp).
constexpr const char* kHousePlanTool = "set_facade_parameters";

std::string house_plan_schema_json();
std::string house_plan_system_prompt();

// Builds a provider request for a facade plan from text and optional image
// data URLs. The tool schema is request-local; the provider system prompt is
// replaced by the house planner prompt.
ProviderRequest build_house_plan_request(const std::string& goal,
                                         const std::vector<std::string>& images);

struct HousePlanParse {
  bool ok = false;
  std::string error;
  FacadeParams params;
};

// Parses the set_facade_parameters arguments. Every field is optional; missing
// fields keep the functional defaults. Values are still subject to
// layout_facade validation when the controller applies the plan.
HousePlanParse parse_house_plan(const std::string& arguments_json);

}  // namespace sketchcad
