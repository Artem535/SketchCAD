#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <variant>

#include "sketchcad/house_declarative.h"
#include "sketchcad/house_levels.h"
#include "sketchcad/project_io.h"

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

TEST(HousePlanWingsTest, AcceptsChamferedPolygonFootprint) {
  const auto compiled = compile_house_declaration(R"(house "chamfer"
units mm
footprint polygon 0 0 6000 0 6000 4000 5000 5000 0 5000
walls height 3000 thickness 250 finish plaster
window wall 0 1000 1500 1500 900
door wall 0 3500 1000 2100 0
stoop wall 0 offset 3500 width 1800 depth 1200 top 300 thickness 150 steps 2
roof_segment hip x 3000 y 2500 width 6000 depth 5000 rise 1500 overhang 400
plinth 400
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  const HouseWalls walls = build_level_walls(compiled.house.levels[0]);
  ASSERT_TRUE(walls.ok()) << walls.error;
  EXPECT_EQ(walls.walls.size(), 5u);
  bool diagonal = false;
  for (const PlanWall& wall : walls.walls) {
    if (std::abs(wall.start.x - wall.end.x) > 1.0 &&
        std::abs(wall.start.y - wall.end.y) > 1.0)
      diagonal = true;
  }
  EXPECT_TRUE(diagonal);
  int windows = 0, doors = 0, decks = 0, plinths = 0, roofs = 0;
  for (const auto& object : compiled.house.levels[0].objects) {
    if (object.type_id == "window") ++windows;
    if (object.type_id == "entry_door") ++doors;
    if (object.type_id == "porch_deck") ++decks;
    if (object.type_id == "plinth") ++plinths;
    if (object.type_id == "roof") ++roofs;
  }
  EXPECT_EQ(windows, 1);
  EXPECT_EQ(doors, 1);
  EXPECT_EQ(decks, 1);
  EXPECT_EQ(plinths, 5);
  EXPECT_EQ(roofs, 1);
}

TEST(HousePlanWingsTest, AcceptsRectangleHipRoofWithPorch) {
  const auto compiled = compile_house_declaration(R"(house "hip-porch"
units mm
footprint 10840 10190
walls height 3000 thickness 250 finish plaster
window front 1000 1500 1500 900
door front 4500 1000 2100 0
porch front offset 4000 width 2200 depth 1500 top 300 thickness 150 column_height 2400 steps 2
roof_segment hip x 5420 y 5095 width 10840 depth 10190 rise 1800 overhang 500 thickness 180
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  const HouseWalls walls = build_level_walls(compiled.house.levels[0]);
  ASSERT_TRUE(walls.ok()) << walls.error;
  EXPECT_EQ(walls.walls.size(), 4u);
  int windows = 0, doors = 0, decks = 0, roofs = 0;
  for (const auto& object : compiled.house.levels[0].objects) {
    if (object.type_id == "window") ++windows;
    if (object.type_id == "entry_door") ++doors;
    if (object.type_id == "porch_deck") ++decks;
    if (object.type_id == "roof") ++roofs;
  }
  EXPECT_EQ(windows, 1);
  EXPECT_EQ(doors, 1);
  EXPECT_EQ(decks, 1);
  EXPECT_EQ(roofs, 1);
}

TEST(HousePlanWingsTest, CompilesTwoStoreyHouseWithUpperWindow) {
  const auto compiled = compile_house_declaration(R"(house "two"
units mm
storeys 2
footprint 9000 8000
walls height 3000 thickness 250 finish plaster
window front 1000 1200 1200 900
window front 1000 1200 1200 3900
door front 4500 1000 2100 0
roof gable ridge y rise 1800 overhang 500 thickness 180
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  ASSERT_EQ(compiled.house.levels.size(), 2u);
  EXPECT_DOUBLE_EQ(compiled.house.levels[0].elevation, 0.0);
  EXPECT_DOUBLE_EQ(compiled.house.levels[1].elevation, 3000.0);
  int lower_windows = 0, upper_windows = 0, lower_roofs = 0, upper_roofs = 0;
  for (const auto& object : compiled.house.levels[0].objects) {
    if (object.type_id == "window") ++lower_windows;
    if (object.type_id == "roof" || object.type_id == "roof_gable_y") ++lower_roofs;
  }
  for (const auto& object : compiled.house.levels[1].objects) {
    if (object.type_id == "window") ++upper_windows;
    if (object.type_id == "roof" || object.type_id == "roof_gable_y") ++upper_roofs;
  }
  EXPECT_EQ(lower_windows, 1);
  EXPECT_EQ(upper_windows, 1);
  EXPECT_EQ(lower_roofs, 0);
  EXPECT_EQ(upper_roofs, 1);
}

TEST(HousePlanWingsTest, CompilesGableAtticWithUpperWindow) {
  const auto compiled = compile_house_declaration(R"(house "attic"
units mm
storeys 1
footprint 8000 7000
walls height 3000 thickness 250 finish plaster
window front 1000 1200 1200 900
door front 4500 1000 2100 0
roof gable ridge y rise 3000 overhang 500 thickness 180
gable wall left
gable wall right
window left 1500 800 1000 3300
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  EXPECT_EQ(compiled.house.levels.size(), 1u);
  const auto& level = compiled.house.levels.front();
  bool gable_infill = false;
  bool upper_window = false;
  for (const auto& object : level.objects) {
    if (object.type_id == "gable_infill") gable_infill = true;
    if (object.type_id == "window" && object.sill > 3000.0)
      upper_window = true;
  }
  EXPECT_TRUE(gable_infill);
  EXPECT_TRUE(upper_window);
}

TEST(HousePlanWingsTest, AcceptsPorchOnChamferedPolygonFront) {
  const auto compiled = compile_house_declaration(R"(house "poly-porch"
units mm
footprint polygon 0 0 9000 0 9000 6000 7000 8000 0 8000
walls height 3000 thickness 250 finish plaster
window wall 0 1000 1500 1500 900
door wall 0 4500 1000 2100 0
porch front offset 4000 width 2200 depth 1500 top 300 thickness 150 column_height 2400 steps 2
roof_segment hip x 4500 y 4000 width 9000 depth 8000 rise 1800 overhang 500 thickness 180
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  int decks = 0, columns = 0, canopies = 0;
  for (const auto& object : compiled.house.levels[0].objects) {
    if (object.type_id == "porch_deck") ++decks;
    if (object.type_id == "porch_column") ++columns;
    if (object.type_id == "roof_gable_y") ++canopies;
  }
  EXPECT_EQ(decks, 1);
  EXPECT_EQ(columns, 2);
  EXPECT_EQ(canopies, 1);
}

TEST(HousePlanWingsTest, RejectsPorchOnPolygonWithoutHorizontalFront) {
  const auto compiled = compile_house_declaration(R"(house "poly-angled-front"
units mm
footprint polygon 0 0 8000 2000 9000 6000 0 8000
walls height 3000 thickness 250 finish plaster
door wall 0 2000 1000 2100 0
porch front offset 1000 width 1800 depth 1200 top 300 thickness 150 column_height 2400 steps 2
roof_segment hip x 4500 y 4000 width 9000 depth 8000 rise 1800 overhang 500 thickness 180
)");
  EXPECT_FALSE(compiled.ok);
}

TEST(HousePlanWingsTest, CompilesBalconyOnUpperStorey) {
  const auto compiled = compile_house_declaration(R"(house "balcony-two"
units mm
storeys 2
footprint 9000 8000
walls height 3000 thickness 250 finish plaster
window front offset 1000 width 1200 height 1200 sill 900
window front offset 1000 width 1200 height 1200 sill 3900
door front offset 4500 width 1000 height 2100 sill 0
balcony front offset 3000 width 3000 depth 1200 top 3300 thickness 150 railing
roof gable ridge y rise 1800 overhang 500 thickness 180
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  ASSERT_EQ(compiled.house.levels.size(), 2u);
  int ground_decks = 0, upper_decks = 0, upper_rails = 0;
  for (const auto& object : compiled.house.levels[0].objects)
    if (object.type_id == "porch_deck") ++ground_decks;
  for (const auto& object : compiled.house.levels[1].objects) {
    if (object.type_id == "porch_deck") ++upper_decks;
    if (object.type_id == "porch_railing") ++upper_rails;
  }
  EXPECT_EQ(ground_decks, 0);
  EXPECT_EQ(upper_decks, 1);
  EXPECT_GT(upper_rails, 0);
}

TEST(HousePlanWingsTest, CompilesBrownMaterialVariants) {
  const auto compiled = compile_house_declaration(R"(house "brown"
units mm
footprint 9000 8000
walls height 3000 thickness 250 finish brick
material wall brick_brown
material roof roof_brown
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
}

TEST(HousePlanWingsTest, CompilesDormer) {
  const auto compiled = compile_house_declaration(R"(house "dormer"
units mm
footprint 9000 8000
walls height 3000 thickness 250 finish plaster
roof_segment hip x 4500 y 4000 width 9000 depth 8000 rise 1800 overhang 600
dormer front offset 3000 width 1500 depth 1200 rise 700 sill 4200
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  bool roof = false, panel = false;
  for (const auto& object : compiled.house.levels[0].objects) {
    if (object.type_id == "roof_gable_y") roof = true;
    if (object.type_id == "gable_panel") panel = true;
  }
  EXPECT_TRUE(roof);
  EXPECT_TRUE(panel);
}

TEST(HousePlanWingsTest, BalconySupportsColumns) {
  const auto compiled = compile_house_declaration(R"(house "balcony"
units mm
footprint 9000 8000
storeys 2
walls height 3000 thickness 250 finish plaster
balcony front offset 1000 width 3000 depth 1200 top 3000 thickness 150 railing columns 2
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  int columns = 0;
  for (const auto& level : compiled.house.levels) {
    for (const auto& object : level.objects) {
      if (object.type_id != "porch_column") continue;
      ++columns;
      EXPECT_NEAR(object.height, 2850.0, 1.0);
      EXPECT_NEAR(object.sill, 0.0, 1.0);
    }
  }
  EXPECT_EQ(columns, 2);
}

TEST(HousePlanWingsTest, CompilesPerFloorFootprint) {
  const auto compiled = compile_house_declaration(R"(house "floors"
units mm
footprint 9000 8000
storeys 2
floor 2 footprint 6000 5000
walls height 3000 thickness 250 finish plaster
roof gable ridge y rise 2000 overhang 600
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  ASSERT_EQ(compiled.house.levels.size(), 2u);
  const HouseWalls ground = build_level_walls(compiled.house.levels[0]);
  const HouseWalls upper = build_level_walls(compiled.house.levels[1]);
  ASSERT_TRUE(ground.ok()) << ground.error;
  ASSERT_TRUE(upper.ok()) << upper.error;
  double ground_max_x = 0.0, ground_max_y = 0.0;
  double upper_max_x = 0.0, upper_max_y = 0.0;
  for (const auto& wall : ground.walls) {
    ground_max_x = std::max({ground_max_x, wall.start.x, wall.end.x});
    ground_max_y = std::max({ground_max_y, wall.start.y, wall.end.y});
  }
  for (const auto& wall : upper.walls) {
    upper_max_x = std::max({upper_max_x, wall.start.x, wall.end.x});
    upper_max_y = std::max({upper_max_y, wall.start.y, wall.end.y});
  }
  EXPECT_NEAR(ground_max_x, 9000.0, 1.0);
  EXPECT_NEAR(ground_max_y, 8000.0, 1.0);
  EXPECT_NEAR(upper_max_x, 7500.0, 1.0);
  EXPECT_NEAR(upper_max_y, 6500.0, 1.0);
  bool roof_found = false;
  for (const auto& object : compiled.house.levels[1].objects) {
    if (object.type_id != "roof_gable_y") continue;
    roof_found = true;
    EXPECT_NEAR(object.width, 7200.0, 1.0);
    EXPECT_NEAR(object.depth, 6200.0, 1.0);
  }
  EXPECT_TRUE(roof_found);
}

TEST(HousePlanWingsTest, PlacesPorchStepsAtSide) {
  const auto compiled = compile_house_declaration(R"(house "steps"
units mm
footprint 9000 8000
walls height 3000 thickness 250 finish plaster
porch front offset 1000 width 3000 depth 1500 top 300 thickness 150 column_height 2500 steps 3 steps_side left steps_width 1200
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  bool found = false;
  for (const auto& object : compiled.house.levels[0].objects) {
    if (object.type_id != "porch_step") continue;
    found = true;
    EXPECT_NEAR(object.x, 1600.0, 1.0);
    EXPECT_NEAR(object.width, 1200.0, 1.0);
  }
  EXPECT_TRUE(found);
}

TEST(HousePlanWingsTest, CompilesPorchRoofTypes) {
  const std::string header =
      "house \"porch-roof\"\nunits mm\nfootprint 9000 8000\n"
      "walls height 3000 thickness 250 finish plaster\n"
      "porch front offset 1000 width 3000 depth 1500 top 300 thickness 150 "
      "column_height 2500 steps 2 roof ";
  const std::pair<const char*, const char*> cases[] = {
      {"gable", "roof_gable_y"}, {"shed", "roof_lean_to"}, {"shed_x", "porch_roof_shed"}, {"hip", "roof"}};
  for (const auto& item : cases) {
    const auto compiled = compile_house_declaration(
        header + item.first + "\n");
    ASSERT_TRUE(compiled.ok) << item.first << ": " << compiled.error;
    bool found = false;
    for (const auto& object : compiled.house.levels[0].objects)
      if (object.type_id == item.second) found = true;
    EXPECT_TRUE(found) << item.first << " expected " << item.second;
  }
  const auto no_roof =
      compile_house_declaration(header + "none\n");
  ASSERT_TRUE(no_roof.ok) << no_roof.error;
  for (const auto& object : no_roof.house.levels[0].objects)
    EXPECT_NE(object.type_id, "roof") << object.type_id;
}

TEST(HousePlanWingsTest, CompilesBrickAndSidingWallFinishes) {
  for (const char* finish : {"brick", "siding"}) {
    const std::string text = std::string("house \"finish\"\nunits mm\n"
        "footprint 9000 8000\nwalls height 3000 thickness 250 finish ") +
        finish + "\n";
    const auto compiled = compile_house_declaration(text);
    ASSERT_TRUE(compiled.ok) << compiled.error;
  }
}

TEST(HousePlanWingsTest, EncodesPanelFinishAsCanonicalPanels) {
  const auto compiled = compile_house_declaration(R"(house "panel"
units mm
footprint 9000 8000
walls height 3000 thickness 250 finish panel
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  EXPECT_EQ(compiled.house.settings.wall_finish, "panels");
  ProjectData project;
  project.sketch = compiled.house.levels.front().plan;
  project.house = compiled.house;
  const auto bytes = encode_project(project);
  ASSERT_TRUE(bytes.has_value());
  const auto decoded = decode_project(*bytes);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  const ProjectData& restored = std::get<ProjectData>(decoded);
  ASSERT_TRUE(restored.house.has_value());
  EXPECT_EQ(restored.house->settings.wall_finish, "panels");
}

TEST(HousePlanWingsTest, RejectsUnknownWallFinish) {
  const auto compiled = compile_house_declaration(R"(house "bad-finish"
units mm
footprint 9000 8000
walls height 3000 thickness 250 finish flat
)");
  EXPECT_FALSE(compiled.ok);
  EXPECT_NE(compiled.error.find("finish"), std::string::npos) << compiled.error;
}

TEST(HousePlanWingsTest, KeepsRepeatedPorchStoopAndBalcony) {
  const auto compiled = compile_house_declaration(R"(house "multi-outdoor"
units mm
footprint 12000 8000
walls height 3000 thickness 250 finish plaster
porch front offset 500 width 2500 depth 1500 top 300 thickness 150 column_height 2400 steps 2
porch front offset 8500 width 2500 depth 1500 top 300 thickness 150 column_height 2400 steps 2
stoop front offset 3500 width 1400 depth 1200 top 300 thickness 150 steps 2
stoop front offset 5500 width 1400 depth 1200 top 300 thickness 150 steps 2
storeys 2
balcony front offset 500 width 2500 depth 1200 top 3300 thickness 150
balcony front offset 4500 width 2500 depth 1200 top 3300 thickness 150
balcony front offset 8500 width 2500 depth 1200 top 3300 thickness 150
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  int decks = 0, porch_roofs = 0;
  for (const auto& level : compiled.house.levels)
    for (const auto& object : level.objects) {
      if (object.type_id == "porch_deck") ++decks;
      if (object.type_id == "roof_gable_y") ++porch_roofs;
    }
  EXPECT_EQ(decks, 7);
  EXPECT_EQ(porch_roofs, 2);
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


TEST(HousePlanWingsTest, RoofSegmentsPlaceHipOverPolygon) {
  const std::string text = u_house() +
      "roof_segment hip x 5500 y 4000 width 11000 depth 8000 rise 1500 "
      "overhang 450\n";
  const auto compiled = compile_house_declaration(text);
  ASSERT_TRUE(compiled.ok) << compiled.error;
  const auto& objects = compiled.house.levels[0].objects;
  const auto it = std::find_if(objects.begin(), objects.end(), [](const auto& o) {
    return o.type_id == "roof";
  });
  ASSERT_NE(it, objects.end());
  EXPECT_EQ(it->wall, -1);
  EXPECT_DOUBLE_EQ(it->x, 5500.0);
  EXPECT_DOUBLE_EQ(it->y, 4000.0);
  EXPECT_DOUBLE_EQ(it->width, 11900.0);
  EXPECT_DOUBLE_EQ(it->depth, 8900.0);
  EXPECT_DOUBLE_EQ(it->height, 1500.0);
  EXPECT_DOUBLE_EQ(it->sill, 3000.0);
}

TEST(HousePlanWingsTest, RoofSegmentsPlaceGableWithRidge) {
  const std::string text = u_house() +
      "roof_segment gable ridge y x 5500 y 4000 width 11000 depth 8000 "
      "rise 1500 overhang 400 thickness 180\n";
  const auto compiled = compile_house_declaration(text);
  ASSERT_TRUE(compiled.ok) << compiled.error;
  const auto& objects = compiled.house.levels[0].objects;
  const auto it = std::find_if(objects.begin(), objects.end(), [](const auto& o) {
    return o.type_id == "roof_gable_y";
  });
  ASSERT_NE(it, objects.end());
  EXPECT_DOUBLE_EQ(it->width, 11800.0);
  EXPECT_DOUBLE_EQ(it->depth, 8800.0);
  EXPECT_DOUBLE_EQ(it->height, 1500.0);
  EXPECT_EQ(it->parameter_overrides.at("width"), "11000");
  EXPECT_EQ(it->parameter_overrides.at("overhang"), "400");
}


TEST(HousePlanWingsTest, RoofSegmentsSupportLeanTo) {
  const std::string text = u_house() +
      "roof_segment lean-to x 5500 y 4000 width 11000 depth 8000 "
      "rise 1200 overhang 400 thickness 180\n";
  const auto compiled = compile_house_declaration(text);
  ASSERT_TRUE(compiled.ok) << compiled.error;
  const auto& objects = compiled.house.levels[0].objects;
  const auto it = std::find_if(objects.begin(), objects.end(), [](const auto& o) {
    return o.type_id == "roof_lean_to";
  });
  ASSERT_NE(it, objects.end());
  EXPECT_DOUBLE_EQ(it->width, 11000.0);
  EXPECT_DOUBLE_EQ(it->depth, 8800.0);
  EXPECT_DOUBLE_EQ(it->height, 1200.0);
  EXPECT_EQ(it->parameter_overrides.at("rise"), "1200");
}
TEST(HousePlanWingsTest, StoopBuildsDeckAndStepsWithoutCanopy) {
  const auto compiled = compile_house_declaration(R"(house "stoop"
units mm
footprint 9000 8000
walls height 3000 thickness 250 finish plaster
stoop front offset 500 width 2000 depth 1200 top 300 thickness 150 steps 3
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  int decks = 0, steps = 0, roofs = 0, columns = 0;
  for (const auto& object : compiled.house.levels[0].objects) {
    if (object.type_id == "porch_deck") ++decks;
    if (object.type_id == "porch_step") ++steps;
    if (object.type_id == "roof_gable_y" || object.type_id == "roof") ++roofs;
    if (object.type_id == "porch_column") ++columns;
  }
  EXPECT_EQ(decks, 1);
  EXPECT_EQ(steps, 3);
  EXPECT_EQ(roofs, 0);
  EXPECT_EQ(columns, 0);
}

TEST(HousePlanWingsTest, StoopOnPolygonWallUsesWallNormal) {
  const std::string text = u_house() +
      "stoop wall 0 offset 500 width 2000 depth 1200 top 300 thickness 150 "
      "steps 3\n";
  const auto compiled = compile_house_declaration(text);
  ASSERT_TRUE(compiled.ok) << compiled.error;
  const auto& objects = compiled.house.levels[0].objects;
  const auto deck = std::find_if(objects.begin(), objects.end(), [](const auto& o) {
    return o.type_id == "porch_deck";
  });
  ASSERT_NE(deck, objects.end());
  EXPECT_DOUBLE_EQ(deck->x, 1500.0);
  EXPECT_DOUBLE_EQ(deck->y, -600.0);
  EXPECT_DOUBLE_EQ(deck->width, 2000.0);
  EXPECT_DOUBLE_EQ(deck->depth, 1200.0);
  int steps = 0;
  for (const auto& object : objects)
    if (object.type_id == "porch_step") ++steps;
  EXPECT_EQ(steps, 3);
}


TEST(HousePlanWingsTest, ComposesMultipleGableAndHipSegments) {
  const std::string text = l_house() +
      "roof_segment gable ridge y x 2500 y 7000 width 5000 depth 6000 "
      "rise 1800 overhang 300 thickness 180\n"
      "roof_segment gable ridge y x 7500 y 3000 width 5000 depth 6000 "
      "rise 1800 overhang 300 thickness 180\n"
      "roof_segment hip x 7000 y 7000 width 6000 depth 2000 rise 1200 "
      "overhang 250\n";
  const auto compiled = compile_house_declaration(text);
  ASSERT_TRUE(compiled.ok) << compiled.error;
  int gables = 0, hips = 0;
  for (const auto& object : compiled.house.levels[0].objects) {
    if (object.type_id == "roof_gable_y") ++gables;
    if (object.type_id == "roof") ++hips;
  }
  EXPECT_EQ(gables, 2);
  EXPECT_EQ(hips, 1);
}
TEST(HousePlanWingsTest, ParsesExplicitSceneObjects) {
  const std::string text = u_house() +
      "scene tree x 3000 y -5000 scale 1.2 rotation 30\n"
      "scene shrub x 2000 y -4000 scale 0.8\n"
      "scene boulder x 1500 y -3500 scale 0.7\n"
      "scene path x 0 y -2500 width 3000 depth 1200 rotation 5\n"
      "scene fence x 0 y 5000 width 10000 rotation 90\n"
      "scene garden x 2000 y -1500 width 3000 depth 800\n";
  const auto compiled = compile_house_declaration(text);
  ASSERT_TRUE(compiled.ok) << compiled.error;
  ASSERT_TRUE(compiled.house.settings.photo_brief.has_value());
  const auto& objects = compiled.house.settings.photo_brief->objects;
  ASSERT_EQ(objects.size(), 6u);
  EXPECT_EQ(objects[0].kind, "tree");
  EXPECT_DOUBLE_EQ(objects[0].x, 3000.0);
  EXPECT_DOUBLE_EQ(objects[0].y, -5000.0);
  EXPECT_DOUBLE_EQ(objects[0].scale, 1.2);
  EXPECT_DOUBLE_EQ(objects[0].rotation, 30.0);
  EXPECT_EQ(objects[3].kind, "path");
  EXPECT_DOUBLE_EQ(objects[3].width, 3000.0);
  EXPECT_DOUBLE_EQ(objects[4].depth, 0.0);
  EXPECT_EQ(objects[5].kind, "garden");
  EXPECT_DOUBLE_EQ(objects[5].depth, 800.0);
}


TEST(HousePlanWingsTest, PolygonPlinthAndChimneyCompile) {
  const std::string text = u_house() +
      "plinth 800\n"
      "chimney 1000 2000 500 500 2200 800 220\n";
  const auto compiled = compile_house_declaration(text);
  ASSERT_TRUE(compiled.ok) << compiled.error;
  int plinths = 0, chimneys = 0, caps = 0;
  for (const auto& object : compiled.house.levels[0].objects) {
    if (object.type_id == "plinth") ++plinths;
    if (object.type_id == "chimney") ++chimneys;
    if (object.type_id == "chimney_cap") ++caps;
  }
  EXPECT_EQ(plinths, 8);
  EXPECT_EQ(chimneys, 1);
  EXPECT_EQ(caps, 1);
}

TEST(HousePlanWingsTest, PolygonQuoinsCompileAsCornerColumns) {
  const std::string text = u_house() + "quoins\n";
  const auto compiled = compile_house_declaration(text);
  ASSERT_TRUE(compiled.ok) << compiled.error;
  int corners = 0;
  for (const auto& object : compiled.house.levels[0].objects)
    if (object.type_id == "column") ++corners;
  EXPECT_EQ(corners, 8);
}
TEST(HousePlanWingsTest, AcceptsLabeledWindowAndDoorWallForms) {
  const auto labeled = compile_house_declaration(
      "house \"labeled\"\nunits mm\n"
      "footprint polygon 0 0 4000 0 4000 3000 0 3000\n"
      "walls height 3000 thickness 250 finish plaster\n"
      "window wall 0 offset 500 width 1200 height 1200 sill 900\n"
      "door wall 1 offset 500 width 1000 height 2100 sill 0\n");
  ASSERT_TRUE(labeled.ok) << labeled.error;
  int windows = 0, doors = 0;
  for (const auto& object : labeled.house.levels[0].objects) {
    if (object.type_id == "window") ++windows;
    if (object.type_id == "entry_door") ++doors;
  }
  EXPECT_EQ(windows, 1);
  EXPECT_EQ(doors, 1);
  const auto side_labels = compile_house_declaration(R"(house "side-labels"
units mm
footprint 9000 8000
walls height 3000 thickness 250 finish plaster
window front offset 1000 width 1200 height 1200 sill 900
door front offset 5000 width 1000 height 2100 sill 0
)");
  ASSERT_TRUE(side_labels.ok) << side_labels.error;
  int side_windows = 0, side_doors = 0;
  for (const auto& object : side_labels.house.levels[0].objects) {
    if (object.type_id == "window") ++side_windows;
    if (object.type_id == "entry_door") ++side_doors;
  }
  EXPECT_EQ(side_windows, 1);
  EXPECT_EQ(side_doors, 1);
}

TEST(HousePlanWingsTest, RejectsUnknownMaterialId) {
  const auto compiled = compile_house_declaration(R"(house "bad-material"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
material wall plaster_sage
)");
  ASSERT_FALSE(compiled.ok);
  EXPECT_NE(compiled.error.find("material"), std::string::npos);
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
        std::string("stoop front offset 1000 width 2000 depth 1200 top 300 "
                    "thickness 150 steps 3")}) {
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

TEST(HousePlanWingsTest, RaisesDoorSillToRaisedPorchTop) {
  const std::string declaration = R"(house "x"
units mm
footprint 5000 5000
walls height 2700 thickness 250 finish plaster
door front offset 3000 width 900 height 2100 sill 0
door front offset 200 width 900 height 2100 sill 0
porch front offset 2500 width 1500 depth 1200 top 400 thickness 150 column_height 1800 steps 2
roof gable ridge y rise 1500 overhang 300 thickness 140
)";
  const auto compiled = compile_house_declaration(declaration);
  ASSERT_TRUE(compiled.ok) << compiled.error;
  std::map<double, double> sills;
  for (const auto& object : compiled.house.levels.front().objects)
    if (object.type_id == "entry_door") sills[object.offset] = object.sill;
  ASSERT_EQ(sills.count(3000.0), 1u);
  ASSERT_EQ(sills.count(200.0), 1u);
  EXPECT_DOUBLE_EQ(sills[3000.0], 400.0);
  EXPECT_DOUBLE_EQ(sills[200.0], 0.0);
}

}  // namespace
TEST(HousePlanWingsTest, CompilesArchedWindows) {
  const auto compiled = compile_house_declaration(R"(house "arch"
units mm
footprint 6000 5000
walls height 3000 thickness 250 finish plaster
window front offset 1000 width 1400 height 1600 sill 900 arch
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  int window_arch = 0, glazing_arch = 0, trim_arch = 0, sill = 0;
  for (const auto& object : compiled.house.levels.front().objects) {
    if (object.type_id == "window_arch") ++window_arch;
    if (object.type_id == "glazing_arch") ++glazing_arch;
    if (object.type_id == "window_trim_arch") ++trim_arch;
    if (object.type_id == "window_sill") ++sill;
  }
  EXPECT_EQ(window_arch, 1);
  EXPECT_EQ(glazing_arch, 1);
  EXPECT_EQ(trim_arch, 1);
  EXPECT_EQ(sill, 1);
}

TEST(HousePlanWingsTest, RejectsTooShortArchedWindow) {
  const auto compiled = compile_house_declaration(R"(house "arch-short"
units mm
footprint 6000 5000
walls height 3000 thickness 250 finish plaster
window front offset 1000 width 1400 height 600 sill 900 arch
)");
  EXPECT_FALSE(compiled.ok);
  EXPECT_NE(compiled.error.find("arched window is too short"),
            std::string::npos);
}

TEST(HousePlanWingsTest, AcceptsPorchOnPartialHorizontalPolygonSegment) {
  const auto compiled = compile_house_declaration(R"(house "partial-porch"
units mm
footprint polygon 0 0 4000 0 4000 2000 7000 2000 7000 0 10000 0 10000 6000 0 6000
walls height 3000 thickness 250 finish plaster
door wall 4 offset 1200 width 1000 height 2100 sill 0
porch wall 4 offset 500 width 2000 depth 1500 top 300 thickness 150 column_height 2400 steps 2
roof_segment hip x 5000 y 3000 width 10000 depth 6000 rise 2000 overhang 500
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  int decks = 0, columns = 0, steps = 0;
  for (const auto& object : compiled.house.levels.front().objects) {
    if (object.type_id == "porch_deck") ++decks;
    if (object.type_id == "porch_column") ++columns;
    if (object.type_id == "porch_step") ++steps;
  }
  EXPECT_EQ(decks, 1);
  EXPECT_EQ(columns, 2);
  EXPECT_EQ(steps, 2);
}

TEST(HousePlanWingsTest, RejectsRoofedPorchOnNonHorizontalSegment) {
  const auto compiled = compile_house_declaration(R"(house "side-porch"
units mm
footprint polygon 0 0 4000 0 4000 2000 7000 2000 7000 0 10000 0 10000 6000 0 6000
walls height 3000 thickness 250 finish plaster
porch wall 5 offset 500 width 1500 depth 1200 top 300 thickness 150 column_height 2400 steps 1
)");
  EXPECT_FALSE(compiled.ok);
  EXPECT_NE(compiled.error.find("side porch requires roof none"),
            std::string::npos);
}

TEST(HousePlanWingsTest, CompilesArchedDoors) {
  const auto compiled = compile_house_declaration(R"(house "door-arch"
units mm
footprint 6000 5000
walls height 3000 thickness 250 finish plaster
door front offset 1000 width 1000 height 2100 sill 0 arch
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  int doors = 0, plates = 0;
  for (const auto& object : compiled.house.levels.front().objects) {
    if (object.type_id == "entry_door") ++doors;
    if (object.type_id == "window_arch") ++plates;
    EXPECT_NE(object.type_id, "window_trim_arch");
    EXPECT_NE(object.type_id, "glazing_arch");
  }
  EXPECT_EQ(doors, 1);
  EXPECT_EQ(plates, 1);
}

TEST(HousePlanWingsTest, RejectsTooShortArchedDoor) {
  const auto compiled = compile_house_declaration(R"(house "door-arch-short"
units mm
footprint 6000 5000
walls height 3000 thickness 250 finish plaster
door front offset 1000 width 1400 height 600 sill 0 arch
)");
  EXPECT_FALSE(compiled.ok);
  EXPECT_NE(compiled.error.find("arched door is too short"),
            std::string::npos);
}

TEST(HousePlanWingsTest, AcceptsLeanToRidgeX) {
  const auto compiled = compile_house_declaration(R"(house "shed-x"
units mm
footprint 10000 8000
walls height 3000 thickness 250 finish plaster
roof_segment lean-to ridge x x 5000 y 4000 width 10000 depth 8000 rise 1500 overhang 400
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  bool found = false;
  for (const auto& object : compiled.house.levels.front().objects)
    if (object.type_id == "roof_lean_to_x") found = true;
  EXPECT_TRUE(found);
}

TEST(HousePlanWingsTest, AcceptsLeanToRidgeY) {
  const auto compiled = compile_house_declaration(R"(house "shed-y"
units mm
footprint 10000 8000
walls height 3000 thickness 250 finish plaster
roof_segment lean-to ridge y x 5000 y 4000 width 10000 depth 8000 rise 1500 overhang 400
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  bool found = false;
  for (const auto& object : compiled.house.levels.front().objects)
    if (object.type_id == "roof_lean_to") found = true;
  EXPECT_TRUE(found);
}

TEST(HousePlanWingsTest, AcceptsShedWallForLeanTo) {
  const auto compiled = compile_house_declaration(R"(house "shed-wall"
units mm
footprint 10000 8000
walls height 3000 thickness 250 finish plaster
roof_segment lean-to ridge y x 5000 y 4000 width 10000 depth 8000 rise 1800 overhang 400
shed wall right
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  bool found = false;
  for (const auto& object : compiled.house.levels.front().objects)
    if (object.type_id == "shed_infill") found = true;
  EXPECT_TRUE(found);
}

TEST(HousePlanWingsTest, RejectsShedWallWithoutLeanTo) {
  const auto compiled = compile_house_declaration(R"(house "shed-wall-missing"
units mm
footprint 10000 8000
walls height 3000 thickness 250 finish plaster
roof gable ridge y rise 1800 overhang 500
shed wall left
)");
  EXPECT_FALSE(compiled.ok);
  EXPECT_NE(compiled.error.find("require"), std::string::npos);
}

TEST(HousePlanWingsTest, RejectsShedWallOnLowSide) {
  const auto compiled = compile_house_declaration(R"(house "shed-wall-low"
units mm
footprint 10000 8000
walls height 3000 thickness 250 finish plaster
roof_segment lean-to ridge y x 5000 y 4000 width 10000 depth 8000 rise 1800 overhang 400
shed wall left
)");
  EXPECT_FALSE(compiled.ok);
  EXPECT_NE(compiled.error.find("high side"), std::string::npos);
}

TEST(HousePlanWingsTest, AcceptsTerraceMarkers) {
  const auto compiled = compile_house_declaration(R"(house "terrace-markers"
units mm
footprint 9000 7000
walls height 3000 thickness 250 finish plaster
porch front offset 100 width 2000 depth 1200 top 300 thickness 150 column_height 2200 steps 2 terrace
stoop front offset 3000 width 1500 depth 1200 top 300 thickness 150 steps 2 terrace
balcony front offset 5000 width 2000 depth 1200 top 3300 thickness 150 railing terrace
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
}

TEST(HousePlanWingsTest, AcceptsAtticMarker) {
  const auto compiled = compile_house_declaration(R"(house "attic-marker"
units mm
footprint 9000 7000
walls height 3000 thickness 250 finish plaster
roof gable ridge y rise 2600 overhang 500
gable wall front
gable wall back
attic
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
}

TEST(HousePlanWingsTest, AcceptsSidePorchOnVerticalWall) {
  const auto compiled = compile_house_declaration(R"(house "side-porch"
units mm
footprint 10000 8000
walls height 3000 thickness 250 finish plaster
roof gable ridge y rise 1500 overhang 500
porch wall 1 offset 1000 width 3000 depth 2000 top 400 thickness 150 column_height 2200 steps 2 railing roof none terrace
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  int decks = 0, columns = 0, rails = 0, steps = 0;
  for (const auto& object : compiled.house.levels.front().objects) {
    if (object.type_id == "porch_deck") ++decks;
    if (object.type_id == "porch_column") ++columns;
    if (object.type_id == "porch_railing_x") ++rails;
    if (object.type_id == "porch_step") ++steps;
  }
  EXPECT_EQ(decks, 1);
  EXPECT_EQ(columns, 2);
  EXPECT_EQ(rails, 2);
  EXPECT_EQ(steps, 2);
}

TEST(HousePlanWingsTest, SidePorchShedRoofSlopesOutward) {
  const auto compiled = compile_house_declaration(R"(house "side-porch-shed"
units mm
footprint 10000 8000
walls height 3000 thickness 250 finish plaster
roof gable ridge y rise 1500 overhang 500
porch wall 1 offset 1000 width 3000 depth 2000 top 300 thickness 150 column_height 2400 steps 0 roof shed_x roof_rise 300 roof_overhang 200
porch wall 3 offset 1000 width 3000 depth 2000 top 300 thickness 150 column_height 2400 steps 0 roof shed_x roof_rise 300 roof_overhang 200
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  bool right_found = false, left_found = false;
  for (const auto& object : compiled.house.levels.front().objects) {
    if (object.type_id == "side_roof_shed_right") {
      right_found = true;
      EXPECT_NEAR(object.x, 11100.0, 1.0);
      EXPECT_NEAR(object.y, 2500.0, 1.0);
      EXPECT_NEAR(object.width, 2200.0, 1.0);
      EXPECT_NEAR(object.depth, 3400.0, 1.0);
      EXPECT_NEAR(object.height, 300.0, 1.0);
      EXPECT_EQ(object.parameter_overrides.at("width"), "2200");
      EXPECT_EQ(object.parameter_overrides.at("depth"), "3400");
      EXPECT_EQ(object.parameter_overrides.at("overhang"), "0");
    }
    if (object.type_id == "side_roof_shed_left") {
      left_found = true;
      EXPECT_NEAR(object.x, -1100.0, 1.0);
      EXPECT_NEAR(object.y, 5500.0, 1.0);
      EXPECT_NEAR(object.width, 2200.0, 1.0);
      EXPECT_NEAR(object.depth, 3400.0, 1.0);
    }
  }
  EXPECT_TRUE(right_found);
  EXPECT_TRUE(left_found);
}

TEST(HousePlanWingsTest, RejectsSidePorchShedRoofOnSlantedWall) {
  const auto compiled = compile_house_declaration(R"(house "slanted-side-porch"
units mm
footprint polygon 0 0 10000 0 11000 8000 0 8000
walls height 3000 thickness 250 finish plaster
roof_segment hip x 5500 y 4000 width 11000 depth 8000 rise 2000 overhang 500
porch wall 1 offset 500 width 2000 depth 1200 top 300 thickness 150 column_height 2400 steps 0 roof shed_x roof_rise 300
)");
  EXPECT_FALSE(compiled.ok);
  EXPECT_NE(compiled.error.find("side porch roof requires a vertical wall"),
            std::string::npos);
}

TEST(HousePlanWingsTest, RejectsRoofOnSidePorch) {
  const auto compiled = compile_house_declaration(R"(house "side-porch-roof"
units mm
footprint 10000 8000
walls height 3000 thickness 250 finish plaster
roof gable ridge y rise 1500 overhang 500
porch wall 1 offset 1000 width 3000 depth 2000 top 400 thickness 150 column_height 2200 steps 2 roof gable roof_rise 500
)");
  EXPECT_FALSE(compiled.ok);
  EXPECT_NE(compiled.error.find("roof none"), std::string::npos);
}

TEST(HousePlanWingsTest, PorchShedRoofSlopesAwayFromWall) {
  const auto compiled = compile_house_declaration(R"(house "porch-shed"
units mm
footprint 9000 7000
walls height 3000 thickness 250 finish plaster
porch front offset 1000 width 3000 depth 1500 top 300 thickness 150 column_height 2500 steps 0 roof shed_x roof_rise 700 roof_overhang 300
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  bool roof_found = false, trim_found = false;
  for (const auto& object : compiled.house.levels.front().objects) {
    if (object.type_id == "porch_roof_shed") {
      roof_found = true;
      EXPECT_NEAR(object.x, 2500.0, 1.0);
      EXPECT_NEAR(object.y, -900.0, 1.0);
      EXPECT_NEAR(object.width, 3600.0, 1.0);
      EXPECT_NEAR(object.depth, 1800.0, 1.0);
      EXPECT_EQ(object.parameter_overrides.at("width"), "1800");
      EXPECT_EQ(object.parameter_overrides.at("depth"), "3600");
      EXPECT_EQ(object.parameter_overrides.at("overhang"), "0");
    }
    if (object.type_id == "porch_roof_trim_shed") {
      trim_found = true;
      EXPECT_NEAR(object.y, -900.0, 1.0);
    }
  }
  EXPECT_TRUE(roof_found);
  EXPECT_TRUE(trim_found);
}

TEST(HousePlanWingsTest, AcceptsDoorCanopyWithoutDeck) {
  const auto compiled = compile_house_declaration(R"(house "canopy"
units mm
footprint 9000 7000
walls height 3000 thickness 250 finish plaster
canopy front offset 3600 width 1600 depth 700 top 2300 rise 250 roof shed overhang 150
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  int decks = 0, columns = 0, roofs = 0;
  for (const auto& object : compiled.house.levels.front().objects) {
    if (object.type_id == "porch_deck") ++decks;
    if (object.type_id == "porch_column") ++columns;
    if (object.type_id == "roof_lean_to") ++roofs;
  }
  EXPECT_EQ(decks, 0);
  EXPECT_EQ(columns, 0);
  EXPECT_EQ(roofs, 1);
}

TEST(HousePlanWingsTest, AcceptsPorchBracketsWithoutColumns) {
  const auto compiled = compile_house_declaration(R"(house "porch-brackets"
units mm
footprint 9000 7000
walls height 3000 thickness 250 finish plaster
porch front offset 2000 width 3000 depth 1500 top 400 thickness 150 column_height 2300 steps 2 railing brackets
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  int decks = 0, columns = 0, roofs = 0;
  for (const auto& object : compiled.house.levels.front().objects) {
    if (object.type_id == "porch_deck") ++decks;
    if (object.type_id == "porch_column") ++columns;
    if (object.type_id == "roof_gable_y") ++roofs;
  }
  EXPECT_EQ(decks, 1);
  EXPECT_EQ(columns, 0);
  EXPECT_EQ(roofs, 1);
}


TEST(HousePlanWingsTest, PorchFrontRailingFlanksSteps) {
  const auto compiled = compile_house_declaration(R"(house "porch-front-rail"
units mm
footprint 9000 7000
walls height 3000 thickness 250 finish plaster
porch front offset 2000 width 3000 depth 1500 top 400 thickness 150 column_height 2300 steps 2 steps_side center steps_width 1200 railing
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  int returns = 0, front = 0;
  for (const auto& object : compiled.house.levels.front().objects) {
    if (object.type_id == "porch_railing") ++returns;
    if (object.type_id == "porch_railing_x") ++front;
  }
  EXPECT_EQ(returns, 2);
  EXPECT_EQ(front, 2);
}

TEST(HousePlanWingsTest, BalconyFrontRailingIsContinuous) {
  const auto compiled = compile_house_declaration(R"(house "balcony-front-rail"
units mm
footprint 9000 7000
walls height 6000 thickness 250 finish plaster
balcony front offset 2000 width 3000 depth 1200 top 3300 thickness 150 railing
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  int returns = 0, front = 0;
  for (const auto& object : compiled.house.levels.front().objects) {
    if (object.type_id == "porch_railing") ++returns;
    if (object.type_id == "porch_railing_x") ++front;
  }
  EXPECT_EQ(returns, 2);
  EXPECT_EQ(front, 1);
}

TEST(HousePlanWingsTest, DormerCreatesFrontWindow) {
  const auto compiled = compile_house_declaration(R"(house "dormer-window"
units mm
footprint 9000 7000
walls height 3000 thickness 250 finish plaster
roof gable ridge x rise 3000 overhang 500
gable left
gable right
dormer front offset 1000 width 2200 depth 2500 rise 1500 sill 3000
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  bool frame_found = false, glass_found = false;
  for (const auto& object : compiled.house.levels.front().objects) {
    if (object.type_id == "dormer_window") {
      frame_found = true;
      EXPECT_NEAR(object.x, 2100.0, 1.0);
      EXPECT_NEAR(object.y, -2540.0, 1.0);
      EXPECT_NEAR(object.width, 792.0, 1.0);
      EXPECT_NEAR(object.height, 825.0, 1.0);
      EXPECT_NEAR(object.sill, 3120.0, 1.0);
      EXPECT_NEAR(object.depth, 80.0, 1.0);
    }
    if (object.type_id == "dormer_glazing") {
      glass_found = true;
      EXPECT_NEAR(object.x, 2100.0, 1.0);
      EXPECT_NEAR(object.y, -2560.0, 1.0);
      EXPECT_NEAR(object.width, 792.0, 1.0);
      EXPECT_NEAR(object.height, 825.0, 1.0);
      EXPECT_NEAR(object.sill, 3120.0, 1.0);
    }
  }
  EXPECT_TRUE(frame_found);
  EXPECT_TRUE(glass_found);
}

TEST(HousePlanWingsTest, AcceptsPhotoHighView) {
  const auto compiled = compile_house_declaration(R"(house "photo-high"
units mm
view photo_left_high
footprint 9000 7000
walls height 3000 thickness 250 finish plaster
roof gable ridge y rise 2000 overhang 400
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  EXPECT_EQ(compiled.house.settings.view_preset, "photo_left_high");
}

TEST(HousePlanWingsTest, AcceptsPhotoFrontView) {
  const auto compiled = compile_house_declaration(R"(house "photo-front"
units mm
view photo_front_left
footprint 9000 7000
walls height 3000 thickness 250 finish plaster
roof gable ridge y rise 2000 overhang 400
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  EXPECT_EQ(compiled.house.settings.view_preset, "photo_front_left");
}

TEST(HousePlanWingsTest, AcceptsFrontView) {
  const auto compiled = compile_house_declaration(R"(house "front-view"
units mm
view front
footprint 9000 7000
walls height 3000 thickness 250 finish plaster
roof gable ridge y rise 2000 overhang 400
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  EXPECT_EQ(compiled.house.settings.view_preset, "front");
}

TEST(HousePlanWingsTest, AcceptsPhotoRightView) {
  const auto compiled = compile_house_declaration(R"(house "photo-right"
units mm
view photo_right
footprint 9000 7000
walls height 3000 thickness 250 finish plaster
roof gable ridge y rise 2000 overhang 400
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  EXPECT_EQ(compiled.house.settings.view_preset, "photo_right");
}

TEST(HousePlanWingsTest, GableWallFlushIsOptIn) {
  const auto compiled = compile_house_declaration(R"(house "gable-flush"
units mm
footprint 9000 7000
walls height 3000 thickness 250 finish plaster
roof gable ridge y rise 2000 overhang 400
gable wall front flush
gable wall back flush
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  bool gable_front = false, gable_back = false;
  for (const auto& object : compiled.house.levels.front().objects) {
    if (object.type_id != "gable_infill_flush") continue;
    if (object.wall == 0) gable_front = true;
    else if (object.wall == 2) gable_back = true;
  }
  EXPECT_TRUE(gable_front);
  EXPECT_TRUE(gable_back);
}

TEST(HousePlanWingsTest, ShedWallFlushIsOptIn) {
  const auto compiled = compile_house_declaration(R"(house "shed-flush"
units mm
footprint 10000 8000
walls height 3000 thickness 250 finish plaster
roof_segment lean-to ridge y x 5000 y 4000 width 10000 depth 8000 rise 1800 overhang 400
shed wall right flush
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  bool found = false;
  for (const auto& object : compiled.house.levels.front().objects)
    if (object.type_id == "shed_infill_flush") found = true;
  EXPECT_TRUE(found);
}

TEST(HousePlanWingsTest, LeanToHighLeftUsesFlipAsset) {
  const auto compiled = compile_house_declaration(R"(house "lean-to-high-left"
units mm
footprint 9000 5000
walls height 3000 thickness 250 finish plaster
roof_segment lean-to ridge y high left x 4500 y 2500 width 9000 depth 5000 rise 1800 overhang 400 thickness 150
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  bool found = false;
  for (const auto& object : compiled.house.levels.front().objects)
    if (object.type_id == "roof_lean_to_flip") found = true;
  EXPECT_TRUE(found);
}

TEST(HousePlanWingsTest, LeanToHighLeftWallInfill) {
  const auto compiled = compile_house_declaration(R"(house "lean-to-high-left-wall"
units mm
footprint 9000 5000
walls height 3000 thickness 250 finish plaster
roof_segment lean-to ridge y high left x 4500 y 2500 width 9000 depth 5000 rise 1800 overhang 400 thickness 150 gable_wall front
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  int count = 0;
  for (const auto& object : compiled.house.levels.front().objects) {
    if (object.type_id != "gable_segment_infill") continue;
    ++count;
    EXPECT_NEAR(object.width, 9000.0, 1.0);
    EXPECT_NEAR(object.height, 1800.0, 1.0);
  }
  EXPECT_EQ(count, 1);
}

TEST(HousePlanWingsTest, AcceptsShedWallLeftForHighLeft) {
  const auto compiled = compile_house_declaration(R"(house "shed-high-left"
units mm
footprint 9000 5000
walls height 3000 thickness 250 finish plaster
roof_segment lean-to ridge y high left x 4500 y 2500 width 9000 depth 5000 rise 1800 overhang 400
shed wall left
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  bool found = false;
  for (const auto& object : compiled.house.levels.front().objects)
    if (object.type_id == "shed_infill") found = true;
  EXPECT_TRUE(found);
}

TEST(HousePlanWingsTest, RejectsShedWallRightForHighLeft) {
  const auto compiled = compile_house_declaration(R"(house "shed-high-left-low"
units mm
footprint 9000 5000
walls height 3000 thickness 250 finish plaster
roof_segment lean-to ridge y high left x 4500 y 2500 width 9000 depth 5000 rise 1800 overhang 400
shed wall right
)");
  EXPECT_FALSE(compiled.ok);
  EXPECT_NE(compiled.error.find("high side"), std::string::npos);
}

TEST(HousePlanWingsTest, LeanToWallInfill) {
  const auto compiled = compile_house_declaration(R"(house "lean-to-wall"
units mm
footprint 9000 5000
walls height 3000 thickness 250 finish plaster
roof_segment lean-to ridge y x 4500 y 2500 width 9000 depth 5000 rise 1800 overhang 400 thickness 150 gable_wall front
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  int count = 0;
  for (const auto& object : compiled.house.levels.front().objects) {
    if (object.type_id != "gable_segment_infill") continue;
    ++count;
    EXPECT_EQ(object.wall, 0);
    EXPECT_NEAR(object.width, 9000.0, 1.0);
    EXPECT_NEAR(object.height, 1800.0, 1.0);
    EXPECT_NEAR(object.sill, 3000.0, 1.0);
    EXPECT_NE(object.script.find("9000"), std::string::npos);
    EXPECT_NE(object.script.find("1800"), std::string::npos);
  }
  EXPECT_EQ(count, 1);
}

TEST(HousePlanWingsTest, LeanToWallInfillRejectsGablePanels) {
  const auto compiled = compile_house_declaration(R"(house "lean-to-gable-panels"
units mm
footprint 9000 5000
walls height 3000 thickness 250 finish plaster
roof_segment lean-to ridge y x 4500 y 2500 width 9000 depth 5000 rise 1800 overhang 400 thickness 150 gable front
)");
  EXPECT_FALSE(compiled.ok);
  EXPECT_NE(compiled.error.find("gable"), std::string::npos);
}

TEST(HousePlanWingsTest, LeanToWallInfillRidgeX) {
  const auto compiled = compile_house_declaration(R"(house "lean-to-wall-x"
units mm
footprint 9000 6000
walls height 3000 thickness 250 finish plaster
roof_segment lean-to ridge x x 4500 y 3000 width 9000 depth 6000 rise 1800 overhang 400 thickness 150 gable_wall right
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  bool found = false;
  for (const auto& object : compiled.house.levels.front().objects) {
    if (object.type_id != "gable_segment_infill") continue;
    found = true;
    EXPECT_NEAR(object.height, 1800.0, 1.0);
  }
  EXPECT_TRUE(found);
}

TEST(HousePlanWingsTest, RoofSegmentGableWalls) {
  const auto compiled = compile_house_declaration(R"(house "segment-gables"
units mm
footprint 12000 8000
walls height 3000 thickness 250 finish plaster
roof_segment gable ridge x x 6000 y 4000 width 12000 depth 8000 rise 2200 overhang 500 thickness 180 gable left gable right
roof_segment gable ridge y x 6000 y 1800 width 5400 depth 3600 rise 2000 overhang 600 thickness 180 gable front
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  int left = 0, right = 0, front = 0;
  for (const auto& object : compiled.house.levels.front().objects) {
    if (object.type_id == "gable_segment_wall_x") {
      if (object.x < 1.0) {
        ++left;
        EXPECT_NEAR(object.y, 4000.0, 1.0);
        EXPECT_NEAR(object.width, 100.0, 1.0);
        EXPECT_NEAR(object.depth, 8000.0, 1.0);
        EXPECT_NEAR(object.height, 2200.0, 1.0);
        EXPECT_NEAR(object.sill, 3000.0, 1.0);
      } else {
        ++right;
        EXPECT_NEAR(object.x, 12000.0, 1.0);
      }
    }
    if (object.type_id == "gable_segment_wall_y") {
      ++front;
      EXPECT_NEAR(object.x, 6000.0, 1.0);
      EXPECT_NEAR(object.y, 0.0, 1.0);
      EXPECT_NEAR(object.width, 5400.0, 1.0);
      EXPECT_NEAR(object.depth, 100.0, 1.0);
      EXPECT_NEAR(object.height, 2000.0, 1.0);
      EXPECT_NEAR(object.sill, 3000.0, 1.0);
    }
  }
  EXPECT_EQ(left, 1);
  EXPECT_EQ(right, 1);
  EXPECT_EQ(front, 1);
}

TEST(HousePlanWingsTest, RejectsRoofSegmentGableOnWrongRidge) {
  const auto compiled = compile_house_declaration(R"(house "segment-gable-wrong"
units mm
footprint 12000 8000
walls height 3000 thickness 250 finish plaster
roof_segment gable ridge x x 6000 y 4000 width 12000 depth 8000 rise 2200 overhang 500 thickness 180 gable front
)");
  EXPECT_FALSE(compiled.ok);
  EXPECT_NE(compiled.error.find("left or right"), std::string::npos);
}

TEST(HousePlanWingsTest, RoofSegmentGableWallInfill) {
  const auto compiled = compile_house_declaration(R"(house "segment-gable-wall"
units mm
footprint polygon 0 0 9400 0 9400 2200 12200 2200 12200 0 12730 0 12730 11180 0 11180
walls height 3400 thickness 250 finish plaster
attic
roof_segment gable ridge y x 6365 y 5590 width 12730 depth 11180 rise 5600 overhang 700 thickness 180 gable_wall front
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  int count = 0;
  bool left_wall = false, right_wall = false;
  for (const auto& object : compiled.house.levels.front().objects) {
    if (object.type_id != "gable_segment_infill") continue;
    ++count;
    EXPECT_FALSE(object.script.empty());
    EXPECT_NEAR(object.sill, 3400.0, 1.0);
    if (object.wall == 0) {
      left_wall = true;
      EXPECT_NEAR(object.width, 9400.0, 1.0);
      EXPECT_NEAR(object.height, 5600.0, 1.0);
    } else if (object.wall == 4) {
      right_wall = true;
      EXPECT_NEAR(object.width, 530.0, 1.0);
      EXPECT_GT(object.height, 0.0);
    }
  }
  EXPECT_EQ(count, 2);
  EXPECT_TRUE(left_wall);
  EXPECT_TRUE(right_wall);
}

TEST(HousePlanWingsTest, PorchColumnCount) {
  const auto compiled = compile_house_declaration(R"(house "porch-columns"
units mm
footprint 9000 7000
walls height 3000 thickness 250 finish plaster
roof gable ridge y rise 1800 overhang 400
porch front offset 500 width 5000 depth 1500 top 300 thickness 150 column_height 2400 steps 2 columns 4
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  std::vector<double> xs;
  for (const auto& object : compiled.house.levels.front().objects)
    if (object.type_id == "porch_column") xs.push_back(object.x);
  ASSERT_EQ(xs.size(), 4u);
  std::sort(xs.begin(), xs.end());
  EXPECT_NEAR(xs.front(), 710.0, 1.0);
  EXPECT_NEAR(xs.back(), 5290.0, 1.0);
  EXPECT_NEAR(xs[1], 710.0 + (5290.0 - 710.0) / 3.0, 1.0);
  EXPECT_NEAR(xs[2], 710.0 + 2.0 * (5290.0 - 710.0) / 3.0, 1.0);
}

TEST(HousePlanWingsTest, PorchColumnCountBracketsAndDefault) {
  const auto compiled = compile_house_declaration(R"(house "porch-columns-default"
units mm
footprint 9000 7000
walls height 3000 thickness 250 finish plaster
roof gable ridge y rise 1800 overhang 400
porch front offset 500 width 4000 depth 1200 top 300 thickness 150 column_height 2400 steps 1 brackets columns 4
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  int columns = 0;
  for (const auto& object : compiled.house.levels.front().objects)
    if (object.type_id == "porch_column") ++columns;
  EXPECT_EQ(columns, 0);
}

}  // namespace sketchcad
