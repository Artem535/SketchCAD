#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "sketchcad/house_declarative.h"
#include "sketchcad/house_levels.h"
#include "sketchcad/project_io.h"
#include "sketchcad/sketch.h"

namespace {

using sketchcad::HouseLevel;
using sketchcad::HousePlanObject;
using sketchcad::compile_house_declaration;
using sketchcad::valid_house_plan_object;
using sketchcad::HouseProject;
using sketchcad::decode_project;
using sketchcad::encode_project;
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

TEST(HouseProjectIo, CompilesDeclarativeGableCarportHouse) {
  std::ifstream file(std::string(SKETCHCAD_SOURCE_DIR) +
                     "/examples/photo-house-gable-carport.house");
  ASSERT_TRUE(file);
  const std::string bytes((std::istreambuf_iterator<char>(file)),
                          std::istreambuf_iterator<char>());
  const auto result = compile_house_declaration(bytes);
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_EQ(result.house.levels.size(), 1u);
  EXPECT_EQ(result.house.settings.roof_type, "gable");
  EXPECT_TRUE(result.house.settings.roof_enabled);
  EXPECT_EQ(result.house.settings.wall_color, "#efe4d4");
  EXPECT_EQ(result.house.settings.roof_color, "#4d4b48");
  EXPECT_EQ(result.house.settings.trim_color, "#f8f4ec");
  EXPECT_EQ(result.house.settings.panel_color, "#9f6938");
  EXPECT_EQ(result.house.settings.view_preset, "photo_left");
  EXPECT_EQ(result.house.settings.plinth_color, "#b09f86");
  const auto& objects = result.house.levels.front().objects;
  const auto count = [&objects](const char* type) {
    return std::count_if(objects.begin(), objects.end(),
                         [type](const HousePlanObject& object) {
                           return object.type_id == type;
                         });
  };
  EXPECT_EQ(count("window"), 2);
  const auto first_window = std::find_if(
      objects.begin(), objects.end(), [](const HousePlanObject& object) {
        return object.type_id == "window";
      });
  ASSERT_NE(first_window, objects.end());
  EXPECT_DOUBLE_EQ(first_window->offset, 650.0);
  EXPECT_DOUBLE_EQ(first_window->width, 1400.0);
  EXPECT_DOUBLE_EQ(first_window->height, 1600.0);
  EXPECT_DOUBLE_EQ(first_window->sill, 700.0);
  EXPECT_EQ(first_window->parameter_overrides.at("columns"), "2");
  EXPECT_EQ(first_window->parameter_overrides.at("rows"), "1");
  EXPECT_EQ(first_window->parameter_overrides.at("frame_width"), "110");
  EXPECT_EQ(count("window_trim"), 2);
  EXPECT_EQ(count("window_sill"), 2);
  EXPECT_EQ(count("glazing"), 2);
  EXPECT_EQ(count("window_curtain"), 2);
  const auto first_curtain = std::find_if(
      objects.begin(), objects.end(), [](const HousePlanObject& object) {
        return object.type_id == "window_curtain";
      });
  ASSERT_NE(first_curtain, objects.end());
  EXPECT_DOUBLE_EQ(first_curtain->offset, 840.0);
  EXPECT_DOUBLE_EQ(first_curtain->width, 1020.0);
  EXPECT_DOUBLE_EQ(first_curtain->height, 1220.0);
  EXPECT_DOUBLE_EQ(first_curtain->sill, 890.0);
  EXPECT_EQ(first_curtain->parameter_overrides.at("depth"), "60");
  EXPECT_EQ(count("roof_gable_y"), 0);
  EXPECT_EQ(count("roof_trim_gable_y"), 0);
  EXPECT_EQ(count("roof_gable_carport"), 1);
  EXPECT_EQ(count("roof_trim_gable_carport"), 1);
  EXPECT_EQ(count("roof_lean_to"), 0);
  EXPECT_EQ(count("roof_trim_lean_to"), 0);
  EXPECT_EQ(count("roof_gable"), 0);
  EXPECT_EQ(count("gable_panel"), 1);
  EXPECT_EQ(count("gable_band"), 1);
  EXPECT_EQ(count("gable_infill"), 0);
  EXPECT_EQ(count("entry_door"), 1);
  EXPECT_EQ(count("plinth"), 1);
  EXPECT_EQ(count("chimney"), 1);
  EXPECT_EQ(count("chimney_cap"), 1);
  EXPECT_EQ(count("porch"), 1);
  EXPECT_EQ(count("carport_roof"), 0);
  EXPECT_EQ(count("column"), 4);
  EXPECT_EQ(count("column_base"), 4);
  EXPECT_EQ(count("porch_column"), 0);
  EXPECT_EQ(count("gutter"), 0);
  EXPECT_EQ(count("gutter_y"), 2);
  EXPECT_EQ(count("downspout"), 2);
  const auto main_roof = std::find_if(
      objects.begin(), objects.end(), [](const HousePlanObject& object) {
        return object.type_id == "roof_gable_carport";
      });
  ASSERT_NE(main_roof, objects.end());
  EXPECT_EQ(main_roof->parameter_overrides.at("width"), "5640");
  EXPECT_EQ(main_roof->parameter_overrides.at("depth"), "10000");
  EXPECT_EQ(main_roof->parameter_overrides.at("height"), "1500");
  EXPECT_EQ(main_roof->parameter_overrides.at("overhang"), "500");
  EXPECT_EQ(main_roof->parameter_overrides.at("thickness"), "140");
  EXPECT_EQ(main_roof->parameter_overrides.at("center"), "0");
  EXPECT_EQ(main_roof->parameter_overrides.at("carport_width"), "2600");
  const auto main_trim = std::find_if(
      objects.begin(), objects.end(), [](const HousePlanObject& object) {
        return object.type_id == "roof_trim_gable_carport";
      });
  ASSERT_NE(main_trim, objects.end());
  EXPECT_EQ(main_trim->parameter_overrides.at("width"), "5640");
  EXPECT_EQ(main_trim->parameter_overrides.at("depth"), "10000");
  EXPECT_EQ(main_trim->parameter_overrides.at("height"), "1500");
  EXPECT_EQ(main_trim->parameter_overrides.at("overhang"), "500");
  EXPECT_EQ(main_trim->parameter_overrides.at("thickness"), "140");
  EXPECT_EQ(main_trim->parameter_overrides.at("carport_width"), "2600");
  EXPECT_EQ(main_trim->parameter_overrides.at("drop"), "60");
  EXPECT_EQ(main_trim->parameter_overrides.at("board"), "60");
  EXPECT_EQ(main_trim->parameter_overrides.at("protrusion"), "20");
  EXPECT_EQ(main_trim->parameter_overrides.at("soffit"), "30");
  const auto carport_floor = std::find_if(
      objects.begin(), objects.end(), [](const HousePlanObject& object) {
        return object.type_id == "porch";
      });
  ASSERT_NE(carport_floor, objects.end());
  EXPECT_DOUBLE_EQ(carport_floor->width, 2600.0);
  EXPECT_DOUBLE_EQ(carport_floor->depth, 7200.0);
  EXPECT_DOUBLE_EQ(carport_floor->x, -1300.0);
  EXPECT_DOUBLE_EQ(carport_floor->y, 5000.0);
  EXPECT_DOUBLE_EQ(carport_floor->height, 80.0);
  EXPECT_DOUBLE_EQ(carport_floor->sill, -500.0);
  const auto column_base = std::find_if(
      objects.begin(), objects.end(), [](const HousePlanObject& object) {
        return object.type_id == "column_base";
      });
  ASSERT_NE(column_base, objects.end());
  EXPECT_DOUBLE_EQ(column_base->width, 320.0);
  EXPECT_DOUBLE_EQ(column_base->depth, 320.0);
  EXPECT_DOUBLE_EQ(column_base->height, 450.0);
  EXPECT_DOUBLE_EQ(column_base->sill, -420.0);
  for (const HousePlanObject& object : objects) {
    EXPECT_TRUE(valid_house_plan_object(object)) << object.type_id;
    if (object.type_id == "column") {
      EXPECT_DOUBLE_EQ(object.width, 160.0);
      EXPECT_DOUBLE_EQ(object.depth, 160.0);
      EXPECT_DOUBLE_EQ(object.sill, 30.0);
      EXPECT_GT(object.height, 1500.0);
    }
    if (object.type_id == "downspout") {
      EXPECT_DOUBLE_EQ(object.sill, -500.0);
      EXPECT_GT(object.height, 2000.0);
    }
    if (object.type_id == "entry_door") {
      EXPECT_DOUBLE_EQ(object.offset, 4500.0);
      EXPECT_DOUBLE_EQ(object.width, 1000.0);
      EXPECT_DOUBLE_EQ(object.height, 2100.0);
      EXPECT_DOUBLE_EQ(object.sill, 0.0);
    }
  }
  ProjectData project;
  project.sketch = result.house.levels.front().plan;
  project.house = result.house;
  const auto encoded = encode_project(project);
  ASSERT_TRUE(encoded.has_value());
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  EXPECT_EQ(std::get<ProjectData>(decoded).house->levels.front().objects.size(),
            objects.size());
  EXPECT_EQ(std::get<ProjectData>(decoded).house->settings.view_preset,
            "photo_left");
  EXPECT_TRUE(std::get<ProjectData>(decoded).house->settings.plinth_enabled);
  EXPECT_EQ(std::get<ProjectData>(decoded).house->settings.plinth_color,
            "#b09f86");
}

TEST(HouseProjectIo, CompilesBrickHipHouseFromReference) {
  std::ifstream file(std::string(SKETCHCAD_SOURCE_DIR) +
                     "/examples/photo-house-brick-reference.house");
  ASSERT_TRUE(file);
  const std::string bytes((std::istreambuf_iterator<char>(file)),
                          std::istreambuf_iterator<char>());
  const auto result = compile_house_declaration(bytes);
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_EQ(result.house.levels.size(), 1u);
  EXPECT_EQ(result.house.settings.roof_type, "hip");
  EXPECT_TRUE(result.house.settings.roof_enabled);
  EXPECT_DOUBLE_EQ(result.house.settings.roof_height, 2000.0);
  EXPECT_DOUBLE_EQ(result.house.settings.roof_overhang, 700.0);
  EXPECT_EQ(result.house.settings.wall_finish, "brick");
  EXPECT_EQ(result.house.settings.wall_color, "#57362b");
  EXPECT_EQ(result.house.settings.roof_color, "#3f4144");
  EXPECT_EQ(result.house.settings.trim_color, "#f3efe6");
  EXPECT_EQ(result.house.settings.plinth_color, "#3f4042");
  EXPECT_EQ(result.house.settings.view_preset, "photo_front");
  EXPECT_TRUE(result.house.settings.gutter_enabled);
  const auto& objects = result.house.levels.front().objects;
  const auto count = [&objects](const char* type) {
    return std::count_if(objects.begin(), objects.end(),
                         [type](const HousePlanObject& object) {
                           return object.type_id == type;
                         });
  };
  EXPECT_EQ(count("white_window"), 4);
  EXPECT_EQ(count("white_window_trim"), 4);
  EXPECT_EQ(count("white_window_sill"), 4);
  EXPECT_EQ(count("window"), 0);
  EXPECT_EQ(count("glazing"), 4);
  EXPECT_EQ(count("window_curtain"), 0);
  EXPECT_EQ(count("entry_door"), 1);
  EXPECT_EQ(count("porch_deck"), 0);
  EXPECT_EQ(count("porch_step"), 0);
  EXPECT_EQ(count("porch"), 4);
  EXPECT_EQ(count("canopy"), 1);
  EXPECT_EQ(count("canopy_trim"), 4);
  EXPECT_EQ(count("brick_block"), 3);
  EXPECT_EQ(count("dark_chimney"), 1);
  EXPECT_EQ(count("chimney"), 0);
  EXPECT_EQ(count("chimney_cap"), 1);
  EXPECT_EQ(count("plinth"), 1);
  EXPECT_EQ(count("roof_gable_y"), 0);
  EXPECT_EQ(count("roof_gable_carport"), 0);
  EXPECT_EQ(count("roof"), 0);
  EXPECT_EQ(count("gutter_y"), 0);
  EXPECT_EQ(count("downspout"), 0);
  const auto large_window = std::find_if(
      objects.begin(), objects.end(), [](const HousePlanObject& object) {
        return object.type_id == "white_window" &&
               std::fabs(object.width - 1200.0) < 1e-6;
      });
  ASSERT_NE(large_window, objects.end());
  EXPECT_DOUBLE_EQ(large_window->offset, 900.0);
  EXPECT_DOUBLE_EQ(large_window->height, 1700.0);
  EXPECT_DOUBLE_EQ(large_window->sill, 1000.0);
  EXPECT_EQ(large_window->parameter_overrides.at("frame_width"), "90");
  EXPECT_EQ(large_window->parameter_overrides.at("columns"), "4");
  EXPECT_EQ(large_window->parameter_overrides.at("rows"), "3");
  const auto narrow_window = std::find_if(
      objects.begin(), objects.end(), [](const HousePlanObject& object) {
        return object.type_id == "white_window" &&
               std::fabs(object.width - 500.0) < 1e-6;
      });
  ASSERT_NE(narrow_window, objects.end());
  EXPECT_EQ(narrow_window->parameter_overrides.at("columns"), "2");
  EXPECT_EQ(narrow_window->parameter_overrides.at("rows"), "3");
  const auto door = std::find_if(
      objects.begin(), objects.end(), [](const HousePlanObject& object) {
        return object.type_id == "entry_door";
      });
  ASSERT_NE(door, objects.end());
  EXPECT_DOUBLE_EQ(door->offset, 3500.0);
  EXPECT_DOUBLE_EQ(door->width, 1000.0);
  EXPECT_DOUBLE_EQ(door->height, 2100.0);
  const auto landing = std::find_if(
      objects.begin(), objects.end(), [](const HousePlanObject& object) {
        return object.type_id == "porch" &&
               std::fabs(object.depth - 800.0) < 1e-6;
      });
  ASSERT_NE(landing, objects.end());
  EXPECT_DOUBLE_EQ(landing->x, 4000.0);
  EXPECT_DOUBLE_EQ(landing->y, -400.0);
  EXPECT_DOUBLE_EQ(landing->width, 1400.0);
  EXPECT_DOUBLE_EQ(landing->depth, 800.0);
  EXPECT_DOUBLE_EQ(landing->height, 150.0);
  EXPECT_DOUBLE_EQ(landing->sill, -150.0);
  const auto path = std::find_if(
      objects.begin(), objects.end(), [](const HousePlanObject& object) {
        return object.type_id == "porch" &&
               std::fabs(object.depth - 8000.0) < 1e-6;
      });
  ASSERT_NE(path, objects.end());
  EXPECT_DOUBLE_EQ(path->width, 1400.0);
  EXPECT_DOUBLE_EQ(path->depth, 8000.0);
  EXPECT_DOUBLE_EQ(path->height, 10.0);
  EXPECT_DOUBLE_EQ(path->sill, -460.0);
  EXPECT_DOUBLE_EQ(path->y, -5400.0);
  const auto canopy = std::find_if(
      objects.begin(), objects.end(), [](const HousePlanObject& object) {
        return object.type_id == "canopy";
      });
  ASSERT_NE(canopy, objects.end());
  EXPECT_DOUBLE_EQ(canopy->x, 4000.0);
  EXPECT_DOUBLE_EQ(canopy->y, -600.0);
  EXPECT_DOUBLE_EQ(canopy->width, 3600.0);
  EXPECT_DOUBLE_EQ(canopy->depth, 1200.0);
  EXPECT_DOUBLE_EQ(canopy->height, 180.0);
  EXPECT_DOUBLE_EQ(canopy->sill, 3040.0);
  const auto chimney = std::find_if(
      objects.begin(), objects.end(), [](const HousePlanObject& object) {
        return object.type_id == "dark_chimney";
      });
  ASSERT_NE(chimney, objects.end());
  EXPECT_DOUBLE_EQ(chimney->x, 3200.0);
  EXPECT_DOUBLE_EQ(chimney->y, 2750.0);
  EXPECT_DOUBLE_EQ(chimney->width, 550.0);
  EXPECT_DOUBLE_EQ(chimney->depth, 550.0);
  EXPECT_DOUBLE_EQ(chimney->height, 2300.0);
  EXPECT_DOUBLE_EQ(chimney->sill, 3500.0);
  for (const HousePlanObject& object : objects)
    EXPECT_TRUE(valid_house_plan_object(object)) << object.type_id;
  ProjectData project;
  project.sketch = result.house.levels.front().plan;
  project.house = result.house;
  const auto encoded = encode_project(project);
  ASSERT_TRUE(encoded.has_value());
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  EXPECT_EQ(std::get<ProjectData>(decoded).house->settings.roof_type, "hip");
  EXPECT_EQ(std::get<ProjectData>(decoded).house->settings.view_preset,
            "photo_front");
  EXPECT_TRUE(std::get<ProjectData>(decoded).house->settings.gutter_enabled);
}

TEST(HouseProjectIo, RoofOverhangAndCenterReachCombinedRoof) {
  const auto result = compile_house_declaration(R"(
house "roof-params"
units mm
footprint 9000 10000
walls height 3000 thickness 250 finish plaster
roof gable ridge y rise 840 overhang 900 center 250
gable front
carport left 3000 7000 5000 4
)");
  ASSERT_TRUE(result.ok) << result.error;
  const auto& objects = result.house.levels.front().objects;
  const auto roof = std::find_if(
      objects.begin(), objects.end(), [](const HousePlanObject& object) {
        return object.type_id == "roof_gable_carport";
      });
  ASSERT_NE(roof, objects.end());
  EXPECT_EQ(roof->parameter_overrides.at("overhang"), "900");
  EXPECT_EQ(roof->parameter_overrides.at("center"), "250");
}

TEST(HouseProjectIo, CompilesSimpleTwoStoryBaseline) {
  std::ifstream file(std::string(SKETCHCAD_SOURCE_DIR) +
                     "/examples/simple-two-story.house");
  ASSERT_TRUE(file);
  const std::string bytes((std::istreambuf_iterator<char>(file)),
                          std::istreambuf_iterator<char>());
  const auto result = compile_house_declaration(bytes);
  ASSERT_TRUE(result.ok) << result.error;
  const auto& objects = result.house.levels.front().objects;
  const auto count = [&objects](const char* type) {
    return std::count_if(objects.begin(), objects.end(),
                         [type](const HousePlanObject& object) {
                           return object.type_id == type;
                         });
  };
  EXPECT_EQ(count("roof_gable_x"), 1);
  EXPECT_EQ(count("gable_infill"), 2);
  EXPECT_EQ(count("window"), 0);
  EXPECT_EQ(count("door"), 0);
  EXPECT_EQ(count("carport_roof"), 0);
  for (const HousePlanObject& object : objects)
    EXPECT_TRUE(valid_house_plan_object(object)) << object.type_id;
}

TEST(HouseProjectIo, CompilesTwoStoryHouseFromReference) {
  std::ifstream file(std::string(SKETCHCAD_SOURCE_DIR) +
                     "/examples/photo-house-two-story.house");
  ASSERT_TRUE(file);
  const std::string bytes((std::istreambuf_iterator<char>(file)),
                          std::istreambuf_iterator<char>());
  const auto result = compile_house_declaration(bytes);
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_EQ(result.house.levels.size(), 1u);
  const auto& level = result.house.levels.front();
  const auto& objects = level.objects;
  const auto count = [&objects](const char* type) {
    return std::count_if(objects.begin(), objects.end(),
                         [type](const HousePlanObject& object) {
                           return object.type_id == type;
                         });
  };
  EXPECT_EQ(level.height, 3000.0);
  EXPECT_EQ(result.house.settings.wall_finish, "siding");
  EXPECT_EQ(result.house.settings.view_preset, "iso_left");
  EXPECT_EQ(count("roof_gable_y"), 2);
  EXPECT_EQ(count("roof_trim_gable_y"), 2);
  EXPECT_EQ(count("gable_panel"), 1);
  EXPECT_EQ(count("gable_infill"), 2);
  EXPECT_EQ(count("window"), 6);
  EXPECT_EQ(count("window_trim"), 6);
  EXPECT_EQ(count("window_sill"), 6);
  EXPECT_EQ(count("glazing"), 6);
  EXPECT_EQ(count("entry_door"), 1);
  EXPECT_EQ(count("porch_deck"), 1);
  EXPECT_EQ(count("porch_column"), 2);
  EXPECT_EQ(count("porch_step"), 2);
  EXPECT_EQ(count("porch_railing"), 2);
  EXPECT_EQ(count("paving"), 1);
  EXPECT_EQ(count("entry_door"), 1);
  EXPECT_EQ(count("plinth"), 1);
  EXPECT_EQ(count("roof_gable"), 0);
  EXPECT_EQ(count("roof_gable_carport"), 0);
  const auto main_roof = std::find_if(
      objects.begin(), objects.end(), [](const HousePlanObject& object) {
        if (object.type_id != "roof_gable_y") return false;
        const auto width = object.parameter_overrides.find("width");
        return width != object.parameter_overrides.end() &&
               width->second == "7000";
      });
  ASSERT_NE(main_roof, objects.end());
  EXPECT_EQ(main_roof->parameter_overrides.at("depth"), "9000");
  EXPECT_EQ(main_roof->parameter_overrides.at("height"), "4000");
  EXPECT_EQ(main_roof->parameter_overrides.at("overhang"), "500");
  for (const HousePlanObject& object : objects)
    EXPECT_TRUE(valid_house_plan_object(object)) << object.type_id;

  ProjectData project;
  project.sketch = level.plan;
  project.house = result.house;
  const auto encoded = encode_project(project);
  ASSERT_TRUE(encoded.has_value());
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  const auto& reloaded = std::get<ProjectData>(decoded);
  ASSERT_TRUE(reloaded.house.has_value());
  EXPECT_EQ(reloaded.house->settings.wall_finish, "siding");
  EXPECT_EQ(reloaded.house->levels.front().objects.size(), objects.size());
  EXPECT_EQ(reloaded.house->levels.front().height, 3000.0);
}

TEST(HouseProjectIo, GableWallIsInfillWhileGableFrontStaysPanel) {
  const auto result = compile_house_declaration(R"(
house "gable-commands"
units mm
footprint 9000 10000
walls height 3000 thickness 250 finish siding
roof gable ridge y rise 4000 overhang 500 thickness 180
gable wall front
gable wall back
gable front
)");
  ASSERT_TRUE(result.ok) << result.error;
  const auto& objects = result.house.levels.front().objects;
  const auto count = [&objects](const char* type) {
    return std::count_if(objects.begin(), objects.end(),
                         [type](const HousePlanObject& object) {
                           return object.type_id == type;
                         });
  };
  EXPECT_EQ(count("gable_infill"), 2);
  EXPECT_EQ(count("gable_panel"), 1);
  for (const HousePlanObject& object : objects)
    EXPECT_TRUE(valid_house_plan_object(object)) << object.type_id;
}

TEST(HouseProjectIo, CommittedTwoStoryHouseProjectHasAllParts) {
  std::ifstream file(std::string(SKETCHCAD_SOURCE_DIR) +
                     "/examples/photo-house-two-story.sketchcad",
                     std::ios::binary);
  ASSERT_TRUE(file);
  const std::string bytes((std::istreambuf_iterator<char>(file)),
                          std::istreambuf_iterator<char>());
  const auto decoded = decode_project(bytes);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  const auto& project = std::get<ProjectData>(decoded);
  ASSERT_TRUE(project.house.has_value());
  const auto& house = *project.house;
  EXPECT_EQ(house.settings.wall_finish, "siding");
  EXPECT_EQ(house.settings.view_preset, "iso_left");
  ASSERT_EQ(house.levels.size(), 1u);
  EXPECT_EQ(house.levels.front().height, 3000.0);
  EXPECT_EQ(house.levels.front().objects.size(), 41u);
}

TEST(HouseProjectIo, RoundTripsScriptObjectV58) {
  HouseProject house;
  HouseLevel ground;
  ground.name = "1";
  ground.plan = plan_with_line();
  ground.height = 3000.0;
  HousePlanObject object;
  object.type_id = "script_object";
  object.wall = -1;
  object.x = 3000.0;
  object.y = 4000.0;
  object.width = 1000.0;
  object.depth = 1000.0;
  object.height = 1000.0;
  object.sill = 0.0;
  object.script = "cube([1000,1000,1000]);";
  ground.objects.push_back(object);
  house.levels.push_back(ground);
  ProjectData project;
  project.sketch = ground.plan;
  project.house = house;
  const auto encoded = encode_project(project);
  ASSERT_TRUE(encoded.has_value());
  EXPECT_NE(encoded->find("\"version\":58"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  const auto& result = std::get<ProjectData>(decoded);
  ASSERT_TRUE(result.house.has_value());
  ASSERT_EQ(result.house->levels.front().objects.size(), 1u);
  EXPECT_EQ(result.house->levels.front().objects.front().script,
            "cube([1000,1000,1000]);");
}

TEST(HouseProjectIo, RoundTripsLevelsAndActivePlan) {
  HouseProject house;
  HouseLevel ground;
  ground.name = "1";
  ground.plan = plan_with_line();
  ground.height = 2800.0;
  sketchcad::HousePlanObject window;
  window.type_id = "window";
  window.wall = 0;
  window.offset = 1200.0;
  window.width = 1400.0;
  window.height = 1200.0;
  window.sill = 900.0;
  window.label = "Окно";
  ground.objects.push_back(window);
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
  ASSERT_EQ(result.house->levels[0].objects.size(), 1u);
  EXPECT_EQ(result.house->levels[0].objects[0].type_id, "window");
  EXPECT_EQ(result.house->levels[0].objects[0].wall, 0);
  EXPECT_DOUBLE_EQ(result.house->levels[0].objects[0].offset, 1200.0);
  EXPECT_DOUBLE_EQ(result.house->levels[0].objects[0].width, 1400.0);
  EXPECT_DOUBLE_EQ(result.house->levels[0].objects[0].height, 1200.0);
  EXPECT_DOUBLE_EQ(result.house->levels[0].objects[0].sill, 900.0);
  EXPECT_EQ(result.house->levels[0].objects[0].label, "Окно");
  // The decoded base sketch is the active level's plan.
  EXPECT_EQ(result.sketch.snapshot().entities.size(), 3u);
  const auto result_walls =
      sketchcad::build_house_walls(result.house->levels);
  ASSERT_TRUE(result_walls.ok()) << result_walls.error;
  EXPECT_EQ(result_walls.walls.size(), 2u);
}

TEST(HouseProjectIo, RoundTripsParameterOverridesAtVersionFiftySeven) {
  HouseProject house;
  HouseLevel level;
  level.plan = plan_with_line();
  HousePlanObject window;
  window.type_id = "window";
  window.wall = 0;
  window.offset = 1000.0;
  window.width = 1400.0;
  window.height = 1200.0;
  window.sill = 900.0;
  window.parameter_overrides = {{"columns", "3"}, {"max_spacing", "450"}};
  level.objects.push_back(window);
  house.levels.push_back(level);
  ProjectData project;
  project.sketch = level.plan;
  project.house = house;
  const auto encoded = encode_project(project);
  ASSERT_TRUE(encoded.has_value());
  EXPECT_NE(encoded->find("\"version\":57"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  const auto& result = std::get<ProjectData>(decoded);
  ASSERT_TRUE(result.house.has_value());
  ASSERT_EQ(result.house->levels[0].objects.size(), 1u);
  EXPECT_EQ(result.house->levels[0].objects[0].parameter_overrides,
            window.parameter_overrides);
}

TEST(HouseProjectIo, RoundTripsConceptSettings) {
  HouseProject house;
  HouseLevel level;
  level.plan = plan_with_line();
  house.levels.push_back(level);
  house.settings.roof_enabled = true;
  house.settings.roof_height = 2400.0;
  house.settings.roof_overhang = 450.0;
  house.settings.slab_enabled = true;
  house.settings.slab_thickness = 250.0;
  house.settings.facade_enabled = true;
  sketchcad::FacadeOpening opening;
  opening.x = 1000.0;
  opening.y = 900.0;
  opening.width = 1200.0;
  opening.height = 1200.0;
  house.settings.openings[0].push_back(opening);
  ProjectData project;
  project.sketch = level.plan;
  project.house = house;
  const auto encoded = sketchcad::encode_project(project);
  ASSERT_TRUE(encoded.has_value());
  const auto decoded = sketchcad::decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  const auto& result = std::get<ProjectData>(decoded);
  ASSERT_TRUE(result.house.has_value());
  const auto& settings = result.house->settings;
  EXPECT_TRUE(settings.roof_enabled);
  EXPECT_DOUBLE_EQ(settings.roof_height, 2400.0);
  EXPECT_DOUBLE_EQ(settings.roof_overhang, 450.0);
  EXPECT_TRUE(settings.slab_enabled);
  EXPECT_DOUBLE_EQ(settings.slab_thickness, 250.0);
  EXPECT_TRUE(settings.facade_enabled);
  ASSERT_EQ(settings.openings[0].size(), 1u);
  EXPECT_DOUBLE_EQ(settings.openings[0][0].width, 1200.0);
}

TEST(HouseProjectIo, ReadsLegacyVersion38WithoutConceptSettings) {
  Sketch plan;
  const auto a = plan.create_point(Position{0, 0});
  const auto b = plan.create_point(Position{4000, 0});
  ASSERT_TRUE(a && b);
  ASSERT_TRUE(plan.create_line(*a, *b));
  ProjectData plan_project;
  plan_project.sketch = plan;
  auto plan_json = sketchcad::encode_project(plan_project);
  ASSERT_TRUE(plan_json.has_value());
  std::string escaped;
  for (char c : *plan_json) {
    if (c == '\\' || c == '"') escaped.push_back('\\');
    if (c == '\n') {
      escaped += "\\n";
      continue;
    }
    escaped.push_back(c);
  }
  const std::string legacy =
      R"({"format":"SketchCAD","version":38,"revision":"0","house":{"active":0,"levels":[)"
      R"({"name":"1","elevation":0.0,"height":3000.0,"wall_thickness":200.0,"plan":")" +
      escaped + R"("}]}})";
  const auto decoded = sketchcad::decode_project(legacy);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  const auto& result = std::get<ProjectData>(decoded);
  ASSERT_TRUE(result.house.has_value());
  EXPECT_FALSE(result.house->settings.roof_enabled);
  EXPECT_DOUBLE_EQ(result.house->settings.roof_height, 2500.0);
  EXPECT_FALSE(result.house->settings.slab_enabled);
  EXPECT_FALSE(result.house->settings.facade_enabled);
  for (const auto& side : result.house->settings.openings)
    EXPECT_TRUE(side.empty());
}

TEST(HouseProjectIo, RoundTripsFacadeSettings) {
  HouseProject house;
  HouseLevel level;
  level.plan = plan_with_line();
  house.levels.push_back(level);
  house.facade.batten_type = "wood";
  house.facade.params.batten_width = 45.0;
  house.facade.params.batten_depth = 45.0;
  house.facade.params.panel_length = 1200.0;
  house.facade.params.row_offset = 200.0;
  house.facade.params.wall_width = 7000.0;
  house.facade.shape = "house";
  house.facade.house_width = 9000.0;
  house.facade.house_depth = 7000.0;
  house.facade.active_wall = 2;
  house.settings.chimney_enabled = true;
  house.settings.chimney_x = 7500.0;
  house.settings.chimney_y = 4600.0;
  house.settings.chimney_width = 600.0;
  house.settings.chimney_depth = 600.0;
  house.settings.chimney_height = 500.0;
  house.settings.terrace_enabled = true;
  house.settings.terrace_side = "front";
  house.settings.terrace_offset = 1000.0;
  house.settings.terrace_width = 5000.0;
  house.settings.terrace_depth = 3000.0;
  house.settings.terrace_height = 2800.0;
  house.settings.terrace_columns = 4;
  house.settings.terrace_railing = true;
  house.settings.terrace_steps = 2;
  house.settings.terrace_under_roof = true;
  house.settings.view_preset = "iso_left";
  house.settings.wall_color = "#c8b89a";
  house.settings.roof_color = "#4a3b33";
  house.settings.panel_color = "#e1d2b5";
  house.settings.trim_color = "#f0ede6";
  house.settings.wall_finish = "plaster";
  house.settings.assumptions = {"Скрытые стороны условны", "Глубина оценена"};
  house.settings.roof_type = "gable";
  house.settings.plinth_enabled = true;
  house.settings.plinth_height = 600.0;
  house.settings.plinth_thickness = 100.0;
  house.settings.plinth_color = "#5d564c";
  house.settings.gutter_enabled = true;
  house.settings.accent_side = "front";
  house.settings.accent_finish = "stone";
  house.settings.accent_color = "#7a6b5a";
  ProjectData project;
  project.sketch = level.plan;
  project.house = house;
  const auto encoded = sketchcad::encode_project(project);
  ASSERT_TRUE(encoded.has_value());
  const auto decoded = sketchcad::decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  const auto& result = std::get<ProjectData>(decoded);
  ASSERT_TRUE(result.house.has_value());
  EXPECT_EQ(result.house->facade.batten_type, "wood");
  EXPECT_DOUBLE_EQ(result.house->facade.params.batten_width, 45.0);
  EXPECT_DOUBLE_EQ(result.house->facade.params.batten_depth, 45.0);
  EXPECT_DOUBLE_EQ(result.house->facade.params.panel_length, 1200.0);
  EXPECT_DOUBLE_EQ(result.house->facade.params.row_offset, 200.0);
  EXPECT_DOUBLE_EQ(result.house->facade.params.wall_width, 7000.0);
  EXPECT_FALSE(result.house->facade.params.metal_profile);
  EXPECT_EQ(result.house->facade.shape, "house");
  EXPECT_DOUBLE_EQ(result.house->facade.house_width, 9000.0);
  EXPECT_DOUBLE_EQ(result.house->facade.house_depth, 7000.0);
  EXPECT_EQ(result.house->facade.active_wall, 2);
  EXPECT_TRUE(result.house->settings.chimney_enabled);
  EXPECT_DOUBLE_EQ(result.house->settings.chimney_x, 7500.0);
  EXPECT_DOUBLE_EQ(result.house->settings.chimney_height, 500.0);
  EXPECT_TRUE(result.house->settings.terrace_enabled);
  EXPECT_EQ(result.house->settings.terrace_side, "front");
  EXPECT_DOUBLE_EQ(result.house->settings.terrace_width, 5000.0);
  EXPECT_TRUE(result.house->settings.terrace_railing);
  EXPECT_EQ(result.house->settings.terrace_steps, 2);
  EXPECT_TRUE(result.house->settings.terrace_under_roof);
  EXPECT_EQ(result.house->settings.view_preset, "iso_left");
  EXPECT_EQ(result.house->settings.wall_color, "#c8b89a");
  EXPECT_EQ(result.house->settings.roof_color, "#4a3b33");
  EXPECT_EQ(result.house->settings.panel_color, "#e1d2b5");
  EXPECT_EQ(result.house->settings.trim_color, "#f0ede6");
  EXPECT_EQ(result.house->settings.wall_finish, "plaster");
  ASSERT_EQ(result.house->settings.assumptions.size(), 2u);
  EXPECT_EQ(result.house->settings.assumptions[0], "Скрытые стороны условны");
  EXPECT_EQ(result.house->settings.roof_type, "gable");
  EXPECT_TRUE(result.house->settings.plinth_enabled);
  EXPECT_DOUBLE_EQ(result.house->settings.plinth_height, 600.0);
  EXPECT_EQ(result.house->settings.plinth_color, "#5d564c");
  EXPECT_TRUE(result.house->settings.gutter_enabled);
  EXPECT_EQ(result.house->settings.accent_side, "front");
  EXPECT_EQ(result.house->settings.accent_finish, "stone");
  EXPECT_EQ(result.house->settings.accent_color, "#7a6b5a");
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

TEST(HouseProjectIo, DecodesApproximateS86ConceptSample) {
  const auto path = std::filesystem::path(__FILE__).parent_path().parent_path() /
                    "examples" / "s86-concept.sketchcad";
  std::ifstream input(path, std::ios::binary);
  ASSERT_TRUE(input.good()) << path;
  std::ostringstream buffer;
  buffer << input.rdbuf();
  const auto decoded = sketchcad::decode_project(buffer.str());
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  const auto& result = std::get<ProjectData>(decoded);
  ASSERT_TRUE(result.house.has_value());
  EXPECT_EQ(result.house->levels.size(), 1u);
  const auto walls =
      sketchcad::build_house_walls(result.house->levels);
  ASSERT_TRUE(walls.ok()) << walls.error;
  EXPECT_GT(walls.walls.size(), 15u);
  EXPECT_TRUE(result.house->settings.roof_enabled);
  EXPECT_TRUE(result.house->settings.slab_enabled);
  EXPECT_TRUE(result.house->settings.facade_enabled);
  EXPECT_EQ(result.house->settings.openings[0].size(), 4u);
  EXPECT_EQ(result.house->settings.openings[1].size(), 1u);
}

}  // namespace
