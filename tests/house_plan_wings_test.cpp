#include <gtest/gtest.h>

#include <string>

#include "sketchcad/house_declarative.h"
#include "sketchcad/house_levels.h"

namespace sketchcad {
namespace {

std::string u_house() {
  return R"(house "u"
units mm
footprint polygon 0 0 4000 0 4000 3000 7000 3000 7000 0 11000 0 11000 8000 0 8000
walls height 3000 thickness 250 finish plaster
window wall 0 500 1200 1200 900
window wall 2 500 1200 1200 900
door wall 4 500 1000 2100 0
)";
}

std::string l_house() {
  return R"(house "l"
units mm
footprint polygon 0 0 10000 0 10000 6000 4000 6000 4000 8000 0 8000
walls height 3000 thickness 250 finish plaster
)";
}

TEST(HousePlanWingsTest, CompilesUPolygonIntoWallsAndSegmentedOpenings) {
  const auto compiled = compile_house_declaration(u_house());
  ASSERT_TRUE(compiled.ok) << compiled.error;
  ASSERT_EQ(compiled.house.levels.size(), 1u);
  const auto& level = compiled.house.levels[0];
  const HouseWalls walls = build_level_walls(level);
  ASSERT_TRUE(walls.ok()) << walls.error;
  EXPECT_EQ(walls.walls.size(), 8u);
  EXPECT_EQ(level.objects.size(), 9u);  // two windows (4 objects each) + door
  for (const auto& object : level.objects) {
    EXPECT_GE(object.wall, 0);
    EXPECT_LT(object.wall, 8);
  }
  int entry_doors = 0;
  for (const auto& object : level.objects) {
    if (object.type_id == "entry_door") {
      ++entry_doors;
      EXPECT_EQ(object.wall, 4);
    }
  }
  EXPECT_EQ(entry_doors, 1);
}

TEST(HousePlanWingsTest, CompilesLPolygonIntoWalls) {
  const auto compiled = compile_house_declaration(l_house());
  ASSERT_TRUE(compiled.ok) << compiled.error;
  const HouseWalls walls = build_level_walls(compiled.house.levels[0]);
  ASSERT_TRUE(walls.ok()) << walls.error;
  EXPECT_EQ(walls.walls.size(), 6u);
}

TEST(HousePlanWingsTest, RectangleKeepsSideWindows) {
  const auto compiled = compile_house_declaration(R"(house "r"
units mm
footprint 9000 8000
walls height 3000 thickness 250 finish plaster
window front 1000 1200 1200 900
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  const HouseWalls walls = build_level_walls(compiled.house.levels[0]);
  ASSERT_TRUE(walls.ok()) << walls.error;
  ASSERT_EQ(walls.walls.size(), 4u);
  ASSERT_FALSE(compiled.house.levels[0].objects.empty());
  for (const auto& object : compiled.house.levels[0].objects) {
    EXPECT_EQ(object.wall, 0);
  }
}

TEST(HousePlanWingsTest, RejectsOutOfRangeWallIndex) {
  const auto compiled = compile_house_declaration(R"(house "bad"
units mm
footprint polygon 0 0 4000 0 4000 3000 0 3000
walls height 3000 thickness 250 finish plaster
window wall 9 500 1200 1200 900
)");
  ASSERT_FALSE(compiled.ok);
  EXPECT_NE(compiled.error.find("wall"), std::string::npos);
}

TEST(HousePlanWingsTest, RejectsRectangleOnlyCommandsOnPolygon) {
  for (const std::string& command :
       {std::string("roof gable ridge y rise 1000 overhang 400 thickness 180"),
        std::string("porch front offset 1000 width 2000 depth 1200 top 300 "
                    "thickness 150 column_height 2600 steps 3"),
        std::string("plinth 500")}) {
    const std::string text =
        "house \"p\"\nunits mm\n"
        "footprint polygon 0 0 4000 0 4000 3000 0 3000\n"
        "walls height 3000 thickness 250 finish plaster\n" +
        command + "\n";
    const auto compiled = compile_house_declaration(text);
    ASSERT_FALSE(compiled.ok) << command;
    EXPECT_NE(compiled.error.find("polygon"), std::string::npos) << command;
  }
}

TEST(HousePlanWingsTest, RejectsSideOpeningsOnPolygon) {
  const auto compiled = compile_house_declaration(R"(house "p"
units mm
footprint polygon 0 0 4000 0 4000 3000 0 3000
walls height 3000 thickness 250 finish plaster
window front 500 1200 1200 900
)");
  ASSERT_FALSE(compiled.ok);
  EXPECT_NE(compiled.error.find("wall"), std::string::npos);
}

}  // namespace
}  // namespace sketchcad
