#include <gtest/gtest.h>

#include <string>

#include "sketchcad/house_levels.h"
#include "sketchcad/project_io.h"
#include "sketchcad/sketch.h"

namespace {

using sketchcad::HouseLevel;
using sketchcad::HouseProject;
using sketchcad::Position;
using sketchcad::ProjectData;
using sketchcad::ProjectError;
using sketchcad::Sketch;

Sketch plan_with_line() {
  Sketch plan;
  const auto a = plan.create_point(Position{0, 0});
  const auto b = plan.create_point(Position{4000, 0});
  EXPECT_TRUE(a && b);
  if (a && b) EXPECT_TRUE(plan.create_line(*a, *b));
  return plan;
}

TEST(HouseProjectIo, RoundTripsLevelsAndActivePlan) {
  HouseProject house;
  HouseLevel ground;
  ground.name = "1";
  ground.plan = plan_with_line();
  ground.height = 2800.0;
  house.levels.push_back(ground);
  HouseLevel first;
  first.name = "2";
  first.plan = plan_with_line();
  first.elevation = 3000.0;
  first.height = 2700.0;
  house.levels.push_back(first);
  house.active_level = 1;

  ProjectData project;
  project.sketch = house.levels[1].plan;
  project.revision = 7;
  project.house = house;
  const auto encoded = sketchcad::encode_project(project);
  ASSERT_TRUE(encoded.has_value());

  const auto decoded = sketchcad::decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  const auto& result = std::get<ProjectData>(decoded);
  ASSERT_TRUE(result.house.has_value());
  EXPECT_EQ(result.revision, 7u);
  EXPECT_EQ(result.house->active_level, 1u);
  ASSERT_EQ(result.house->levels.size(), 2u);
  EXPECT_EQ(result.house->levels[0].name, "1");
  EXPECT_EQ(result.house->levels[1].elevation, 3000.0);
  EXPECT_EQ(result.house->levels[1].height, 2700.0);
  // The decoded base sketch is the active level's plan.
  EXPECT_EQ(result.sketch.snapshot().entities.size(), 3u);
  const auto result_walls =
      sketchcad::build_house_walls(result.house->levels);
  ASSERT_TRUE(result_walls.ok()) << result_walls.error;
  EXPECT_EQ(result_walls.walls.size(), 2u);
}

TEST(HouseProjectIo, RejectsInvalidActiveOrLevel) {
  HouseProject house;
  HouseLevel level;
  level.plan = plan_with_line();
  house.levels.push_back(level);
  ProjectData project;
  project.revision = 0;
  project.house = house;
  project.house->active_level = 4;
  EXPECT_FALSE(sketchcad::encode_project(project).has_value());

  project.house->active_level = 0;
  project.house->levels[0].height = 0.0;
  EXPECT_FALSE(sketchcad::encode_project(project).has_value());
}

}  // namespace
