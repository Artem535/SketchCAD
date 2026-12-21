#include "sketchcad/gear_generator.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <variant>
#include <vector>

#include "sketchcad/sketch_profile.h"

namespace sketchcad {
namespace {

struct Bounds2 {
  double min_x;
  double min_y;
  double max_x;
  double max_y;
};

Bounds2 profile_bounds(const Sketch& sketch) {
  Bounds2 bounds{std::numeric_limits<double>::infinity(),
                 std::numeric_limits<double>::infinity(),
                 -std::numeric_limits<double>::infinity(),
                 -std::numeric_limits<double>::infinity()};
  for (const auto& [id, entity] : sketch.entities())
    if (const auto* point = std::get_if<SketchPoint>(&entity)) {
      bounds.min_x = std::min(bounds.min_x, point->position.x);
      bounds.min_y = std::min(bounds.min_y, point->position.y);
      bounds.max_x = std::max(bounds.max_x, point->position.x);
      bounds.max_y = std::max(bounds.max_y, point->position.y);
    }
  return bounds;
}

Position single_center(const Sketch& sketch) {
  for (const auto& [id, entity] : sketch.entities())
    if (const auto* point = std::get_if<SketchPoint>(&entity))
      return point->position;
  return {};
}

std::vector<double> circle_radii(const Sketch& sketch) {
  std::vector<double> radii;
  for (const auto& [id, entity] : sketch.entities())
    if (const auto* circle = std::get_if<SketchCircle>(&entity))
      radii.push_back(circle->radius);
  std::sort(radii.begin(), radii.end());
  return radii;
}

TEST(GearGenerator, CreatesInvoluteGearFeatureChainWithHubAndBore) {
  const auto part = make_gear_part(GearParameters{});
  ASSERT_TRUE(part);
  EXPECT_EQ(part->features.size(), 8u);
  EXPECT_TRUE(std::holds_alternative<PartSketch>(part->features[0].operation));
  EXPECT_TRUE(
      std::holds_alternative<PartExtrusion>(part->features[1].operation));
  EXPECT_TRUE(std::holds_alternative<PartSketch>(part->features[2].operation));
  EXPECT_TRUE(
      std::holds_alternative<PartBoundedCut>(part->features[3].operation));
  EXPECT_TRUE(std::holds_alternative<PartSketch>(part->features[4].operation));
  EXPECT_TRUE(
      std::holds_alternative<PartBoundedCut>(part->features[5].operation));
  EXPECT_TRUE(std::holds_alternative<PartSketch>(part->features[6].operation));
  EXPECT_TRUE(
      std::holds_alternative<PartThroughCut>(part->features[7].operation));
  for (const auto& feature : part->features)
    EXPECT_FALSE(std::holds_alternative<PartScriptBody>(feature.operation));
  const auto& profile = std::get<PartSketch>(part->features.front().operation);
  const auto analysis = analyze_profiles(profile.sketch);
  EXPECT_TRUE(analysis.ready_for_extrude());
  EXPECT_EQ(analysis.faces.size(), 1u);
  const auto bounds = profile_bounds(profile.sketch);
  EXPECT_NEAR(std::max(bounds.max_x, -bounds.min_x), 15.0, 0.05);
  EXPECT_NEAR(std::max(bounds.max_y, -bounds.min_y), 14.86, 0.2);
}

TEST(GearGenerator, VariantsWithoutHubOrBoreKeepTheSameAxis) {
  GearParameters parameters;
  parameters.hub_protrusion = 0;
  parameters.bore_diameter = 0;
  auto plain = make_gear_part(parameters);
  ASSERT_TRUE(plain);
  EXPECT_EQ(plain->features.size(), 2u);

  parameters.bore_diameter = 12.4;
  auto bored = make_gear_part(parameters);
  ASSERT_TRUE(bored);
  EXPECT_EQ(bored->features.size(), 4u);
  EXPECT_TRUE(
      std::holds_alternative<PartThroughCut>(bored->features.back().operation));

  parameters.bore_diameter = 0;
  parameters.hub_protrusion = 2;
  parameters.hub_diameter = 22;
  auto hub_only = make_gear_part(parameters);
  ASSERT_TRUE(hub_only);
  EXPECT_EQ(hub_only->features.size(), 6u);
  const auto& top_ring = std::get<PartSketch>(hub_only->features[2].operation);
  EXPECT_EQ(circle_radii(top_ring.sketch), (std::vector<double>{11.0, 17.0}));
}

TEST(GearGenerator, OffsetsHubAndBoreSketchesByTheGearAxis) {
  GearParameters parameters;
  parameters.teeth = 9;
  parameters.hub_diameter = 6.0;
  parameters.bore_diameter = 3.0;
  parameters.hub_protrusion = 2.0;
  const auto part = make_gear_part(parameters);
  ASSERT_TRUE(part);
  ASSERT_EQ(part->features.size(), 8u);
  const auto& profile = std::get<PartSketch>(part->features.front().operation);
  const auto bounds = profile_bounds(profile.sketch);
  const Position center{(bounds.min_x + bounds.max_x) / 2.0,
                        (bounds.min_y + bounds.max_y) / 2.0};
  EXPECT_GT(std::abs(center.x), 1e-3);
  const auto& top_ring = std::get<PartSketch>(part->features[2].operation);
  const auto& bottom_ring = std::get<PartSketch>(part->features[4].operation);
  const auto& bore = std::get<PartSketch>(part->features[6].operation);
  EXPECT_NEAR(single_center(top_ring.sketch).x, -center.x, 1e-9);
  EXPECT_NEAR(single_center(top_ring.sketch).y, -center.y, 1e-9);
  EXPECT_NEAR(single_center(bottom_ring.sketch).x, -center.x, 1e-9);
  EXPECT_NEAR(single_center(bottom_ring.sketch).y, center.y, 1e-9);
  EXPECT_NEAR(single_center(bore.sketch).x, -center.x, 1e-9);
  EXPECT_NEAR(single_center(bore.sketch).y, -center.y, 1e-9);
}

TEST(GearGenerator, RejectsOutOfRangeParameters) {
  GearParameters parameters;
  parameters.teeth = 7;
  EXPECT_EQ(validate_gear_parameters(parameters), GearError::kTeeth);
  parameters.teeth = 121;
  EXPECT_EQ(validate_gear_parameters(parameters), GearError::kTeeth);
  parameters.teeth = 18;
  parameters.module = 0;
  EXPECT_EQ(validate_gear_parameters(parameters), GearError::kModule);
  parameters.module = 1.5;
  parameters.face_width = 0;
  EXPECT_EQ(validate_gear_parameters(parameters), GearError::kFaceWidth);
  parameters.face_width = 14;
  parameters.bore_diameter = -1;
  EXPECT_EQ(validate_gear_parameters(parameters), GearError::kBore);
  parameters.bore_diameter = 30;
  EXPECT_EQ(validate_gear_parameters(parameters), GearError::kBore);
  parameters.bore_diameter = 12.4;
  parameters.hub_protrusion = -1;
  EXPECT_EQ(validate_gear_parameters(parameters), GearError::kHubProtrusion);
  parameters.hub_protrusion = 2;
  parameters.hub_diameter = 6;
  EXPECT_EQ(validate_gear_parameters(parameters), GearError::kHubDiameter);
  parameters.hub_diameter = 30;
  EXPECT_EQ(validate_gear_parameters(parameters), GearError::kHubDiameter);
  parameters.hub_diameter = std::numeric_limits<double>::quiet_NaN();
  EXPECT_EQ(validate_gear_parameters(parameters), GearError::kHubDiameter);
  EXPECT_FALSE(make_gear_part(parameters));

  parameters = GearParameters{};
  parameters.hub_protrusion = 0;
  parameters.hub_diameter = 300;
  EXPECT_EQ(validate_gear_parameters(parameters), GearError::kNone);
  EXPECT_TRUE(make_gear_part(parameters));
}

}  // namespace
}  // namespace sketchcad
