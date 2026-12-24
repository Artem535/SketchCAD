#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>

#include "sketchcad/house_component.h"
#include "sketchcad/house_declarative.h"
#include "sketchcad/house_levels.h"
#include "sketchcad/project_io.h"
#include "sketchcad/sketch.h"

namespace {

using sketchcad::compile_house_declaration;
using sketchcad::decode_project;
using sketchcad::encode_project;
using sketchcad::HouseComponentInstance;
using sketchcad::HouseLevel;
using sketchcad::HousePlanObject;
using sketchcad::HouseProject;
using sketchcad::Position;
using sketchcad::ProjectData;
using sketchcad::ProjectError;
using sketchcad::Sketch;
using sketchcad::valid_house_plan_object;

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
  EXPECT_EQ(result.house.settings.material_assignments.at("wall"),
            "plaster_beige");
  EXPECT_EQ(result.house.settings.material_assignments.at("roof"), "roof_gray");
  EXPECT_EQ(result.house.settings.material_assignments.at("window_frame"),
            "white_paint");
  EXPECT_EQ(result.house.settings.plinth_color, "#b09f86");
  ASSERT_TRUE(result.house.settings.photo_brief.has_value());
  EXPECT_EQ(result.house.settings.photo_brief->sky, "partly_cloudy");
  EXPECT_EQ(result.house.settings.photo_brief->light, "golden");
  EXPECT_EQ(result.house.settings.photo_brief->trees, 3);
  const auto& objects = result.house.levels.front().objects;
  const auto count = [&objects](const char* type) {
    return std::count_if(objects.begin(), objects.end(),
                         [type](const HousePlanObject& object) {
                           return object.type_id == type;
                         });
  };
  EXPECT_EQ(count("window"), 2);
  const auto first_window = std::find_if(
      objects.begin(), objects.end(),
      [](const HousePlanObject& object) { return object.type_id == "window"; });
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
  EXPECT_EQ(count("window_curtain"), 0);
  EXPECT_EQ(count("roof_gable_y"), 0);
  EXPECT_EQ(count("roof_trim_gable_y"), 0);
  EXPECT_EQ(count("roof_gable_carport"), 1);
  EXPECT_EQ(count("roof_trim_gable_carport"), 1);
  EXPECT_EQ(count("roof_lean_to"), 0);
  EXPECT_EQ(count("roof_trim_lean_to"), 0);
  EXPECT_EQ(count("roof_gable"), 0);
  EXPECT_EQ(count("gable_panel"), 1);
  EXPECT_EQ(count("gable_band"), 1);
  EXPECT_EQ(count("gable_infill"), 1);
  EXPECT_EQ(count("entry_door"), 1);
  EXPECT_DOUBLE_EQ(result.house.levels.front().height, 3500.0);
  EXPECT_EQ(count("plinth"), 1);
  const auto plinth = std::find_if(
      objects.begin(), objects.end(),
      [](const HousePlanObject& object) { return object.type_id == "plinth"; });
  ASSERT_NE(plinth, objects.end());
  EXPECT_DOUBLE_EQ(plinth->width, 5890.0);
  EXPECT_DOUBLE_EQ(plinth->depth, 10250.0);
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
  EXPECT_EQ(main_roof->parameter_overrides.at("depth"), "10250");
  EXPECT_EQ(main_roof->parameter_overrides.at("height"), "1500");
  EXPECT_EQ(main_roof->parameter_overrides.at("overhang"), "500");
  EXPECT_EQ(main_roof->parameter_overrides.at("thickness"), "140");
  EXPECT_EQ(main_roof->parameter_overrides.at("center"), "0");
  EXPECT_EQ(main_roof->parameter_overrides.at("carport_width"), "3600");
  EXPECT_EQ(main_roof->parameter_overrides.at("wall_thickness"), "250");
  const auto main_trim = std::find_if(
      objects.begin(), objects.end(), [](const HousePlanObject& object) {
        return object.type_id == "roof_trim_gable_carport";
      });
  ASSERT_NE(main_trim, objects.end());
  EXPECT_EQ(main_trim->parameter_overrides.at("width"), "5640");
  EXPECT_EQ(main_trim->parameter_overrides.at("depth"), "10250");
  EXPECT_EQ(main_trim->parameter_overrides.at("height"), "1500");
  EXPECT_EQ(main_trim->parameter_overrides.at("overhang"), "500");
  EXPECT_EQ(main_trim->parameter_overrides.at("thickness"), "140");
  EXPECT_EQ(main_trim->parameter_overrides.at("carport_width"), "3600");
  EXPECT_EQ(main_trim->parameter_overrides.at("drop"), "60");
  EXPECT_EQ(main_trim->parameter_overrides.at("board"), "60");
  EXPECT_EQ(main_trim->parameter_overrides.at("protrusion"), "20");
  EXPECT_EQ(main_trim->parameter_overrides.at("soffit"), "30");
  EXPECT_EQ(main_trim->parameter_overrides.at("wall_thickness"), "250");
  const auto carport_floor = std::find_if(
      objects.begin(), objects.end(), [](const HousePlanObject& object) {
        return object.type_id == "porch" && object.depth == 10000.0;
      });
  ASSERT_NE(carport_floor, objects.end());
  EXPECT_DOUBLE_EQ(carport_floor->width, 3600.0);
  EXPECT_DOUBLE_EQ(carport_floor->depth, 10000.0);
  EXPECT_DOUBLE_EQ(carport_floor->x, -1925.0);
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
               width->second == "7250";
      });
  ASSERT_NE(main_roof, objects.end());
  EXPECT_EQ(main_roof->parameter_overrides.at("depth"), "9250");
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

TEST(HouseProjectIo, RejectsUnknownMaterialSlot) {
  const auto result = compile_house_declaration(R"(
house "bad-material"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
material wall plaster_beige
material unknown_slot plaster_beige
)");
  EXPECT_FALSE(result.ok);
  EXPECT_NE(result.error.find("unknown material slot"), std::string::npos);
}

TEST(HouseProjectIo, RoundTripsMaterialAssignmentsV59) {
  const auto result = compile_house_declaration(R"(
house "materials-v59"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
material wall plaster_beige
material roof roof_gray
material window_frame white_paint
)");
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.ok) << result.error;
  ProjectData project;
  project.sketch = result.house.levels.front().plan;
  project.house = result.house;
  const auto encoded = encode_project(project);
  ASSERT_TRUE(encoded.has_value());
  EXPECT_NE(encoded->find("\"version\":59"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  const auto& reloaded = std::get<ProjectData>(decoded);
  ASSERT_TRUE(reloaded.house.has_value());
  EXPECT_EQ(reloaded.house->settings.material_assignments.at("roof"),
            "roof_gray");
  EXPECT_EQ(reloaded.house->settings.material_assignments.at("window_frame"),
            "white_paint");
  EXPECT_EQ(reloaded.house->settings.material_assignments.size(), 3u);
}

TEST(HouseProjectIo, CompilesPhotoBriefAndRoundTripsV60) {
  const auto result = compile_house_declaration(R"(
house "photo-brief"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
photo sky clear
photo light golden
photo grass olive
photo trees 4
photo fence off
photo garden off
photo environment garden
)");
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.house.settings.photo_brief.has_value());
  const sketchcad::HousePhotoBrief& brief = *result.house.settings.photo_brief;
  EXPECT_EQ(brief.sky, "clear");
  EXPECT_EQ(brief.light, "golden");
  EXPECT_EQ(brief.grass, "olive");
  EXPECT_EQ(brief.trees, 4);
  EXPECT_FALSE(brief.fence);
  EXPECT_FALSE(brief.garden);
  EXPECT_EQ(brief.environment, "garden");

  ProjectData project;
  project.sketch = result.house.levels.front().plan;
  project.house = result.house;
  const auto encoded = encode_project(project);
  ASSERT_TRUE(encoded.has_value());
  EXPECT_NE(encoded->find("\"version\":60"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  const auto& reloaded = std::get<ProjectData>(decoded);
  ASSERT_TRUE(reloaded.house.has_value());
  ASSERT_TRUE(reloaded.house->settings.photo_brief.has_value());
  EXPECT_EQ(reloaded.house->settings.photo_brief->trees, 4);
  EXPECT_EQ(reloaded.house->settings.photo_brief->sky, "clear");
}

TEST(HouseProjectIo, CompilesSceneObjectsAndRoundTripsV61) {
  const auto result = compile_house_declaration(R"(
house "scene-brief"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
photo sky clear
scene tree x 3000 y -5000 scale 1.2 rotation 30
scene path x 0 y -2500 width 3000 depth 1200 rotation 5
scene fence x 0 y 5000 width 10000 rotation 90
)");
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.house.settings.photo_brief.has_value());
  const auto& objects = result.house.settings.photo_brief->objects;
  ASSERT_EQ(objects.size(), 3u);

  ProjectData project;
  project.sketch = result.house.levels.front().plan;
  project.house = result.house;
  const auto encoded = encode_project(project);
  ASSERT_TRUE(encoded.has_value());
  EXPECT_NE(encoded->find("\"version\":61"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  const auto& reloaded = std::get<ProjectData>(decoded);
  ASSERT_TRUE(reloaded.house.has_value());
  ASSERT_TRUE(reloaded.house->settings.photo_brief.has_value());
  const auto& reloaded_objects = reloaded.house->settings.photo_brief->objects;
  ASSERT_EQ(reloaded_objects.size(), 3u);
  EXPECT_EQ(reloaded_objects[0].kind, "tree");
  EXPECT_DOUBLE_EQ(reloaded_objects[0].scale, 1.2);
  EXPECT_DOUBLE_EQ(reloaded_objects[1].depth, 1200.0);
  EXPECT_EQ(reloaded_objects[2].kind, "fence");
}
TEST(HouseProjectIo, RejectsInvalidPhotoBrief) {
  const auto result = compile_house_declaration(R"(
house "bad-photo"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
photo trees 9
)");
  EXPECT_FALSE(result.ok);
  EXPECT_NE(result.error.find("photo trees"), std::string::npos);
  EXPECT_FALSE(result.house.settings.photo_brief.has_value());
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
  const auto result_walls = sketchcad::build_house_walls(result.house->levels);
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
  const auto path =
      std::filesystem::path(__FILE__).parent_path().parent_path() / "examples" /
      "s86-concept.sketchcad";
  std::ifstream input(path, std::ios::binary);
  ASSERT_TRUE(input.good()) << path;
  std::ostringstream buffer;
  buffer << input.rdbuf();
  const auto decoded = sketchcad::decode_project(buffer.str());
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  const auto& result = std::get<ProjectData>(decoded);
  ASSERT_TRUE(result.house.has_value());
  EXPECT_EQ(result.house->levels.size(), 1u);
  const auto walls = sketchcad::build_house_walls(result.house->levels);
  ASSERT_TRUE(walls.ok()) << walls.error;
  EXPECT_GT(walls.walls.size(), 15u);
  EXPECT_TRUE(result.house->settings.roof_enabled);
  EXPECT_TRUE(result.house->settings.slab_enabled);
  EXPECT_TRUE(result.house->settings.facade_enabled);
  EXPECT_EQ(result.house->settings.openings[0].size(), 4u);
  EXPECT_EQ(result.house->settings.openings[1].size(), 1u);
}

}  // namespace

TEST(HouseProjectIo, RoundTripsComponentTreeV62) {
  const auto result = compile_house_declaration(R"(
house "component-project"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
)");
  ASSERT_TRUE(result.ok) << result.error;
  HouseProject house = result.house;
  HouseComponentInstance root;
  root.id = "root";
  root.component_id = "house.example";
  root.version = "1.0.0";
  root.parameters["width"] = "6000";
  root.materials["wall"] = "brick_red";
  root.translation = {100.0, 200.0, 300.0};
  root.rotation = {0.0, 0.0, 45.0};
  HouseComponentInstance child;
  child.id = "roof";
  child.use = "main_roof";
  child.component_id = "roof.gable";
  child.version = "1.2.0";
  child.parameters["rise"] = "1500";
  child.materials["roof"] = "roof_brown";
  root.children.push_back(child);
  house.component_root = root;
  house.project_parameters = {{"base_width", 6000.0}};

  ProjectData project;
  project.sketch = house.levels.front().plan;
  project.house = house;
  const auto encoded = encode_project(project);
  ASSERT_TRUE(encoded.has_value());
  EXPECT_NE(encoded->find("\"version\":62"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  const auto& reloaded = std::get<ProjectData>(decoded);
  ASSERT_TRUE(reloaded.house.has_value());
  ASSERT_TRUE(reloaded.house->component_root.has_value());
  EXPECT_EQ(*reloaded.house->component_root, root);
  EXPECT_DOUBLE_EQ(reloaded.house->project_parameters.at("base_width"), 6000.0);
}

TEST(HouseProjectIo, RoundTripsProjectScope) {
  const auto result = compile_house_declaration(R"(
house "component-scope"
units mm
footprint 5000 6000
walls height 3000 thickness 250 finish plaster
)");
  ASSERT_TRUE(result.ok) << result.error;
  HouseProject house = result.house;
  house.project_parameters = {{"base_width", 5000.0}, {"wall", 3000.0}};
  ProjectData project;
  project.sketch = house.levels.front().plan;
  project.house = house;
  const auto encoded = encode_project(project);
  ASSERT_TRUE(encoded.has_value());
  EXPECT_NE(encoded->find("\"version\":62"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  const auto& reloaded = std::get<ProjectData>(decoded);
  ASSERT_TRUE(reloaded.house.has_value());
  EXPECT_FALSE(reloaded.house->component_root.has_value());
  EXPECT_DOUBLE_EQ(reloaded.house->project_parameters.at("base_width"), 5000.0);
  EXPECT_DOUBLE_EQ(reloaded.house->project_parameters.at("wall"), 3000.0);
}

TEST(HouseProjectIo, RejectsInvalidComponentTree) {
  auto make_project = [] {
    const auto result = compile_house_declaration(R"(
house "invalid-component"
units mm
footprint 5000 6000
walls height 3000 thickness 250 finish plaster
)");
    ProjectData project;
    project.sketch = result.house.levels.front().plan;
    project.house = result.house;
    return project;
  };

  ProjectData duplicate_id = make_project();
  HouseComponentInstance root;
  root.id = "root";
  root.component_id = "house.example";
  root.version = "1.0.0";
  HouseComponentInstance first;
  first.id = "same";
  first.use = "a";
  first.component_id = "roof.a";
  first.version = "1.0.0";
  HouseComponentInstance second = first;
  second.use = "b";
  second.component_id = "roof.b";
  root.children = {first, second};
  duplicate_id.house->component_root = root;
  EXPECT_FALSE(encode_project(duplicate_id).has_value());

  ProjectData non_finite = make_project();
  HouseComponentInstance bad = root;
  bad.children.clear();
  bad.translation = {0.0, std::numeric_limits<double>::quiet_NaN(), 0.0};
  non_finite.house->component_root = bad;
  EXPECT_FALSE(encode_project(non_finite).has_value());

  ProjectData bad_scope = make_project();
  bad_scope.house->project_parameters["bad name"] = 1.0;
  EXPECT_FALSE(encode_project(bad_scope).has_value());
}

TEST(HouseProjectIo, KeepsLegacyVersionWithoutComponents) {
  const auto result = compile_house_declaration(R"(
house "legacy-component"
units mm
footprint 5000 6000
walls height 3000 thickness 250 finish plaster
)");
  ASSERT_TRUE(result.ok) << result.error;
  ProjectData project;
  project.sketch = result.house.levels.front().plan;
  project.house = result.house;
  const auto encoded = encode_project(project);
  ASSERT_TRUE(encoded.has_value());
  EXPECT_EQ(encoded->find("\"version\":62"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  const auto& reloaded = std::get<ProjectData>(decoded);
  ASSERT_TRUE(reloaded.house.has_value());
  EXPECT_FALSE(reloaded.house->component_root.has_value());
  EXPECT_TRUE(reloaded.house->project_parameters.empty());
}

TEST(HouseProjectIo, RoundTripsComponentContainer) {
  const auto result = compile_house_declaration(R"(
house "component-container"
units mm
footprint 5000 6000
walls height 3000 thickness 250 finish plaster
component roof.gable_y 1.0.0 as main_roof at 0 0 3000 set width 5000
)");
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.house.component_root.has_value());
  ProjectData project;
  project.sketch = result.house.levels.front().plan;
  project.house = result.house;
  const auto encoded = encode_project(project);
  ASSERT_TRUE(encoded.has_value());
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  const auto& reloaded = std::get<ProjectData>(decoded);
  ASSERT_TRUE(reloaded.house.has_value());
  ASSERT_TRUE(reloaded.house->component_root.has_value());
  const auto& root = *reloaded.house->component_root;
  EXPECT_EQ(root.id, "house");
  EXPECT_TRUE(root.component_id.empty());
  ASSERT_EQ(root.children.size(), 1u);
  EXPECT_EQ(root.children.front().id, "main_roof");
  EXPECT_EQ(root.children.front().parameters.at("width"), "5000");
}

TEST(HouseProjectIo, RoundTripsAnchoredComponentTreeV63) {
  const auto result = compile_house_declaration(R"(
house "component-anchor"
units mm
footprint 5000 6000
walls height 3000 thickness 250 finish plaster
component roof.gable_trimmed 1.0.0 as main_roof
component roof.trim_gable_y 1.0.0 as main_trim in main_roof use trim anchor trim
)");
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.house.component_root.has_value());
  ProjectData project;
  project.sketch = result.house.levels.front().plan;
  project.house = result.house;
  const auto encoded = encode_project(project);
  ASSERT_TRUE(encoded.has_value());
  EXPECT_NE(encoded->find("\"version\":63"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  const auto& reloaded = std::get<ProjectData>(decoded);
  ASSERT_TRUE(reloaded.house.has_value());
  ASSERT_TRUE(reloaded.house->component_root.has_value());
  ASSERT_EQ(reloaded.house->component_root->children.size(), 1u);
  ASSERT_EQ(reloaded.house->component_root->children.front().children.size(),
            1u);
  EXPECT_EQ(
      reloaded.house->component_root->children.front().children.front().anchor,
      "trim");
}


TEST(HouseProjectIo, RoundTripsRootAnchorsV64) {
  const auto result = compile_house_declaration(R"(
house "root-anchors"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
component roof.gable_y 1.0.0 as main_roof anchor roof_support
)");
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.house.component_root.has_value());
  ASSERT_EQ(result.house.component_root->anchors.size(), 12u);
  ProjectData project;
  project.sketch = result.house.levels.front().plan;
  project.house = result.house;
  const auto encoded = encode_project(project);
  ASSERT_TRUE(encoded.has_value());
  EXPECT_NE(encoded->find("\"version\":64"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  const auto& reloaded = std::get<ProjectData>(decoded);
  ASSERT_TRUE(reloaded.house.has_value());
  ASSERT_TRUE(reloaded.house->component_root.has_value());
  EXPECT_EQ(reloaded.house->component_root->anchors.size(), 12u);
  EXPECT_EQ(reloaded.house->component_root->children.front().anchor,
            "roof_support");
}


TEST(HouseProjectIo, RoundTripsComponentOnlyHouse) {
  const auto result = compile_house_declaration(R"(
house "component-only-project"
units mm
component house.shell 1.0.0 as shell set width 6000 set depth 8000 set height 3000 set wall_thickness 250
component roof.gable_y 1.0.0 as roof at 0 0 3000 set width 6000 set depth 8000 set height 1400
)");
  ASSERT_TRUE(result.ok) << result.error;
  EXPECT_TRUE(result.house.levels.empty());
  ASSERT_TRUE(result.house.component_root.has_value());
  ProjectData project;
  project.house = result.house;
  const auto encoded = encode_project(project);
  ASSERT_TRUE(encoded.has_value());
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  const auto& reloaded = std::get<ProjectData>(decoded);
  ASSERT_TRUE(reloaded.house.has_value());
  EXPECT_TRUE(reloaded.house->levels.empty());
  ASSERT_TRUE(reloaded.house->component_root.has_value());
  EXPECT_EQ(reloaded.house->component_root->children.size(), 2u);
}
