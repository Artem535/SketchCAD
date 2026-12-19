#include <gtest/gtest.h>

#include <string>

#include "sketchcad/house_levels.h"
#include "sketchcad/sketch.h"

namespace {

using sketchcad::EntityId;
using sketchcad::HouseLevel;
using sketchcad::Position;
using sketchcad::Sketch;

EntityId point(Sketch& sketch, double x, double y) {
  const auto id = sketch.create_point(Position{x, y});
  return id.value_or(0);
}

EntityId line(Sketch& sketch, double x0, double y0, double x1, double y1,
              bool construction = false) {
  const EntityId a = point(sketch, x0, y0);
  const EntityId b = point(sketch, x1, y1);
  const auto id = sketch.create_line(a, b, construction);
  return id.value_or(0);
}

TEST(HouseLevels, RectanglePlanBecomesFourWallCenterlines) {
  Sketch plan;
  ASSERT_NE(line(plan, 0, 0, 4000, 0), 0u);
  ASSERT_NE(line(plan, 4000, 0, 4000, 3000), 0u);
  ASSERT_NE(line(plan, 4000, 3000, 0, 3000), 0u);
  ASSERT_NE(line(plan, 0, 3000, 0, 0), 0u);

  HouseLevel level;
  level.name = "Этаж 1";
  level.plan = plan;
  level.height = 2800.0;
  level.wall_thickness = 200.0;

  const auto walls = sketchcad::build_level_walls(level);
  ASSERT_TRUE(walls.ok()) << walls.error;
  ASSERT_EQ(walls.walls.size(), 4u);
  EXPECT_EQ(walls.walls[0].start.x, 0.0);
  EXPECT_EQ(walls.walls[0].start.y, 0.0);
  EXPECT_EQ(walls.walls[0].end.x, 4000.0);
  EXPECT_EQ(walls.walls[0].end.y, 0.0);
  EXPECT_EQ(walls.walls[0].base_z, 0.0);
  EXPECT_EQ(walls.walls[0].top_z, 2800.0);
  EXPECT_EQ(walls.walls[0].thickness, 200.0);
}

TEST(HouseLevels, ConstructionLinesAreIgnored) {
  Sketch plan;
  ASSERT_NE(line(plan, 0, 0, 4000, 0), 0u);
  ASSERT_NE(line(plan, 0, 0, 0, 3000, true), 0u);

  HouseLevel level;
  level.plan = plan;
  const auto walls = sketchcad::build_level_walls(level);
  ASSERT_TRUE(walls.ok()) << walls.error;
  ASSERT_EQ(walls.walls.size(), 1u);
  EXPECT_EQ(walls.walls[0].end.x, 4000.0);
}

TEST(HouseLevels, UnsupportedCurvesAreReported) {
  Sketch plan;
  ASSERT_NE(line(plan, 0, 0, 1000, 0), 0u);
  const EntityId center = point(plan, 500, 500);
  ASSERT_NE(plan.create_circle(center, 250.0), std::nullopt);

  HouseLevel level;
  level.plan = plan;
  const auto walls = sketchcad::build_level_walls(level);
  EXPECT_FALSE(walls.ok());
  EXPECT_NE(walls.error.find("unsupported"), std::string::npos);
}

TEST(HouseLevels, LevelsStackOnTheirElevations) {
  Sketch plan;
  ASSERT_NE(line(plan, 0, 0, 4000, 0), 0u);
  ASSERT_NE(line(plan, 0, 0, 0, 3000), 0u);

  HouseLevel ground;
  ground.name = "1";
  ground.plan = plan;
  ground.height = 2800.0;
  HouseLevel first;
  first.name = "2";
  first.plan = plan;
  first.elevation = 3000.0;
  first.height = 2700.0;

  const auto walls = sketchcad::build_house_walls({ground, first});
  ASSERT_TRUE(walls.ok()) << walls.error;
  ASSERT_EQ(walls.walls.size(), 4u);
  EXPECT_EQ(walls.walls[0].base_z, 0.0);
  EXPECT_EQ(walls.walls[0].top_z, 2800.0);
  EXPECT_EQ(walls.walls[2].base_z, 3000.0);
  EXPECT_EQ(walls.walls[2].top_z, 5700.0);
}

TEST(HouseLevels, RejectsInvalidLevelDimensions) {
  HouseLevel level;
  level.height = 0.0;
  const auto walls = sketchcad::build_level_walls(level);
  EXPECT_FALSE(walls.ok());
  EXPECT_FALSE(walls.error.empty());
}

}  // namespace
