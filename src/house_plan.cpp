#include "sketchcad/house_plan.h"

#include <rfl/json.hpp>

#include <optional>
#include <string>
#include <vector>

namespace sketchcad {
namespace house_plan_detail {

struct OpeningWire {
  rfl::Field<"x", std::optional<double>> x;
  rfl::Field<"y", std::optional<double>> y;
  rfl::Field<"width", std::optional<double>> width;
  rfl::Field<"height", std::optional<double>> height;
};

struct ArgsWire {
  rfl::Field<"wall_width", std::optional<double>> wall_width;
  rfl::Field<"wall_height", std::optional<double>> wall_height;
  rfl::Field<"wall_thickness", std::optional<double>> wall_thickness;
  rfl::Field<"batten_width", std::optional<double>> batten_width;
  rfl::Field<"batten_depth", std::optional<double>> batten_depth;
  rfl::Field<"max_batten_step", std::optional<double>> max_batten_step;
  rfl::Field<"bottom_gap", std::optional<double>> bottom_gap;
  rfl::Field<"vent_gap", std::optional<double>> vent_gap;
  rfl::Field<"panel_length", std::optional<double>> panel_length;
  rfl::Field<"panel_height", std::optional<double>> panel_height;
  rfl::Field<"panel_thickness", std::optional<double>> panel_thickness;
  rfl::Field<"row_offset", std::optional<double>> row_offset;
  rfl::Field<"corner_width", std::optional<double>> corner_width;
  rfl::Field<"corner_thickness", std::optional<double>> corner_thickness;
  rfl::Field<"expansion_gap", std::optional<double>> expansion_gap;
  rfl::Field<"j_profile_size", std::optional<double>> j_profile_size;
  rfl::Field<"j_profile_thickness", std::optional<double>> j_profile_thickness;
  rfl::Field<"drip_cap_depth", std::optional<double>> drip_cap_depth;
  rfl::Field<"drip_cap_height", std::optional<double>> drip_cap_height;
  rfl::Field<"framing_width", std::optional<double>> framing_width;
  rfl::Field<"openings", std::optional<std::vector<OpeningWire>>> openings;
  rfl::Field<"openings_right", std::optional<std::vector<OpeningWire>>> openings_right;
  rfl::Field<"openings_back", std::optional<std::vector<OpeningWire>>> openings_back;
  rfl::Field<"openings_left", std::optional<std::vector<OpeningWire>>> openings_left;
  rfl::Field<"house_depth", std::optional<double>> house_depth;
  rfl::Field<"floor_count", std::optional<int>> floor_count;
  rfl::Field<"roof_height", std::optional<double>> roof_height;
  rfl::Field<"roof_overhang", std::optional<double>> roof_overhang;
  struct ChimneyWire {
    double x;
    double y;
    double width;
    double depth;
    double height;
  };
  rfl::Field<"chimney", std::optional<ChimneyWire>> chimney;
  struct AccentWire {
    std::string side;
    std::string finish;
    std::string color;
  };
  struct PlinthWire {
    double height;
    double thickness;
    std::string color;
  };
  struct TerraceWire {
    std::string side;
    double offset;
    double width;
    double depth;
    double height;
    int columns;
    std::optional<bool> railing;
    std::optional<int> steps;
    std::optional<bool> under_roof;
  };
  rfl::Field<"terrace", std::optional<TerraceWire>> terrace;
  rfl::Field<"plinth", std::optional<PlinthWire>> plinth;
  rfl::Field<"accent", std::optional<AccentWire>> accent;
  rfl::Field<"wall_color", std::optional<std::string>> wall_color;
  rfl::Field<"roof_color", std::optional<std::string>> roof_color;
  rfl::Field<"panel_color", std::optional<std::string>> panel_color;
  rfl::Field<"wall_finish", std::optional<std::string>> wall_finish;
  rfl::Field<"trim_color", std::optional<std::string>> trim_color;
  rfl::Field<"assumptions", std::optional<std::vector<std::string>>> assumptions;
  rfl::Field<"roof_type", std::optional<std::string>> roof_type;
  rfl::Field<"gutter", std::optional<bool>> gutter;
  struct WallWire {
    double x0;
    double y0;
    double x1;
    double y1;
  };
  struct FloorWire {
    double width;
    double depth;
    double height;
    std::optional<std::vector<WallWire>> walls;
  };
  struct PlanObjectWire {
    std::string type_id;
    int wall = -1;
    std::optional<double> offset;
    std::optional<double> width;
    std::optional<double> height;
    std::optional<double> sill;
    std::optional<double> x;
    std::optional<double> y;
    std::optional<double> depth;
    std::optional<std::string> label;
    std::optional<std::string> script;
  };
  rfl::Field<"floors", std::optional<std::vector<FloorWire>>> floors;
  rfl::Field<"plan_objects", std::optional<std::vector<PlanObjectWire>>> plan_objects;
};

void assign_field(const std::optional<double>& value, double& target) {
  if (value) target = *value;
}

}  // namespace house_plan_detail

bool is_valid_hex_color(const std::string& value) {
  if (value.size() != 7 || value[0] != '#') return false;
  for (std::size_t i = 1; i < value.size(); ++i) {
    const char c = value[i];
    const bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
                     (c >= 'A' && c <= 'F');
    if (!hex) return false;
  }
  return true;
}

std::string house_plan_schema_json() {
  return R"({"tools":[{"name":"set_facade_parameters","parameters":{"type":"object","properties":{)"
         R"("wall_width":{"type":"number","description":"Wall width in mm"},"wall_height":{"type":"number","description":"Wall height in mm"},"wall_thickness":{"type":"number"},"batten_width":{"type":"number"},"batten_depth":{"type":"number"},"max_batten_step":{"type":"number","description":"Batten axis step, at most 400 mm"},"bottom_gap":{"type":"number","description":"At least 30 mm from the ground"},"vent_gap":{"type":"number","description":"At least 50 mm"},"panel_length":{"type":"number"},"panel_height":{"type":"number"},"panel_thickness":{"type":"number"},"row_offset":{"type":"number"},"corner_width":{"type":"number"},"corner_thickness":{"type":"number"},"expansion_gap":{"type":"number","description":"6-10 mm"},"j_profile_size":{"type":"number"},"j_profile_thickness":{"type":"number"},"drip_cap_depth":{"type":"number"},"drip_cap_height":{"type":"number"},"framing_width":{"type":"number","description":"100-150 mm around openings"},"openings":{"type":"array","items":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"},"width":{"type":"number"},"height":{"type":"number"}},"required":["x","y","width","height"],"additionalProperties":false}},"openings_right":{"type":"array","items":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"},"width":{"type":"number"},"height":{"type":"number"}},"required":["x","y","width","height"],"additionalProperties":false}},"openings_back":{"type":"array","items":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"},"width":{"type":"number"},"height":{"type":"number"}},"required":["x","y","width","height"],"additionalProperties":false}},"openings_left":{"type":"array","items":{"type":"object","properties":{"x":{"type":"number"},"y":{"type":"number"},"width":{"type":"number"},"height":{"type":"number"}},"required":["x","y","width","height"],"additionalProperties":false}},"house_depth":{"type":"number","description":"Overall house footprint depth in mm; omit for a flat wall"},"floor_count":{"type":"integer","description":"Number of identical rectangular floors, 1-10; requires house_depth"},"roof_height":{"type":"number","description":"Estimated roof ridge rise above the eave in mm for a single-storey house; omit if not visible"},"roof_overhang":{"type":"number","description":"Estimated roof eave overhang in mm"},"chimney":{"type":"object","description":"Optional visible chimney: centre x/y in plan mm, width/depth in mm, height of the top above the ridge in mm","properties":{"x":{"type":"number"},"y":{"type":"number"},"width":{"type":"number"},"depth":{"type":"number"},"height":{"type":"number"}},"required":["x","y","width","depth","height"],"additionalProperties":false},"terrace":{"type":"object","description":"Optional covered terrace: side, offset from the left end of that wall, width along the wall, depth outward, canopy top above the floor, columns 2 or 4","properties":{"side":{"type":"string","enum":["front","right","back","left"]},"offset":{"type":"number"},"width":{"type":"number"},"depth":{"type":"number"},"height":{"type":"number"},"columns":{"type":"integer","minimum":2,"maximum":4},"railing":{"type":"boolean","description":"Visible terrace railing; default false"},"steps":{"type":"integer","minimum":0,"maximum":3,"description":"Steps down from the terrace; default 0"},"under_roof":{"type":"boolean","description":"True if the terrace is under the main roof; default false"}},"required":["side","offset","width","depth","height","columns"],"additionalProperties":false},"plinth":{"type":"object","description":"Optional base plinth around the house; height and thickness in mm, colour #RRGGBB","properties":{"height":{"type":"number"},"thickness":{"type":"number"},"color":{"type":"string"}},"required":["height","thickness","color"],"additionalProperties":false},"accent":{"type":"object","description":"Optional accent cladding on one exterior wall","properties":{"side":{"type":"string","enum":["front","right","back","left"]},"finish":{"type":"string","enum":["panels","plaster","brick","stone","wood"]},"color":{"type":"string"}},"required":["side","finish","color"],"additionalProperties":false},"wall_color":{"type":"string","description":"Estimated wall colour #RRGGBB; omit if not clear"},"roof_color":{"type":"string","description":"Estimated roof colour #RRGGBB; omit if not clear"},"panel_color":{"type":"string","description":"Estimated facade panel colour #RRGGBB; omit if not clear"},"wall_finish":{"type":"string","enum":["panels","plaster","brick","stone","wood"],"description":"Estimated wall finish; omit if unclear"},"trim_color":{"type":"string","description":"Estimated colour of fascia and gutters #RRGGBB; omit if unclear"},"assumptions":{"type":"array","maxItems":16,"items":{"type":"string","maxLength":500},"description":"Explicit assumptions for hidden sides, depths and unreadable details; one short sentence per item"},"roof_type":{"type":"string","enum":["hip","gable"],"description":"Visible roof form: hip (four slopes) or gable (two slopes and triangular gable ends); omit if unclear"},"gutter":{"type":"boolean","description":"True if gutters/downspouts are clearly visible; otherwise omit"},"floors":{"type":"array","description":"Optional per-storey footprints; overrides house_depth/floor_count","items":{"type":"object","properties":{"width":{"type":"number"},"depth":{"type":"number"},"height":{"type":"number"},"walls":{"type":"array","description":"Optional wall centerlines in mm; include the continuous outer rectangle and interior partitions","items":{"type":"object","properties":{"x0":{"type":"number"},"y0":{"type":"number"},"x1":{"type":"number"},"y1":{"type":"number"}},"required":["x0","y0","x1","y1"],"additionalProperties":false}}},"required":["width","depth","height"],"additionalProperties":false}}},"required":[],"additionalProperties":false}}]})";
}

namespace {

std::string house_plan_prompt(bool iterative) {
  std::string prompt;
  if (iterative) {
    prompt =
        "You are SketchCAD's facade planner and house-plan reader. You receive "
        "a photo and/or a text request for a hinged facade or a small house. "
        "Build the house step by step by calling the provided tools; start "
        "with set_facade_parameters when you need to set or change the plan. "
        "All dimensions are millimetres, X runs along the wall from the "
        "left edge, Y runs up from the ground and openings are rectangular "
        "holes in that wall plane.";
  } else {
    prompt =
        "You are SketchCAD's facade planner and house-plan reader. You receive "
        "a photo and/or a text request for a hinged facade or a small house, "
        "and you call the set_facade_parameters tool exactly once with the best "
        "plan. All dimensions are millimetres, X runs along the wall from the "
        "left edge, Y runs up from the ground and openings are rectangular "
        "holes in that wall plane.";
  }
  prompt +=
        " If the request or drawing clearly shows a "
        "rectangular house, set wall_width (overall house width), house_depth "
        "(overall house depth) and floor_count (identical rectangular floors); "
        "when the drawing shows storeys with different rectangular footprints, "
        "set floors to an array of {width, depth, height}; when the drawing "
        "shows interior partitions, add walls as line segments "
        "{x0,y0,x1,y1} in mm (a continuous outer rectangle plus interior "
        "partitions; door gaps are allowed); keep the outer outline "
        "rectangular. Otherwise omit house_depth, floor_count and floors for "
        "a flat wall. Use the mounting instruction "
        "limits: batten axis step at most 400 mm, bottom gap at least 30 mm, "
        "ventilated gap at least 50 mm, wooden battens at least 45x45 mm, "
        "expansion gaps 6-10 mm, framing battens 100-150 mm around openings. "
        "A 6000 x 3000 mm wall is the default when the photo gives no reliable "
        "scale. Read windows and doors from the photo as openings; if there "
        "are none, pass an empty openings array. For a single-storey house "
        "openings describe the front wall; use openings_right, openings_back "
        "and openings_left for the other exterior walls when visible. For a "
        "multi-storey house omit openings. For a single-storey house with a "
        "visible pitched roof, estimate roof_height (ridge rise above the "
        "eave) and roof_overhang in millimetres and pass them as roof_height/"
        "roof_overhang; if the roof is not visible or the house is not "
        "single-storey, omit them. If a chimney is clearly visible on a "
        "single-storey house, add chimney {x, y, width, depth, height}: x/y "
        "are its centre in plan millimetres, width/depth its footprint, and "
        "height the top above the roof ridge; otherwise omit it. If a covered "
        "terrace/porch is clearly visible on a single-storey house, add "
        "terrace {side, offset, width, depth, height, columns}: side is "
        "front/right/back/left, offset from the left end of that wall, width "
        "along it, depth outward, height to the canopy top above the floor, "
        "columns 2 or 4; if a railing or steps are visible add railing:true "
        "and steps 0-3; if the terrace is under the main roof set "
        "under_roof:true; otherwise omit them. If a base plinth is visible, add "
        "plinth {height, thickness, color #RRGGBB}. If one wall has a clearly "
        "different accent finish, add accent {side, finish, color}. If the photo clearly shows the "
        "finish colours, pass wall_color, roof_color and panel_color as "
        "#RRGGBB; otherwise omit them. If the wall finish is clear, set "
        "wall_finish to one of panels/plaster/brick/stone/wood; otherwise "
        "omit it. Always explain what was assumed for hidden sides, depths "
        "and unreadable details in assumptions (at most 16 short strings). "
        "If the roof form is clear, set roof_type to hip or gable; otherwise "
        "omit it. Set gutter to true only if gutters/downspouts are clearly "
        "visible; otherwise omit it.";
  if (iterative) {
    prompt +=
        " You may call tools repeatedly. Each field you pass replaces the "
        "previous value and omitted fields are kept. After each call the app "
        "validates the house, returns errors, and attaches an updated plan "
        "image and 3D snapshot. Fix errors and continue with the remaining "
        "work; do not start over. Do not write code in your reply. When the "
        "house is complete and the last attached snapshot matches the "
        "request, answer with a short summary and no tool calls (DONE).";
    prompt +=
        " IMPORTANT: set_facade_parameters describes only a rectangular "
        "outline; its automatic hip roof covers the bounding rectangle. If "
        "the reference has a U-shaped, L-shaped or otherwise non-rectangular "
        "or composite plan, do NOT use set_facade_parameters at all. Call "
        "set_house_declaration with footprint polygon (rectilinear outline), "
        "window/door/stoop wall N, roof_segment hip|gable|lean-to and scene "
        "objects instead. Only use set_facade_parameters for a genuinely "
        "rectangular house.";
  } else {
    prompt +=
        " Do not call any other tool and do not write code. After the tool "
        "call, answer with one short sentence describing the assumptions "
        "made from the photo.";
  }
  if (iterative) {
    const std::string start_rule =
        "start with set_facade_parameters when you need to set or change the "
        "plan.";
    const auto start_position = prompt.find(start_rule);
    if (start_position != std::string::npos) {
      prompt.replace(start_position, start_rule.size(),
                     "start with set_facade_parameters only for a rectangular "
                     "plan; for a U/L/composite plan use set_house_declaration "
                     "with footprint polygon instead");
    }
    const std::string rectangular_rule = "keep the outer outline rectangular";
    const auto position = prompt.find(rectangular_rule);
    if (position != std::string::npos) {
      prompt.replace(position, rectangular_rule.size(),
                     "for set_facade_parameters keep the outer outline "
                     "rectangular; for U/L/composite use set_house_declaration "
                     "with footprint polygon");
    }
  }
  return prompt;
}

}  // namespace

std::string house_plan_system_prompt() { return house_plan_prompt(false); }

std::string house_agent_system_prompt() { return house_plan_prompt(true); }

ProviderRequest build_house_plan_request(const std::string& goal,
                                         const std::vector<std::string>& images) {
  ProviderRequest request{goal, "{}", house_plan_schema_json(), {}, {}, images};
  request.system_prompt = house_plan_system_prompt();
  return request;
}

HousePlanParse parse_house_plan(const std::string& arguments_json) {
  HousePlanParse result;
  const auto parsed = rfl::json::read<house_plan_detail::ArgsWire>(arguments_json);
  if (!parsed) {
    result.error = "ai_invalid_parameters";
    return result;
  }
  FacadeParams& params = result.params;
  house_plan_detail::assign_field(parsed->wall_width.get(), params.wall_width);
  house_plan_detail::assign_field(parsed->wall_height.get(), params.wall_height);
  house_plan_detail::assign_field(parsed->wall_thickness.get(),
                                  params.wall_thickness);
  house_plan_detail::assign_field(parsed->batten_width.get(), params.batten_width);
  house_plan_detail::assign_field(parsed->batten_depth.get(), params.batten_depth);
  house_plan_detail::assign_field(parsed->max_batten_step.get(),
                                  params.max_batten_step);
  house_plan_detail::assign_field(parsed->bottom_gap.get(), params.bottom_gap);
  house_plan_detail::assign_field(parsed->vent_gap.get(), params.vent_gap);
  house_plan_detail::assign_field(parsed->panel_length.get(), params.panel_length);
  house_plan_detail::assign_field(parsed->panel_height.get(), params.panel_height);
  house_plan_detail::assign_field(parsed->panel_thickness.get(),
                                  params.panel_thickness);
  house_plan_detail::assign_field(parsed->row_offset.get(), params.row_offset);
  house_plan_detail::assign_field(parsed->corner_width.get(), params.corner_width);
  house_plan_detail::assign_field(parsed->corner_thickness.get(),
                                  params.corner_thickness);
  house_plan_detail::assign_field(parsed->expansion_gap.get(),
                                  params.expansion_gap);
  house_plan_detail::assign_field(parsed->j_profile_size.get(),
                                  params.j_profile_size);
  house_plan_detail::assign_field(parsed->j_profile_thickness.get(),
                                  params.j_profile_thickness);
  house_plan_detail::assign_field(parsed->drip_cap_depth.get(),
                                  params.drip_cap_depth);
  house_plan_detail::assign_field(parsed->drip_cap_height.get(),
                                  params.drip_cap_height);
  house_plan_detail::assign_field(parsed->framing_width.get(),
                                  params.framing_width);
  if (parsed->house_depth.get()) {
    result.house_depth = *parsed->house_depth.get();
  }
  if (parsed->floor_count.get()) {
    result.floor_count = *parsed->floor_count.get();
  }
  if (parsed->roof_height.get()) {
    result.has_roof_height = true;
    result.roof_height = *parsed->roof_height.get();
  }
  if (parsed->roof_overhang.get()) {
    result.has_roof_overhang = true;
    result.roof_overhang = *parsed->roof_overhang.get();
  }
  if (parsed->chimney.get()) {
    const auto& source = *parsed->chimney.get();
    HouseChimneySpec chimney;
    chimney.x = source.x;
    chimney.y = source.y;
    chimney.width = source.width;
    chimney.depth = source.depth;
    chimney.height = source.height;
    result.chimney = chimney;
  }
  if (parsed->accent.get()) {
    const auto& source = *parsed->accent.get();
    HouseAccentSpec accent;
    accent.side = source.side;
    accent.finish = source.finish;
    accent.color = source.color;
    result.accent = accent;
  }
  if (parsed->plinth.get()) {
    const auto& source = *parsed->plinth.get();
    HousePlinthSpec plinth;
    plinth.height = source.height;
    plinth.thickness = source.thickness;
    plinth.color = source.color;
    result.plinth = plinth;
  }
  if (parsed->terrace.get()) {
    const auto& source = *parsed->terrace.get();
    HouseTerraceSpec terrace;
    terrace.side = source.side;
    terrace.offset = source.offset;
    terrace.width = source.width;
    terrace.depth = source.depth;
    terrace.height = source.height;
    terrace.columns = source.columns;
    if (source.railing) terrace.railing = *source.railing;
    if (source.steps) terrace.steps = *source.steps;
    if (source.under_roof) terrace.under_roof = *source.under_roof;
    result.terrace = terrace;
  }
  if (parsed->wall_color.get()) {
    result.has_wall_color = true;
    result.wall_color = *parsed->wall_color.get();
  }
  if (parsed->roof_color.get()) {
    result.has_roof_color = true;
    result.roof_color = *parsed->roof_color.get();
  }
  if (parsed->panel_color.get()) {
    result.has_panel_color = true;
    result.panel_color = *parsed->panel_color.get();
  }
  if (parsed->wall_finish.get()) {
    result.has_wall_finish = true;
    result.wall_finish = *parsed->wall_finish.get();
  }
  if (parsed->trim_color.get()) {
    result.has_trim_color = true;
    result.trim_color = *parsed->trim_color.get();
  }
  if (parsed->assumptions.get()) {
    result.has_assumptions = true;
    result.assumptions = *parsed->assumptions.get();
  }
  if (parsed->roof_type.get()) {
    result.has_roof_type = true;
    result.roof_type = *parsed->roof_type.get();
  }
  if (parsed->gutter.get()) {
    result.has_gutter = true;
    result.gutter = *parsed->gutter.get();
  }
  if (parsed->floors.get()) {
    for (const auto& floor : *parsed->floors.get()) {
      HouseFloorSpec spec;
      spec.width = floor.width;
      spec.depth = floor.depth;
      spec.height = floor.height;
      if (floor.walls) {
        for (const auto& wall : *floor.walls) {
          spec.walls.push_back({wall.x0, wall.y0, wall.x1, wall.y1});
        }
      }
      result.floors.push_back(std::move(spec));
    }
  }
  auto parse_opening_list =
      [&result](const std::optional<std::vector<house_plan_detail::OpeningWire>>&
                    wires,
                std::vector<FacadeOpening>& out) -> bool {
    if (!wires) return true;
    out.clear();
    for (const house_plan_detail::OpeningWire& wire : *wires) {
      if (!wire.x.get() || !wire.y.get() || !wire.width.get() ||
          !wire.height.get()) {
        result.ok = false;
        result.error = "ai_invalid_opening";
        return false;
      }
      FacadeOpening opening;
      opening.x = *wire.x.get();
      opening.y = *wire.y.get();
      opening.width = *wire.width.get();
      opening.height = *wire.height.get();
      if (!(opening.width > 0.0) || !(opening.height > 0.0)) {
        result.ok = false;
        result.error = "ai_invalid_opening";
        return false;
      }
      out.push_back(opening);
    }
    return true;
  };
  if (parsed->openings.get()) {
    params.openings.clear();
    if (!parse_opening_list(parsed->openings.get(), params.openings)) {
      return result;
    }
  }
  result.house_openings[0] = params.openings;
  if (!parse_opening_list(parsed->openings_right.get(),
                          result.house_openings[1]) ||
      !parse_opening_list(parsed->openings_back.get(),
                          result.house_openings[2]) ||
      !parse_opening_list(parsed->openings_left.get(),
                          result.house_openings[3])) {
    return result;
  }
  if (parsed->plan_objects.get()) {
    for (const house_plan_detail::ArgsWire::PlanObjectWire& source : *parsed->plan_objects.get()) {
      HousePlanObject object;
      object.type_id = source.type_id;
      object.wall = source.wall;
      if (source.offset) object.offset = *source.offset;
      if (source.width) object.width = *source.width;
      if (source.height) object.height = *source.height;
      if (source.sill) object.sill = *source.sill;
      if (source.x) object.x = *source.x;
      if (source.y) object.y = *source.y;
      if (source.depth) object.depth = *source.depth;
      if (source.label) object.label = *source.label;
      if (source.script) object.script = *source.script;
      result.plan_objects.push_back(std::move(object));
    }
  }
  result.ok = true;
  return result;
}

}  // namespace sketchcad
