#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "sketchcad/house_declarative.h"
#include "sketchcad/house_object_library.h"

namespace sketchcad {
namespace {

const HousePlanObject* find_object(const HouseDeclarationResult& compiled,
                                   const std::string& type_id) {
  for (const HouseLevel& level : compiled.house.levels) {
    for (const HousePlanObject& object : level.objects) {
      if (object.type_id == type_id) return &object;
    }
  }
  return nullptr;
}

std::vector<const HousePlanObject*> find_objects(
    const HouseDeclarationResult& compiled, const std::string& type_id) {
  std::vector<const HousePlanObject*> result;
  for (const HouseLevel& level : compiled.house.levels) {
    for (const HousePlanObject& object : level.objects) {
      if (object.type_id == type_id) result.push_back(&object);
    }
  }
  return result;
}

const HousePlanObject* nearest_step(const HouseDeclarationResult& compiled) {
  const auto steps = find_objects(compiled, "porch_step");
  if (steps.empty()) return nullptr;
  return *std::max_element(
      steps.begin(), steps.end(),
      [](const HousePlanObject* a, const HousePlanObject* b) {
        return a->y < b->y;
      });
}

TEST(HouseSemanticAnchorsTest, MainGableRoofUsesOuterWallEnvelope) {
  const auto compiled = compile_house_declaration(R"(house "anchors"
units mm
footprint 6000 5000
walls height 2500 thickness 250 finish plaster
roof gable ridge y rise 1500 overhang 500 thickness 180
roof_trim
gable front
gable wall front
gable wall back
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;

  const HousePlanObject* roof = find_object(compiled, "roof_gable_y");
  ASSERT_NE(roof, nullptr);
  EXPECT_DOUBLE_EQ(roof->width, 7250.0);
  EXPECT_DOUBLE_EQ(roof->depth, 6250.0);
  EXPECT_DOUBLE_EQ(roof->x, 3000.0);
  EXPECT_DOUBLE_EQ(roof->y, 2500.0);
  EXPECT_EQ(roof->parameter_overrides.at("width"), "6250");
  EXPECT_EQ(roof->parameter_overrides.at("depth"), "5250");
  EXPECT_EQ(roof->parameter_overrides.at("overhang"), "500");
  EXPECT_EQ(roof->parameter_overrides.at("height"), "1500");
  EXPECT_EQ(roof->parameter_overrides.at("thickness"), "180");

  const HousePlanObject* trim = find_object(compiled, "roof_trim_gable_y");
  ASSERT_NE(trim, nullptr);
  EXPECT_DOUBLE_EQ(trim->width, 7290.0);
  EXPECT_DOUBLE_EQ(trim->depth, 6290.0);
  EXPECT_DOUBLE_EQ(trim->x, 3000.0);
  EXPECT_DOUBLE_EQ(trim->y, 2500.0);
  EXPECT_EQ(trim->parameter_overrides.at("width"), "6250");
  EXPECT_EQ(trim->parameter_overrides.at("depth"), "5250");

  const HousePlanObject* panel = find_object(compiled, "gable_panel");
  ASSERT_NE(panel, nullptr);
  EXPECT_DOUBLE_EQ(panel->width, 6250.0);
  EXPECT_EQ(panel->parameter_overrides.at("width"), "6250");
  const HousePlanObject* band = find_object(compiled, "gable_band");
  ASSERT_NE(band, nullptr);
  EXPECT_DOUBLE_EQ(band->width, 6250.0);

  const auto infills = find_objects(compiled, "gable_infill");
  ASSERT_EQ(infills.size(), 2u);
  for (const HousePlanObject* infill : infills) {
    EXPECT_DOUBLE_EQ(infill->width, 6250.0);
    EXPECT_DOUBLE_EQ(infill->offset, -125.0);
    EXPECT_TRUE(valid_house_plan_object(*infill));
  }
}

TEST(HouseSemanticAnchorsTest, PorchDeckMeetsFirstStep) {
  const auto compiled = compile_house_declaration(R"(house "kabitka"
units mm
footprint 6000 5000
walls height 2500 thickness 150 finish siding
plinth 350
roof gable ridge y rise 1500 overhang 500 center 0 thickness 150
gable wall front
gable wall back
roof_trim
door front offset 4550 width 900 height 2000 sill 400
porch front offset 4200 width 1600 depth 1200 top 400 thickness 150 column_height 2100 steps 2 roof gable roof_rise 500 roof_overhang 250 railing
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;

  const HousePlanObject* deck = find_object(compiled, "porch_deck");
  ASSERT_NE(deck, nullptr);
  EXPECT_DOUBLE_EQ(deck->width, 1600.0);
  EXPECT_DOUBLE_EQ(deck->depth, 1200.0);
  EXPECT_DOUBLE_EQ(deck->x, 5000.0);
  EXPECT_DOUBLE_EQ(deck->y, -675.0);
  EXPECT_DOUBLE_EQ(deck->height, 250.0);
  EXPECT_DOUBLE_EQ(deck->sill, 150.0);

  const HousePlanObject* step = nearest_step(compiled);
  ASSERT_NE(step, nullptr);
  EXPECT_DOUBLE_EQ(step->y, -1425.0);
  EXPECT_DOUBLE_EQ(step->sill, -350.0);
  EXPECT_DOUBLE_EQ(step->height, 500.0);
  EXPECT_NEAR(step->sill + step->height, deck->sill, 1e-9);
  EXPECT_NEAR(step->y + step->depth / 2.0, deck->y - deck->depth / 2.0,
              1e-9);
}

TEST(HouseSemanticAnchorsTest, StoopDeckMeetsFirstStep) {
  const auto compiled = compile_house_declaration(R"(house "stoop"
units mm
footprint 6000 5000
walls height 2500 thickness 200 finish plaster
stoop front offset 1000 width 2000 depth 1200 top 500 thickness 150 steps 2
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;

  const HousePlanObject* deck = find_object(compiled, "porch_deck");
  ASSERT_NE(deck, nullptr);
  EXPECT_DOUBLE_EQ(deck->y, -700.0);
  EXPECT_NEAR(deck->height, 500.0 / 3.0, 1e-9);
  EXPECT_NEAR(deck->sill, 500.0 * 2.0 / 3.0, 1e-9);

  const HousePlanObject* step = nearest_step(compiled);
  ASSERT_NE(step, nullptr);
  EXPECT_DOUBLE_EQ(step->y, -1450.0);
  EXPECT_NEAR(step->sill + step->height, deck->sill, 1e-9);
  EXPECT_NEAR(step->y + step->depth / 2.0, deck->y - deck->depth / 2.0,
              1e-9);
}

TEST(HouseSemanticAnchorsTest, RoofAndGableEndsShareRidge) {
  const auto compiled = compile_house_declaration(R"(house "ridge"
units mm
footprint 6000 5000
walls height 2500 thickness 150 finish plaster
roof gable ridge y rise 1500 overhang 500 thickness 150
gable front
gable wall front
gable wall back
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;

  const HousePlanObject* roof = find_object(compiled, "roof_gable_y");
  ASSERT_NE(roof, nullptr);
  EXPECT_DOUBLE_EQ(roof->sill + roof->height, 4000.0);
  EXPECT_DOUBLE_EQ(roof->x, 3000.0);

  const HousePlanObject* panel = find_object(compiled, "gable_panel");
  ASSERT_NE(panel, nullptr);
  EXPECT_DOUBLE_EQ(panel->sill, 2500.0);
  EXPECT_DOUBLE_EQ(panel->height, 1500.0);
  EXPECT_DOUBLE_EQ(panel->x, 3000.0);
  EXPECT_DOUBLE_EQ(panel->width, 6150.0);

  const auto infills = find_objects(compiled, "gable_infill");
  ASSERT_EQ(infills.size(), 2u);
  for (const HousePlanObject* infill : infills) {
    EXPECT_DOUBLE_EQ(infill->sill, 2500.0);
    EXPECT_DOUBLE_EQ(infill->height, 1500.0);
    EXPECT_DOUBLE_EQ(infill->width, 6150.0);
    EXPECT_DOUBLE_EQ(infill->offset, -75.0);
    EXPECT_TRUE(valid_house_plan_object(*infill));
  }
}

TEST(HouseSemanticAnchorsTest, CarportRoofUsesOuterWallEnvelope) {
  const auto compiled = compile_house_declaration(R"(house "carport"
units mm
footprint 5640 10000
walls height 3500 thickness 250 finish plaster
roof gable ridge y rise 1500 overhang 500 thickness 140
roof_trim
carport left 3600 10000 5000 4
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  const double drop = 1500.0 * 3600.0 / (5640.0 / 2.0 + 125.0);

  const HousePlanObject* roof = find_object(compiled, "roof_gable_carport");
  ASSERT_NE(roof, nullptr);
  EXPECT_DOUBLE_EQ(roof->x, 1270.0);
  EXPECT_DOUBLE_EQ(roof->y, 5000.0);
  EXPECT_DOUBLE_EQ(roof->width, 9990.0);
  EXPECT_DOUBLE_EQ(roof->depth, 11250.0);
  EXPECT_NEAR(roof->sill, 3500.0 - drop, 1e-9);
  EXPECT_NEAR(roof->height, drop + 1500.0 + 140.0, 1e-9);
  EXPECT_EQ(roof->parameter_overrides.at("width"), "5640");
  EXPECT_EQ(roof->parameter_overrides.at("depth"), "10250");
  EXPECT_EQ(roof->parameter_overrides.at("wall_thickness"), "250");
  EXPECT_EQ(roof->parameter_overrides.at("carport_width"), "3600");

  const HousePlanObject* trim = find_object(compiled, "roof_trim_gable_carport");
  ASSERT_NE(trim, nullptr);
  EXPECT_DOUBLE_EQ(trim->x, 1270.0);
  EXPECT_DOUBLE_EQ(trim->width, 10030.0);
  EXPECT_DOUBLE_EQ(trim->depth, 11290.0);
  EXPECT_EQ(trim->parameter_overrides.at("width"), "5640");
  EXPECT_EQ(trim->parameter_overrides.at("depth"), "10250");
  EXPECT_EQ(trim->parameter_overrides.at("wall_thickness"), "250");

  const HousePlanObject* platform = find_object(compiled, "porch");
  ASSERT_NE(platform, nullptr);
  EXPECT_DOUBLE_EQ(platform->x, -1925.0);
  EXPECT_DOUBLE_EQ(platform->width, 3600.0);
  const HousePlanObject* base = find_object(compiled, "column_base");
  ASSERT_NE(base, nullptr);
  EXPECT_DOUBLE_EQ(base->x, -3465.0);
}

TEST(HouseSemanticAnchorsTest, RoofSegmentUsesWallOuterEnvelope) {
  const std::string base = R"(house "segments"
units mm
footprint polygon 0 0 4000 0 4000 3000 7000 3000 7000 0 11000 0 11000 8000 0 8000
walls height 3000 thickness 250 finish plaster
)";
  {
    const auto compiled = compile_house_declaration(
        base + "roof_segment hip x 5500 y 4000 width 11000 depth 8000 "
               "rise 1500 overhang 450\n");
    ASSERT_TRUE(compiled.ok) << compiled.error;
    const HousePlanObject* roof = find_object(compiled, "roof");
    ASSERT_NE(roof, nullptr);
    EXPECT_DOUBLE_EQ(roof->x, 5500.0);
    EXPECT_DOUBLE_EQ(roof->y, 4000.0);
    EXPECT_DOUBLE_EQ(roof->width, 12150.0);
    EXPECT_DOUBLE_EQ(roof->depth, 9150.0);
    EXPECT_EQ(roof->parameter_overrides.at("width"), "12150");
    EXPECT_EQ(roof->parameter_overrides.at("depth"), "9150");
  }
  {
    const auto compiled = compile_house_declaration(
        base + "roof_segment gable ridge y x 5500 y 4000 width 11000 "
               "depth 8000 rise 1500 overhang 400 thickness 180\n");
    ASSERT_TRUE(compiled.ok) << compiled.error;
    const HousePlanObject* roof = find_object(compiled, "roof_gable_y");
    ASSERT_NE(roof, nullptr);
    EXPECT_DOUBLE_EQ(roof->width, 12050.0);
    EXPECT_DOUBLE_EQ(roof->depth, 9050.0);
    EXPECT_EQ(roof->parameter_overrides.at("width"), "11250");
    EXPECT_EQ(roof->parameter_overrides.at("depth"), "8250");
  }
  {
    const auto compiled = compile_house_declaration(
        base + "roof_segment lean-to x 5500 y 4000 width 11000 depth 8000 "
               "rise 1200 overhang 400 thickness 180\n");
    ASSERT_TRUE(compiled.ok) << compiled.error;
    const HousePlanObject* roof = find_object(compiled, "roof_lean_to");
    ASSERT_NE(roof, nullptr);
    EXPECT_DOUBLE_EQ(roof->width, 11250.0);
    EXPECT_DOUBLE_EQ(roof->depth, 9050.0);
    EXPECT_EQ(roof->parameter_overrides.at("width"), "11250");
    EXPECT_EQ(roof->parameter_overrides.at("depth"), "8250");
  }
}

TEST(HouseSemanticAnchorsTest, UpperFloorRoofUsesTopOuterEnvelope) {
  const auto compiled = compile_house_declaration(R"(house "upper"
units mm
storeys 2
footprint 9000 8000
floor 2 footprint 6000 5000
walls height 3000 thickness 250 finish plaster
gable front
gable wall front
roof gable ridge y rise 2000 overhang 600
roof_trim
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  const HousePlanObject* roof = find_object(compiled, "roof_gable_y");
  ASSERT_NE(roof, nullptr);
  EXPECT_DOUBLE_EQ(roof->x, 4500.0);
  EXPECT_DOUBLE_EQ(roof->y, 4000.0);
  EXPECT_DOUBLE_EQ(roof->width, 7450.0);
  EXPECT_DOUBLE_EQ(roof->depth, 6450.0);
  EXPECT_EQ(roof->parameter_overrides.at("width"), "6250");
  EXPECT_EQ(roof->parameter_overrides.at("depth"), "5250");
  const HousePlanObject* trim = find_object(compiled, "roof_trim_gable_y");
  ASSERT_NE(trim, nullptr);
  EXPECT_DOUBLE_EQ(trim->width, 7490.0);
  EXPECT_DOUBLE_EQ(trim->depth, 6490.0);
  const HousePlanObject* panel = find_object(compiled, "gable_panel");
  ASSERT_NE(panel, nullptr);
  EXPECT_DOUBLE_EQ(panel->width, 6250.0);
  EXPECT_DOUBLE_EQ(panel->y, 1325.0);
  const HousePlanObject* band = find_object(compiled, "gable_band");
  ASSERT_NE(band, nullptr);
  EXPECT_DOUBLE_EQ(band->width, 6250.0);
  EXPECT_DOUBLE_EQ(band->y, 1315.0);
  const HousePlanObject* infill = find_object(compiled, "gable_infill");
  ASSERT_NE(infill, nullptr);
  EXPECT_DOUBLE_EQ(infill->width, 6250.0);
  EXPECT_DOUBLE_EQ(infill->offset, -125.0);
}

TEST(HouseSemanticAnchorsTest, BalconyDeckMeetsOuterWallFace) {
  const auto compiled = compile_house_declaration(R"(house "balcony"
units mm
storeys 2
footprint 9000 8000
walls height 3000 thickness 250 finish plaster
balcony front offset 1000 width 3000 depth 1200 top 3000 thickness 150 railing columns 2
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  const HousePlanObject* deck = find_object(compiled, "porch_deck");
  ASSERT_NE(deck, nullptr);
  EXPECT_DOUBLE_EQ(deck->y, -725.0);
  const HousePlanObject* column = find_object(compiled, "porch_column");
  ASSERT_NE(column, nullptr);
  EXPECT_DOUBLE_EQ(column->y, -1115.0);
  const HousePlanObject* railing = find_object(compiled, "porch_railing");
  ASSERT_NE(railing, nullptr);
  EXPECT_DOUBLE_EQ(railing->y, -625.0);
}

}  // namespace
}  // namespace sketchcad
