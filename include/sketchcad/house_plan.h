#pragma once

#include <map>
#include <string>
#include <vector>

#include "sketchcad/ai_provider.h"
#include "sketchcad/facade_layout.h"
#include "sketchcad/house_object_library.h"

namespace sketchcad {

// Tool name and JSON schema for the house facade planner. The OpenAI-compatible
// provider accepts this request-local schema in place of the part-building
// tools (openai_provider.cpp).
constexpr const char* kHousePlanTool = "set_facade_parameters";

bool is_valid_hex_color(const std::string& value);
std::string house_plan_schema_json();
std::string house_plan_system_prompt();
// System prompt for the iterative house agent: all provided tools are
// available from the first step, calls may repeat, and errors are corrected
// from tool feedback instead of a one-shot plan call.
std::string house_agent_system_prompt();

// Builds a provider request for a facade plan from text and optional image
// data URLs. The tool schema is request-local; the provider system prompt is
// replaced by the house planner prompt.
ProviderRequest build_house_plan_request(const std::string& goal,
                                         const std::vector<std::string>& images);

struct HouseWallSpec {
  double x0 = 0.0;
  double y0 = 0.0;
  double x1 = 0.0;
  double y1 = 0.0;
};

struct HouseChimneySpec {
  double x = 0.0;
  double y = 0.0;
  double width = 500.0;
  double depth = 500.0;
  double height = 600.0;
};

struct HouseAccentSpec {
  std::string side = "front";
  std::string finish = "stone";
  std::string color = "#8a8175";
};

struct HousePlinthSpec {
  double height = 500.0;
  double thickness = 80.0;
  std::string color = "#6f6a60";
};

struct HouseTerraceSpec {
  std::string side = "front";
  double offset = 0.0;
  double width = 4000.0;
  double depth = 3000.0;
  double height = 2800.0;
  int columns = 4;
  bool railing = false;
  int steps = 0;
  bool under_roof = false;
};

struct HouseFloorSpec {
  double width = 0.0;
  double depth = 0.0;
  double height = 0.0;
  std::vector<HouseWallSpec> walls;
};

struct HousePlanParse {
  bool ok = false;
  std::string error;
  FacadeParams params;
  // Optional house request from the same tool call. Zero means absent.
  double house_depth = 0.0;
  int floor_count = 0;
  // Optional roof estimate from the photo. Presence matters: absent fields
  // must not overwrite the user's current roof dimensions.
  bool has_roof_height = false;
  double roof_height = 0.0;
  bool has_roof_overhang = false;
  double roof_overhang = 0.0;
  // Optional per-storey rectangular footprints; takes precedence over
  // house_depth/floor_count. Width/depth are outer dimensions in mm.
  std::vector<HouseFloorSpec> floors;
  // Openings per house side (front/right/back/left), in each wall's local
  // coordinates. Filled from openings/openings_right/back/left.
  std::array<std::vector<FacadeOpening>, 4> house_openings;
  std::optional<HouseChimneySpec> chimney;
  std::optional<HouseTerraceSpec> terrace;
  std::optional<HousePlinthSpec> plinth;
  std::optional<HouseAccentSpec> accent;
  bool has_wall_color = false;
  std::string wall_color;
  bool has_roof_color = false;
  std::string roof_color;
  bool has_panel_color = false;
  std::string panel_color;
  bool has_wall_finish = false;
  std::string wall_finish;
  bool has_trim_color = false;
  std::string trim_color;
  bool has_assumptions = false;
  std::vector<std::string> assumptions;
  bool has_roof_type = false;
  std::string roof_type;
  bool has_gutter = false;
  bool gutter = false;
  // Explicit typed plan objects added by the stepwise AI tool.
  std::vector<HousePlanObject> plan_objects;
};

// Parses the set_facade_parameters arguments. Every field is optional; missing
// fields keep the functional defaults. Optional house_depth/floor_count ask
// the controller to build a rectangular house through the plan levels. The
// remaining values are still subject to facade validation when applied.
HousePlanParse parse_house_plan(const std::string& arguments_json);

}  // namespace sketchcad
