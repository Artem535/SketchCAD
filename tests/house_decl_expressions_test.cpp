#include <gtest/gtest.h>

#include <algorithm>
#include <string>

#include "sketchcad/house_declarative.h"
#include "sketchcad/house_levels.h"

namespace sketchcad {
namespace {

const HousePlanObject* find_object(const HouseProject& house,
                                   const std::string& type_id) {
  for (const HouseLevel& level : house.levels) {
    for (const HousePlanObject& object : level.objects) {
      if (object.type_id == type_id) return &object;
    }
  }
  return nullptr;
}

double max_x(const HouseLevel& level) {
  const HouseWalls walls = build_level_walls(level);
  double result = 0.0;
  for (const PlanWall& wall : walls.walls)
    result = std::max({result, wall.start.x, wall.end.x});
  return result;
}

double max_y(const HouseLevel& level) {
  const HouseWalls walls = build_level_walls(level);
  double result = 0.0;
  for (const PlanWall& wall : walls.walls)
    result = std::max({result, wall.start.y, wall.end.y});
  return result;
}

TEST(HouseDeclExpressionsTest, VariablesAndExpressionsCompile) {
  const auto compiled = compile_house_declaration(R"(house "expressions"
units mm
param width = 6000
param depth = width * 0.8
param wall = 2500
param thickness = 150
param roof_rise = width / 4
param overhang = wall / 5
footprint width depth
walls height wall thickness thickness finish siding
roof gable ridge y rise roof_rise overhang overhang thickness thickness
gable wall front
gable wall back
roof_trim
porch front offset (width - 1600 - 200) width 1600 depth 1200 top (thickness * 2 + 100) thickness thickness column_height 2100 steps (1 + 1) roof gable roof_rise 500 roof_overhang 250
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  ASSERT_EQ(compiled.house.levels.size(), 1u);
  const HouseLevel& level = compiled.house.levels.front();
  EXPECT_DOUBLE_EQ(max_x(level), 6000.0);
  EXPECT_DOUBLE_EQ(max_y(level), 4800.0);

  const HousePlanObject* roof = find_object(compiled.house, "roof_gable_y");
  ASSERT_NE(roof, nullptr);
  EXPECT_DOUBLE_EQ(roof->width, 7150.0);
  EXPECT_DOUBLE_EQ(roof->depth, 5950.0);
  EXPECT_DOUBLE_EQ(roof->x, 3000.0);
  EXPECT_DOUBLE_EQ(roof->y, 2400.0);
  EXPECT_EQ(roof->parameter_overrides.at("width"), "6150");
  EXPECT_EQ(roof->parameter_overrides.at("depth"), "4950");

  const HousePlanObject* deck = find_object(compiled.house, "porch_deck");
  ASSERT_NE(deck, nullptr);
  EXPECT_DOUBLE_EQ(deck->x, 5000.0);
  EXPECT_DOUBLE_EQ(deck->y, -675.0);
  EXPECT_DOUBLE_EQ(deck->height, 150.0);
  EXPECT_DOUBLE_EQ(deck->sill, 250.0);
  const HousePlanObject* step = find_object(compiled.house, "porch_step");
  ASSERT_NE(step, nullptr);
  EXPECT_NEAR(step->sill + step->height, 266.6666666666667, 1e-9);
}

TEST(HouseDeclExpressionsTest, ForwardReferencesAndParenthesizedArguments) {
  const auto compiled = compile_house_declaration(R"(house "forward"
units mm
param a = b + 1
param b = 2
param width = (a * 2000)
param depth = b * 3000
param floors = b
param top_width = width
param top_depth = 5000
storeys floors
floor floors footprint (top_width) (top_depth)
footprint (width + 0) (depth - 0)
walls height 3000 thickness 250 finish plaster
roof gable ridge y rise (width / 4) overhang 500 thickness 180
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  ASSERT_EQ(compiled.house.levels.size(), 2u);
  EXPECT_DOUBLE_EQ(max_x(compiled.house.levels[0]), 6000.0);
  EXPECT_DOUBLE_EQ(max_y(compiled.house.levels[0]), 6000.0);
  const HousePlanObject* roof = find_object(compiled.house, "roof_gable_y");
  ASSERT_NE(roof, nullptr);
  EXPECT_DOUBLE_EQ(roof->width, 7250.0);
  EXPECT_DOUBLE_EQ(roof->depth, 6250.0);
  EXPECT_EQ(roof->parameter_overrides.at("width"), "6250");
  EXPECT_EQ(roof->parameter_overrides.at("depth"), "5250");
}

TEST(HouseDeclExpressionsTest, IntegerArgumentsRejectFractions) {
  const auto compiled = compile_house_declaration(R"(house "fraction"
units mm
param floors = 2.5
storeys floors
footprint 5000 5000
walls height 3000 thickness 250 finish plaster
)");
  EXPECT_FALSE(compiled.ok);
  EXPECT_NE(compiled.error.find("storeys"), std::string::npos)
      << compiled.error;
}

TEST(HouseDeclExpressionsTest, LiteralDeclarationStillCompiles) {
  const auto compiled = compile_house_declaration(R"(house "literal"
units mm
footprint 6000 5000
walls height 2500 thickness 150 finish siding
roof gable ridge y rise 1500 overhang 500 thickness 150
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  const HousePlanObject* roof = find_object(compiled.house, "roof_gable_y");
  ASSERT_NE(roof, nullptr);
  EXPECT_DOUBLE_EQ(roof->width, 7150.0);
  EXPECT_DOUBLE_EQ(roof->depth, 6150.0);
}

TEST(HouseDeclExpressionsTest, RejectsUnknownName) {
  const auto compiled = compile_house_declaration(R"(house "unknown"
units mm
param a = missing + 1
footprint 5000 5000
walls height 3000 thickness 250 finish plaster
)");
  EXPECT_FALSE(compiled.ok);
  EXPECT_NE(compiled.error.find("unknown parameter"), std::string::npos)
      << compiled.error;
  EXPECT_NE(compiled.error.find("missing"), std::string::npos)
      << compiled.error;
}

TEST(HouseDeclExpressionsTest, RejectsCycle) {
  const auto compiled = compile_house_declaration(R"(house "cycle"
units mm
param a = b + 1
param b = a + 1
footprint 5000 5000
walls height 3000 thickness 250 finish plaster
)");
  EXPECT_FALSE(compiled.ok);
  EXPECT_NE(compiled.error.find("cyclic"), std::string::npos) << compiled.error;
}

TEST(HouseDeclExpressionsTest, RejectsDivisionByZero) {
  const auto compiled = compile_house_declaration(R"(house "zero"
units mm
param a = 1 / 0
footprint 5000 5000
walls height 3000 thickness 250 finish plaster
)");
  EXPECT_FALSE(compiled.ok);
  EXPECT_NE(compiled.error.find("division by zero"), std::string::npos)
      << compiled.error;
}

TEST(HouseDeclExpressionsTest, RejectsDuplicateName) {
  const auto compiled = compile_house_declaration(R"(house "duplicate"
units mm
param a = 1
param a = 2
footprint 5000 5000
walls height 3000 thickness 250 finish plaster
)");
  EXPECT_FALSE(compiled.ok);
  EXPECT_NE(compiled.error.find("duplicate"), std::string::npos)
      << compiled.error;
}

TEST(HouseDeclExpressionsTest, RejectsInvalidName) {
  const auto compiled = compile_house_declaration(R"(house "bad-name"
units mm
param 1a = 2
footprint 5000 5000
walls height 3000 thickness 250 finish plaster
)");
  EXPECT_FALSE(compiled.ok);
  EXPECT_NE(compiled.error.find("invalid parameter name"), std::string::npos)
      << compiled.error;
}

TEST(HouseDeclExpressionsTest, RejectsMalformedParamLine) {
  const auto compiled = compile_house_declaration(R"(house "bad-line"
units mm
param a 2
footprint 5000 5000
walls height 3000 thickness 250 finish plaster
)");
  EXPECT_FALSE(compiled.ok);
  EXPECT_NE(compiled.error.find("param needs name = expression"),
            std::string::npos)
      << compiled.error;
}

}  // namespace
}  // namespace sketchcad
