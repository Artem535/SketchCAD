#include <gtest/gtest.h>

#include <string>

#include "sketchcad/facade_layout.h"
#include "sketchcad/house_plan.h"

TEST(HousePlan, RequestCarriesLocalSchemaPromptAndImages) {
  const std::string image = "data:image/png;base64,AAAA";
  const sketchcad::ProviderRequest request =
      sketchcad::build_house_plan_request("house from the photo", {image});
  EXPECT_EQ(request.goal, "house from the photo");
  ASSERT_EQ(request.images.size(), 1u);
  EXPECT_EQ(request.images[0], image);
  EXPECT_NE(request.tool_schema_json.find("set_facade_parameters"),
            std::string::npos);
  EXPECT_NE(request.tool_schema_json.find("\"wall_width\""), std::string::npos);
  EXPECT_NE(request.tool_schema_json.find("\"openings\""), std::string::npos);
  EXPECT_NE(request.system_prompt.find("facade planner"), std::string::npos);
  EXPECT_NE(request.system_prompt.find("400 mm"), std::string::npos);
}

TEST(HousePlan, AgentPromptAllowsIterativeTools) {
  const std::string prompt = sketchcad::house_agent_system_prompt();
  EXPECT_NE(prompt.find("facade planner"), std::string::npos);
  EXPECT_NE(prompt.find("400 mm"), std::string::npos);
  EXPECT_NE(prompt.find("step by step"), std::string::npos);
  EXPECT_EQ(prompt.find("exactly once"), std::string::npos);
  EXPECT_EQ(prompt.find("Do not call any other tool"), std::string::npos);
  EXPECT_NE(prompt.find("footprint polygon"), std::string::npos);
  EXPECT_NE(prompt.find("set_house_declaration"), std::string::npos);
  EXPECT_NE(prompt.find("set_facade_parameters"), std::string::npos);
}

TEST(HousePlan, ReadsOptionalHouseDimensionsAndFloors) {
  const auto parsed = sketchcad::parse_house_plan(
      R"({"wall_width":6000,"house_depth":8000,"floor_count":2})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  EXPECT_DOUBLE_EQ(parsed.house_depth, 8000.0);
  EXPECT_EQ(parsed.floor_count, 2);
  const std::string schema = sketchcad::house_plan_schema_json();
  EXPECT_NE(schema.find("\"house_depth\""), std::string::npos);
  EXPECT_NE(schema.find("\"floor_count\""), std::string::npos);
  EXPECT_NE(schema.find("\"floors\""), std::string::npos);
  EXPECT_NE(schema.find("\"walls\""), std::string::npos);
  const auto with_walls = sketchcad::parse_house_plan(
      R"({"floors":[{"width":6000,"depth":8000,"height":3000,)"
      R"("walls":[{"x0":0,"y0":0,"x1":5800,"y1":0},)"
      R"({"x0":0,"y0":7800,"x1":5800,"y1":7800}]}]})");
  ASSERT_TRUE(with_walls.ok);
  ASSERT_EQ(with_walls.floors.size(), 1u);
  ASSERT_EQ(with_walls.floors[0].walls.size(), 2u);
  EXPECT_DOUBLE_EQ(with_walls.floors[0].walls[1].x1, 5800.0);

  const auto per_floor = sketchcad::parse_house_plan(
      R"({"floors":[{"width":6000,"depth":8000,"height":3000},)"
      R"({"width":5000,"depth":7000,"height":2800}]})");
  ASSERT_TRUE(per_floor.ok) << per_floor.error;
  ASSERT_EQ(per_floor.floors.size(), 2u);
  EXPECT_DOUBLE_EQ(per_floor.floors[0].width, 6000);
  EXPECT_DOUBLE_EQ(per_floor.floors[1].depth, 7000);
  EXPECT_DOUBLE_EQ(per_floor.floors[1].height, 2800);
}

TEST(HousePlan, ReadsRoofHeightAndOverhang) {
  const auto parsed = sketchcad::parse_house_plan(
      R"({"roof_height":3200,"roof_overhang":600,"house_depth":9200})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  ASSERT_TRUE(parsed.has_roof_height);
  ASSERT_TRUE(parsed.has_roof_overhang);
  EXPECT_DOUBLE_EQ(parsed.roof_height, 3200.0);
  EXPECT_DOUBLE_EQ(parsed.roof_overhang, 600.0);
  const std::string schema = sketchcad::house_plan_schema_json();
  EXPECT_NE(schema.find("\"roof_height\""), std::string::npos);
  EXPECT_NE(schema.find("\"roof_overhang\""), std::string::npos);
  EXPECT_NE(sketchcad::house_plan_system_prompt().find("roof_height"),
            std::string::npos);
}

TEST(HousePlan, ReadsChimneyFromThePhoto) {
  const auto parsed = sketchcad::parse_house_plan(
      R"({"house_depth":9200,"chimney":{"x":7500,"y":4600,"width":600,)"
      R"("depth":600,"height":500}})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  ASSERT_TRUE(parsed.chimney.has_value());
  EXPECT_DOUBLE_EQ(parsed.chimney->x, 7500.0);
  EXPECT_DOUBLE_EQ(parsed.chimney->width, 600.0);
  EXPECT_DOUBLE_EQ(parsed.chimney->height, 500.0);
  const std::string schema = sketchcad::house_plan_schema_json();
  EXPECT_NE(schema.find("\"chimney\""), std::string::npos);
  EXPECT_NE(sketchcad::house_plan_system_prompt().find("chimney"),
            std::string::npos);
}

TEST(HousePlan, ReadsTerraceFromThePhoto) {
  const auto parsed = sketchcad::parse_house_plan(
      R"({"house_depth":9200,"terrace":{"side":"front","offset":1000,)"
      R"("width":5000,"depth":3000,"height":2800,"columns":4}})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  ASSERT_TRUE(parsed.terrace.has_value());
  EXPECT_EQ(parsed.terrace->side, "front");
  EXPECT_DOUBLE_EQ(parsed.terrace->offset, 1000.0);
  EXPECT_DOUBLE_EQ(parsed.terrace->width, 5000.0);
  EXPECT_EQ(parsed.terrace->columns, 4);
  const std::string schema = sketchcad::house_plan_schema_json();
  EXPECT_NE(schema.find("\"terrace\""), std::string::npos);
  EXPECT_NE(sketchcad::house_plan_system_prompt().find("terrace"),
            std::string::npos);
}

TEST(HousePlan, ReadsFinishColors) {
  const auto parsed = sketchcad::parse_house_plan(
      R"({"house_depth":9200,"wall_color":"#c8b89a",)"
      R"("roof_color":"#4a3b33","panel_color":"#e1d2b5"})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  ASSERT_TRUE(parsed.has_wall_color);
  ASSERT_TRUE(parsed.has_roof_color);
  ASSERT_TRUE(parsed.has_panel_color);
  EXPECT_EQ(parsed.wall_color, "#c8b89a");
  EXPECT_EQ(parsed.roof_color, "#4a3b33");
  EXPECT_EQ(parsed.panel_color, "#e1d2b5");
  EXPECT_TRUE(sketchcad::is_valid_hex_color("#c8b89a"));
  EXPECT_FALSE(sketchcad::is_valid_hex_color("#c8b8"));
  EXPECT_NE(sketchcad::house_plan_schema_json().find("\"wall_color\""),
            std::string::npos);
  EXPECT_NE(sketchcad::house_plan_system_prompt().find("wall_color"),
            std::string::npos);
}

TEST(HousePlan, ReadsWallFinish) {
  const auto parsed = sketchcad::parse_house_plan(
      R"({"house_depth":9200,"wall_finish":"plaster"})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  ASSERT_TRUE(parsed.has_wall_finish);
  EXPECT_EQ(parsed.wall_finish, "plaster");
  EXPECT_NE(sketchcad::house_plan_schema_json().find("\"wall_finish\""),
            std::string::npos);
  EXPECT_NE(sketchcad::house_plan_system_prompt().find("wall_finish"),
            std::string::npos);
}

TEST(HousePlan, ReadsAssumptions) {
  const auto parsed = sketchcad::parse_house_plan(
      R"({"house_depth":9200,"assumptions":["Скрытые стороны условны",)"
      R"("Глубина оценена по пропорциям"]})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  ASSERT_TRUE(parsed.has_assumptions);
  ASSERT_EQ(parsed.assumptions.size(), 2u);
  EXPECT_EQ(parsed.assumptions[0], "Скрытые стороны условны");
  EXPECT_NE(sketchcad::house_plan_schema_json().find("\"assumptions\""),
            std::string::npos);
  EXPECT_NE(sketchcad::house_plan_system_prompt().find("assumptions"),
            std::string::npos);
}

TEST(HousePlan, ReadsRoofType) {
  const auto parsed = sketchcad::parse_house_plan(
      R"({"house_depth":9200,"roof_type":"gable"})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  ASSERT_TRUE(parsed.has_roof_type);
  EXPECT_EQ(parsed.roof_type, "gable");
  EXPECT_NE(sketchcad::house_plan_schema_json().find("\"roof_type\""),
            std::string::npos);
  EXPECT_NE(sketchcad::house_plan_system_prompt().find("roof_type"),
            std::string::npos);
}

TEST(HousePlan, ReadsPlinth) {
  const auto parsed = sketchcad::parse_house_plan(
      R"({"house_depth":9200,"plinth":{"height":600,"thickness":100,)"
      R"("color":"#5d564c"}})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  ASSERT_TRUE(parsed.plinth.has_value());
  EXPECT_DOUBLE_EQ(parsed.plinth->height, 600.0);
  EXPECT_DOUBLE_EQ(parsed.plinth->thickness, 100.0);
  EXPECT_EQ(parsed.plinth->color, "#5d564c");
  EXPECT_NE(sketchcad::house_plan_schema_json().find("\"plinth\""),
            std::string::npos);
  EXPECT_NE(sketchcad::house_plan_system_prompt().find("plinth"),
            std::string::npos);
}

TEST(HousePlan, ReadsGutter) {
  const auto parsed = sketchcad::parse_house_plan(
      R"({"house_depth":9200,"gutter":true})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  ASSERT_TRUE(parsed.has_gutter);
  EXPECT_TRUE(parsed.gutter);
  EXPECT_NE(sketchcad::house_plan_schema_json().find("\"gutter\""),
            std::string::npos);
  EXPECT_NE(sketchcad::house_plan_system_prompt().find("gutter"),
            std::string::npos);
}

TEST(HousePlan, ReadsTerraceRailingAndSteps) {
  const auto parsed = sketchcad::parse_house_plan(
      R"({"house_depth":9200,"terrace":{"side":"front","offset":1000,)"
      R"("width":5000,"depth":3000,"height":2800,"columns":4,)"
      R"("railing":true,"steps":2}})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  ASSERT_TRUE(parsed.terrace.has_value());
  EXPECT_TRUE(parsed.terrace->railing);
  EXPECT_EQ(parsed.terrace->steps, 2);
}

TEST(HousePlan, ReadsAccentWall) {
  const auto parsed = sketchcad::parse_house_plan(
      R"({"house_depth":9200,"accent":{"side":"front",)"
      R"("finish":"stone","color":"#7a6b5a"}})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  ASSERT_TRUE(parsed.accent.has_value());
  EXPECT_EQ(parsed.accent->side, "front");
  EXPECT_EQ(parsed.accent->finish, "stone");
  EXPECT_EQ(parsed.accent->color, "#7a6b5a");
  EXPECT_NE(sketchcad::house_plan_schema_json().find("\"accent\""),
            std::string::npos);
}

TEST(HousePlan, ReadsTrimColor) {
  const auto parsed = sketchcad::parse_house_plan(
      R"({"house_depth":9200,"trim_color":"#f0ede6"})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  ASSERT_TRUE(parsed.has_trim_color);
  EXPECT_EQ(parsed.trim_color, "#f0ede6");
  EXPECT_NE(sketchcad::house_plan_schema_json().find("\"trim_color\""),
            std::string::npos);
}

TEST(HousePlan, ReadsTerraceUnderRoof) {
  const auto parsed = sketchcad::parse_house_plan(
      R"({"house_depth":9200,"terrace":{"side":"front","offset":1000,)"
      R"("width":5000,"depth":3000,"height":2800,"columns":4,)"
      R"("under_roof":true}})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  ASSERT_TRUE(parsed.terrace.has_value());
  EXPECT_TRUE(parsed.terrace->under_roof);
}

TEST(HousePlan, ReadsOpeningsForAllHouseSides) {
  const auto parsed = sketchcad::parse_house_plan(
      R"({"openings":[{"x":100,"y":900,"width":1000,"height":1200}],)"
      R"("openings_right":[{"x":200,"y":900,"width":900,"height":1200}],)"
      R"("openings_back":[{"x":300,"y":900,"width":800,"height":1200}],)"
      R"("openings_left":[{"x":400,"y":900,"width":700,"height":1200}]})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  ASSERT_EQ(parsed.house_openings[0].size(), 1u);
  ASSERT_EQ(parsed.house_openings[1].size(), 1u);
  ASSERT_EQ(parsed.house_openings[2].size(), 1u);
  ASSERT_EQ(parsed.house_openings[3].size(), 1u);
  EXPECT_DOUBLE_EQ(parsed.house_openings[1][0].x, 200.0);
  EXPECT_DOUBLE_EQ(parsed.house_openings[3][0].width, 700.0);
  const std::string schema = sketchcad::house_plan_schema_json();
  EXPECT_NE(schema.find("\"openings_right\""), std::string::npos);
  EXPECT_NE(schema.find("\"openings_back\""), std::string::npos);
  EXPECT_NE(schema.find("\"openings_left\""), std::string::npos);
}

TEST(HousePlan, ParsesPartialPlanOverTheDefaults) {
  const auto parsed = sketchcad::parse_house_plan(
      R"({"wall_width":4200,"row_offset":0,"expansion_gap":10})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  EXPECT_DOUBLE_EQ(parsed.params.wall_width, 4200);
  EXPECT_DOUBLE_EQ(parsed.params.wall_height, 3000);
  EXPECT_DOUBLE_EQ(parsed.params.row_offset, 0);
  EXPECT_DOUBLE_EQ(parsed.params.expansion_gap, 10);
  EXPECT_TRUE(parsed.params.openings.empty());
  EXPECT_EQ(sketchcad::layout_facade(parsed.params).error, "");

  const auto empty = sketchcad::parse_house_plan("{}");
  ASSERT_TRUE(empty.ok);
  EXPECT_DOUBLE_EQ(empty.params.wall_width, 6000);
  EXPECT_DOUBLE_EQ(empty.params.batten_width, 45);
}

TEST(HousePlan, ReadsOpeningsFromThePhotoPlan) {
  const auto parsed = sketchcad::parse_house_plan(
      R"({"wall_width":6000,"wall_height":3000,"openings":[)"
      R"({"x":2000,"y":900,"width":1200,"height":1200}]})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  ASSERT_EQ(parsed.params.openings.size(), 1u);
  const auto& opening = parsed.params.openings[0];
  EXPECT_DOUBLE_EQ(opening.x, 2000);
  EXPECT_DOUBLE_EQ(opening.y, 900);
  EXPECT_DOUBLE_EQ(opening.width, 1200);
  EXPECT_DOUBLE_EQ(opening.height, 1200);
  const auto layout = sketchcad::layout_facade(parsed.params);
  EXPECT_EQ(layout.error, "");
  EXPECT_EQ(layout.framing_count, 4);
}

TEST(HousePlan, RejectsMalformedJsonAndIncompleteOpenings) {
  const auto bad = sketchcad::parse_house_plan("not json");
  EXPECT_FALSE(bad.ok);
  EXPECT_EQ(bad.error, "ai_invalid_parameters");

  const auto incomplete = sketchcad::parse_house_plan(
      R"({"openings":[{"x":100,"y":100,"width":500}]})");
  EXPECT_FALSE(incomplete.ok);
  EXPECT_EQ(incomplete.error, "ai_invalid_opening");
}

TEST(HousePlan, InstructionViolationsAreLeftToFacadeValidation) {
  const auto parsed = sketchcad::parse_house_plan(R"({"max_batten_step":500})");
  ASSERT_TRUE(parsed.ok);
  EXPECT_EQ(sketchcad::layout_facade(parsed.params).error, "step_too_large");
}
