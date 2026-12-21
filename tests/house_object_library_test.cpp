#include <gtest/gtest.h>

#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <variant>

#include "sketchcad/house_object_library.h"
#include "sketchcad/project_io.h"

namespace {

const sketchcad::HouseObjectType* find(const std::string& id) {
  return sketchcad::find_house_object_type(id);
}

const sketchcad::HouseObjectParameter* parameter(
    const sketchcad::HouseObjectType& type, const std::string& id) {
  for (const auto& value : type.parameters) {
    if (value.id == id) return &value;
  }
  return nullptr;
}

}  // namespace

TEST(HouseObjectLibrary, CatalogCoversHouseObjects) {
  const auto& library = sketchcad::house_object_library();
  EXPECT_FALSE(library.empty());
  std::set<std::string> ids;
  for (const auto& type : library) {
    EXPECT_TRUE(ids.insert(type.id).second) << type.id;
    EXPECT_TRUE(sketchcad::valid_house_object_type(type)) << type.id;
  }
  for (const char* id : {"window", "window_trim", "window_sill", "door",
                         "white_window", "white_window_trim", "white_window_sill",
                         "dark_chimney", "canopy", "canopy_trim", "brick_block",
                         "glazing", "window_curtain", "column", "roof", "roof_gable",
                         "carport_roof", "roof_gable_carport", "roof_gable_x", "script_object", "script_wall_object", "gable_infill", "gable_panel", "porch", "step",
                         "roof_gable_y", "roof_trim_gable_y", "roof_gable_carport",
                         "roof_trim_gable_carport", "roof_lean_to",
                         "roof_trim_lean_to", "entry_door",
                         "porch_deck", "porch_column", "column_base",
                         "porch_step", "porch_railing", "paving",
                         "railing", "plinth", "gutter", "gutter_y", "gutter_funnel",
                         "downspout", "downspout_elbow", "door_trim",
                         "chimney", "gable_band",
                         "chimney_cap", "facade_panels", "facade_plaster",
                         "facade_brick", "facade_stone", "facade_wood"}) {
    const auto* type = find(id);
    ASSERT_NE(type, nullptr) << id;
    EXPECT_TRUE(sketchcad::valid_house_object_type(*type)) << id;
  }
}

TEST(HouseObjectLibrary, WindowAndDoorAreOpeningObjectsOnAWall) {
  const auto* window = find("window");
  ASSERT_NE(window, nullptr);
  EXPECT_EQ(window->family, sketchcad::HouseObjectFamily::kOpening);
  EXPECT_EQ(window->placement, sketchcad::HouseObjectPlacement::kWall);
  EXPECT_TRUE(window->cuts_opening);
  EXPECT_EQ(window->symbol, "window");
  EXPECT_EQ(window->source, "house-objects/window.sketchcad");
  EXPECT_EQ(window->builder, "window");
  const auto* width = parameter(*window, "width");
  ASSERT_NE(width, nullptr);
  EXPECT_EQ(width->unit, "mm");
  EXPECT_GT(width->default_value, 0.0);

  const auto* door = find("door");
  ASSERT_NE(door, nullptr);
  EXPECT_EQ(door->family, sketchcad::HouseObjectFamily::kOpening);
  EXPECT_EQ(door->placement, sketchcad::HouseObjectPlacement::kWall);
  EXPECT_TRUE(door->cuts_opening);
}

TEST(HouseObjectLibrary, StructureObjectsExposeParametersForThePlan) {
  const auto* roof = find("roof");
  ASSERT_NE(roof, nullptr);
  EXPECT_EQ(roof->family, sketchcad::HouseObjectFamily::kRoof);
  EXPECT_EQ(roof->placement, sketchcad::HouseObjectPlacement::kRoof);
  EXPECT_FALSE(roof->cuts_opening);
  EXPECT_NE(parameter(*roof, "height"), nullptr);
  EXPECT_NE(parameter(*roof, "overhang"), nullptr);

  const auto* chimney = find("chimney");
  ASSERT_NE(chimney, nullptr);
  EXPECT_EQ(chimney->family, sketchcad::HouseObjectFamily::kChimney);
  EXPECT_NE(parameter(*chimney, "width"), nullptr);
  EXPECT_NE(parameter(*chimney, "depth"), nullptr);
  EXPECT_NE(parameter(*chimney, "height"), nullptr);

  const auto* downspout = find("downspout");
  ASSERT_NE(downspout, nullptr);
  EXPECT_EQ(downspout->family, sketchcad::HouseObjectFamily::kDrainage);
  EXPECT_EQ(downspout->placement, sketchcad::HouseObjectPlacement::kFacade);
}

TEST(HouseObjectLibrary, TwoStoryHouseObjects) {
  const auto* roof = find("roof_gable_y");
  ASSERT_NE(roof, nullptr);
  EXPECT_EQ(roof->family, sketchcad::HouseObjectFamily::kRoof);
  EXPECT_EQ(roof->placement, sketchcad::HouseObjectPlacement::kRoof);
  for (const char* id :
       {"width", "depth", "height", "overhang", "thickness"}) {
    EXPECT_NE(parameter(*roof, id), nullptr) << id;
  }

  const auto* door = find("entry_door");
  ASSERT_NE(door, nullptr);
  EXPECT_EQ(door->family, sketchcad::HouseObjectFamily::kOpening);
  EXPECT_EQ(door->placement, sketchcad::HouseObjectPlacement::kWall);
  EXPECT_TRUE(door->cuts_opening);
  EXPECT_NE(parameter(*door, "width"), nullptr);
  EXPECT_NE(parameter(*door, "height"), nullptr);
  EXPECT_NE(parameter(*door, "thickness"), nullptr);

  for (const char* id : {"porch_deck", "porch_step", "paving"}) {
    const auto* type = find(id);
    ASSERT_NE(type, nullptr) << id;
    EXPECT_EQ(type->placement, sketchcad::HouseObjectPlacement::kFloorPlan);
    EXPECT_NE(parameter(*type, "width"), nullptr) << id;
    EXPECT_NE(parameter(*type, "depth"), nullptr) << id;
    EXPECT_NE(parameter(*type, "height"), nullptr) << id;
  }

  const auto* column = find("porch_column");
  ASSERT_NE(column, nullptr);
  EXPECT_EQ(column->placement, sketchcad::HouseObjectPlacement::kFloorPlan);
  for (const char* id : {"width", "depth", "height"})
    EXPECT_NE(parameter(*column, id), nullptr) << id;

  const auto* railing = find("porch_railing");
  ASSERT_NE(railing, nullptr);
  EXPECT_EQ(railing->placement, sketchcad::HouseObjectPlacement::kFloorPlan);
  for (const char* id : {"length", "height", "post_width", "rail_height"})
    EXPECT_NE(parameter(*railing, id), nullptr) << id;
}

TEST(HouseObjectLibrary, WindowCurtainObject) {
  const auto* curtain = find("window_curtain");
  ASSERT_NE(curtain, nullptr);
  EXPECT_EQ(curtain->family, sketchcad::HouseObjectFamily::kFinish);
  EXPECT_EQ(curtain->placement, sketchcad::HouseObjectPlacement::kWall);
  EXPECT_FALSE(curtain->cuts_opening);
  for (const char* id : {"width", "height", "sill"}) {
    EXPECT_NE(parameter(*curtain, id), nullptr) << id;
  }
}

TEST(HouseObjectLibrary, WhiteWindowAndDarkChimneyObjects) {
  const auto* window = find("white_window");
  ASSERT_NE(window, nullptr);
  EXPECT_EQ(window->family, sketchcad::HouseObjectFamily::kOpening);
  EXPECT_TRUE(window->cuts_opening);
  EXPECT_EQ(window->source, "house-objects/window.sketchcad");
  const auto* trim = find("white_window_trim");
  ASSERT_NE(trim, nullptr);
  EXPECT_EQ(trim->family, sketchcad::HouseObjectFamily::kFinish);
  EXPECT_EQ(trim->source, "house-objects/window_trim.sketchcad");
  const auto* sill = find("white_window_sill");
  ASSERT_NE(sill, nullptr);
  EXPECT_EQ(sill->family, sketchcad::HouseObjectFamily::kFinish);
  EXPECT_EQ(sill->source, "house-objects/window_sill.sketchcad");
  const auto* chimney = find("dark_chimney");
  ASSERT_NE(chimney, nullptr);
  EXPECT_EQ(chimney->family, sketchcad::HouseObjectFamily::kChimney);
  EXPECT_EQ(chimney->placement, sketchcad::HouseObjectPlacement::kRoof);
  EXPECT_EQ(chimney->source, "house-objects/chimney.sketchcad");
  for (const char* id : {"width", "depth", "height"}) {
    EXPECT_NE(parameter(*chimney, id), nullptr) << id;
  }
}

TEST(HouseObjectLibrary, CanopyAndBrickBlockObjects) {
  const auto* canopy = find("canopy");
  ASSERT_NE(canopy, nullptr);
  EXPECT_EQ(canopy->family, sketchcad::HouseObjectFamily::kRoof);
  EXPECT_EQ(canopy->placement, sketchcad::HouseObjectPlacement::kFloorPlan);
  const auto* trim = find("canopy_trim");
  ASSERT_NE(trim, nullptr);
  EXPECT_EQ(trim->family, sketchcad::HouseObjectFamily::kFinish);
  const auto* block = find("brick_block");
  ASSERT_NE(block, nullptr);
  for (const char* id : {"width", "depth", "height"}) {
    EXPECT_NE(parameter(*canopy, id), nullptr) << id;
    EXPECT_NE(parameter(*trim, id), nullptr) << id;
    EXPECT_NE(parameter(*block, id), nullptr) << id;
  }
}

TEST(HouseObjectLibrary, RoofTrimObject) {
  const auto* trim = find("roof_trim_gable_y");
  ASSERT_NE(trim, nullptr);
  EXPECT_EQ(trim->family, sketchcad::HouseObjectFamily::kFinish);
  EXPECT_EQ(trim->placement, sketchcad::HouseObjectPlacement::kRoof);
  for (const char* id :
       {"width", "depth", "height", "overhang", "thickness", "drop", "board",
        "protrusion", "soffit"}) {
    EXPECT_NE(parameter(*trim, id), nullptr) << id;
  }
}

TEST(HouseObjectLibrary, RoofTrimGableCarportObject) {
  const auto* trim = find("roof_trim_gable_carport");
  ASSERT_NE(trim, nullptr);
  EXPECT_EQ(trim->family, sketchcad::HouseObjectFamily::kFinish);
  EXPECT_EQ(trim->placement, sketchcad::HouseObjectPlacement::kRoof);
  for (const char* id :
       {"width", "depth", "height", "overhang", "center", "thickness",
        "carport_width", "drop", "board", "protrusion", "soffit"}) {
    EXPECT_NE(parameter(*trim, id), nullptr) << id;
  }
}

TEST(HouseObjectLibrary, ColumnBaseAndGableBandObjects) {
  const auto* base = find("column_base");
  ASSERT_NE(base, nullptr);
  EXPECT_EQ(base->placement, sketchcad::HouseObjectPlacement::kFloorPlan);
  for (const char* id : {"width", "depth", "height"}) {
    EXPECT_NE(parameter(*base, id), nullptr) << id;
  }
  const auto* band = find("gable_band");
  ASSERT_NE(band, nullptr);
  EXPECT_EQ(band->placement, sketchcad::HouseObjectPlacement::kFloorPlan);
  for (const char* id : {"width", "depth", "height"}) {
    EXPECT_NE(parameter(*band, id), nullptr) << id;
  }
}

TEST(HouseObjectLibrary, RoofLeanToObject) {
  const auto* roof = find("roof_lean_to");
  ASSERT_NE(roof, nullptr);
  EXPECT_EQ(roof->family, sketchcad::HouseObjectFamily::kRoof);
  EXPECT_EQ(roof->placement, sketchcad::HouseObjectPlacement::kRoof);
  for (const char* id : {"width", "depth", "rise", "overhang", "thickness"})
    EXPECT_NE(parameter(*roof, id), nullptr) << id;
}

TEST(HouseObjectLibrary, RoofTrimLeanToObject) {
  const auto* trim = find("roof_trim_lean_to");
  ASSERT_NE(trim, nullptr);
  EXPECT_EQ(trim->family, sketchcad::HouseObjectFamily::kFinish);
  EXPECT_EQ(trim->placement, sketchcad::HouseObjectPlacement::kRoof);
  for (const char* id :
       {"width", "depth", "rise", "overhang", "thickness", "drop", "board",
        "protrusion", "soffit"}) {
    EXPECT_NE(parameter(*trim, id), nullptr) << id;
  }
}

TEST(HouseObjectLibrary, FinishesAreLibraryObjectsToo) {
  for (const char* id :
       {"facade_panels", "facade_plaster", "facade_brick", "facade_stone",
        "facade_wood"}) {
    const auto* type = find(id);
    ASSERT_NE(type, nullptr) << id;
    EXPECT_EQ(type->family, sketchcad::HouseObjectFamily::kFinish);
    EXPECT_EQ(type->placement, sketchcad::HouseObjectPlacement::kFacade);
  }
}

TEST(HouseObjectLibrary, EverySourceIsAValidSketchcadObjectFile) {
  for (const auto& type : sketchcad::house_object_library()) {
    ASSERT_FALSE(type.source.empty()) << type.id;
    ASSERT_EQ(type.source.size() > 10 &&
                  type.source.substr(type.source.size() - 10) == ".sketchcad",
              true) << type.source;
    const std::string path =
        std::string(SKETCHCAD_SOURCE_DIR) + "/examples/" + type.source;
    std::ifstream file(path, std::ios::binary);
    ASSERT_TRUE(file.good()) << path;
    std::ostringstream buffer;
    buffer << file.rdbuf();
    const auto decoded = sketchcad::decode_project(buffer.str());
    ASSERT_TRUE(std::holds_alternative<sketchcad::ProjectData>(decoded))
        << path;
    const auto& project = std::get<sketchcad::ProjectData>(decoded);
    EXPECT_TRUE(project.extrusion_height.has_value() || project.part.has_value())
        << path;
  }
}

TEST(HouseObjectLibrary, UnknownTypeIsNotFound) {
  EXPECT_EQ(find("no-such-house-object"), nullptr);
  EXPECT_EQ(sketchcad::find_house_object_type(""), nullptr);
}

TEST(HouseObjectLibrary, InvalidTypeIsRejected) {
  sketchcad::HouseObjectType type;
  type.id = "";
  type.title = "Window";
  type.symbol = "window";
  type.builder = "window";
  EXPECT_FALSE(sketchcad::valid_house_object_type(type));

  type.id = "window";
  type.builder.clear();
  EXPECT_FALSE(sketchcad::valid_house_object_type(type));

  type.id = "window";
  type.builder = "window";
  type.parameters.push_back(
      sketchcad::HouseObjectParameter{"width", "mm", -1.0, 0.0});
  EXPECT_FALSE(sketchcad::valid_house_object_type(type));
}
