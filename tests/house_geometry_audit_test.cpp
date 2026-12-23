#include "sketchcad/house_geometry_audit.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>

#include "sketchcad/house_declarative.h"

namespace sketchcad {
namespace {

std::string kabitka() {
  return R"(house "kabitka"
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
)";
}

HousePlanObject* find_object(HouseProject& house, const std::string& type_id) {
  for (HouseLevel& level : house.levels) {
    for (HousePlanObject& object : level.objects) {
      if (object.type_id == type_id) return &object;
    }
  }
  return nullptr;
}

const HousePlanObject* find_object(const HouseProject& house,
                                   const std::string& type_id) {
  for (const HouseLevel& level : house.levels) {
    for (const HousePlanObject& object : level.objects) {
      if (object.type_id == type_id) return &object;
    }
  }
  return nullptr;
}

HousePlanObject* nearest_step(HouseProject& house) {
  HousePlanObject* result = nullptr;
  for (HouseLevel& level : house.levels) {
    for (HousePlanObject& object : level.objects) {
      if (object.type_id != "porch_step") continue;
      if (result == nullptr || object.y > result->y) result = &object;
    }
  }
  return result;
}

bool has_issue(const HouseGeometryAudit& audit, const std::string& code) {
  return std::any_of(audit.issues.begin(), audit.issues.end(),
                     [&code](const std::string& issue) {
                       return issue.find(code) != std::string::npos;
                     });
}

std::string issue_text(const HouseGeometryAudit& audit) {
  std::string text;
  for (const std::string& issue : audit.issues) text += issue + "\n";
  return text;
}

TEST(HouseGeometryAuditTest, ValidHouseHasNoIssues) {
  const auto compiled = compile_house_declaration(kabitka());
  ASSERT_TRUE(compiled.ok) << compiled.error;
  const HouseGeometryAudit audit = audit_house_geometry(compiled.house);
  EXPECT_TRUE(audit.compiled);
  EXPECT_TRUE(audit.ok()) << issue_text(audit);
}

TEST(HouseGeometryAuditTest, DetectsGableRidgeGap) {
  const auto compiled = compile_house_declaration(kabitka());
  ASSERT_TRUE(compiled.ok) << compiled.error;
  HouseProject house = compiled.house;
  HousePlanObject* gable = find_object(house, "gable_infill");
  ASSERT_NE(gable, nullptr);
  gable->height -= 100.0;
  const HouseGeometryAudit audit = audit_house_geometry(house);
  EXPECT_TRUE(has_issue(audit, "gable_ridge")) << issue_text(audit);
}

TEST(HouseGeometryAuditTest, DetectsTrimExtent) {
  const auto compiled = compile_house_declaration(kabitka());
  ASSERT_TRUE(compiled.ok) << compiled.error;
  HouseProject house = compiled.house;
  HousePlanObject* trim = find_object(house, "roof_trim_gable_y");
  ASSERT_NE(trim, nullptr);
  trim->width -= 200.0;
  const HouseGeometryAudit audit = audit_house_geometry(house);
  EXPECT_TRUE(has_issue(audit, "trim_extent")) << issue_text(audit);
}

TEST(HouseGeometryAuditTest, DetectsRoofNotCoveringWalls) {
  const auto compiled = compile_house_declaration(R"(house "small-roof"
units mm
footprint 9000 8000
walls height 3000 thickness 250 finish plaster
roof_segment hip x 4500 y 4000 width 1000 depth 1000 rise 1500 overhang 500
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  const HouseGeometryAudit audit = audit_house_geometry(compiled.house);
  EXPECT_TRUE(has_issue(audit, "roof_coverage")) << issue_text(audit);
}

TEST(HouseGeometryAuditTest, DetectsPorchStepGap) {
  const auto compiled = compile_house_declaration(kabitka());
  ASSERT_TRUE(compiled.ok) << compiled.error;
  HouseProject house = compiled.house;
  HousePlanObject* step = nearest_step(house);
  ASSERT_NE(step, nullptr);
  step->height -= 100.0;
  const HouseGeometryAudit audit = audit_house_geometry(house);
  EXPECT_TRUE(has_issue(audit, "step_deck_gap")) << issue_text(audit);
}

TEST(HouseGeometryAuditTest, DetectsDetachedStep) {
  const auto compiled = compile_house_declaration(kabitka());
  ASSERT_TRUE(compiled.ok) << compiled.error;
  HouseProject house = compiled.house;
  HousePlanObject* step = nearest_step(house);
  ASSERT_NE(step, nullptr);
  step->y -= 1000.0;
  const HouseGeometryAudit audit = audit_house_geometry(house);
  EXPECT_TRUE(has_issue(audit, "step_floating")) << issue_text(audit);
}

TEST(HouseGeometryAuditTest, DetectsFloatingDeck) {
  const auto compiled = compile_house_declaration(kabitka());
  ASSERT_TRUE(compiled.ok) << compiled.error;
  HouseProject house = compiled.house;
  HousePlanObject* deck = find_object(house, "porch_deck");
  ASSERT_NE(deck, nullptr);
  deck->y += 1000.0;
  const HouseGeometryAudit audit = audit_house_geometry(house);
  EXPECT_TRUE(has_issue(audit, "deck_wall_anchor")) << issue_text(audit);
}

TEST(HouseGeometryAuditTest, LShapedPlanWithRoofSegmentsAuditsClean) {
  const auto compiled = compile_house_declaration(R"(house "l"
units mm
footprint polygon 0 0 10000 0 10000 6000 4000 6000 4000 8000 0 8000
walls height 3000 thickness 250 finish plaster
roof_segment hip x 5000 y 3000 width 10000 depth 6000 rise 1500 overhang 500
roof_segment hip x 2000 y 7000 width 4000 depth 2000 rise 1000 overhang 500
porch front offset 4000 width 2000 depth 1200 top 400 thickness 150 column_height 2100 steps 2
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  const HouseGeometryAudit audit = audit_house_geometry(compiled.house);
  EXPECT_TRUE(audit.ok()) << issue_text(audit);
}

TEST(HouseGeometryAuditTest, LShapedPlanDetectsUncoveredWing) {
  const auto compiled = compile_house_declaration(R"(house "l-uncovered"
units mm
footprint polygon 0 0 10000 0 10000 6000 4000 6000 4000 8000 0 8000
walls height 3000 thickness 250 finish plaster
roof_segment hip x 5000 y 3000 width 10000 depth 6000 rise 1500 overhang 500
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  const HouseGeometryAudit audit = audit_house_geometry(compiled.house);
  EXPECT_TRUE(has_issue(audit, "roof_coverage")) << issue_text(audit);
}

TEST(HouseGeometryAuditTest, UShapedPlanWithBoundingRoofAuditsClean) {
  const auto compiled = compile_house_declaration(R"(house "u"
units mm
footprint polygon 0 0 4000 0 4000 3000 7000 3000 7000 0 11000 0 11000 8000 0 8000
walls height 3000 thickness 250 finish plaster
roof_segment hip x 5500 y 4000 width 11000 depth 8000 rise 1500 overhang 500
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  const HouseGeometryAudit audit = audit_house_geometry(compiled.house);
  EXPECT_TRUE(audit.ok()) << issue_text(audit);
}

TEST(HouseGeometryAuditTest, PolygonDeckDetectsFloatingDeck) {
  const auto compiled = compile_house_declaration(R"(house "l-deck"
units mm
footprint polygon 0 0 10000 0 10000 6000 4000 6000 4000 8000 0 8000
walls height 3000 thickness 250 finish plaster
roof_segment hip x 5000 y 3000 width 10000 depth 6000 rise 1500 overhang 500
roof_segment hip x 2000 y 7000 width 4000 depth 2000 rise 1000 overhang 500
porch front offset 4000 width 2000 depth 1200 top 400 thickness 150 column_height 2100 steps 2
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  HouseProject house = compiled.house;
  HousePlanObject* deck = find_object(house, "porch_deck");
  ASSERT_NE(deck, nullptr);
  deck->y += 1000.0;
  const HouseGeometryAudit audit = audit_house_geometry(house);
  EXPECT_TRUE(has_issue(audit, "deck_wall_anchor")) << issue_text(audit);
}

}  // namespace
}  // namespace sketchcad
