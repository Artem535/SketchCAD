#include "sketchcad/sketch_fill.h"

#include <gtest/gtest.h>

#include "sketchcad/sketch_profile.h"

namespace sketchcad {
namespace {

Sketch rectangle(Position origin, double width, double height) {
  Sketch sketch;
  EXPECT_TRUE(sketch.create_rectangle(origin, width, height));
  return sketch;
}

Sketch circle(Position center, double radius) {
  Sketch sketch;
  const auto point = sketch.create_point(center);
  EXPECT_TRUE(point);
  if (point) {
    EXPECT_TRUE(sketch.create_circle(*point, radius));
  }
  return sketch;
}

TEST(SketchFill, FillsARectangleWithFullDiamondsOnly) {
  const Sketch boundary = rectangle({-40, -30}, 80, 60);
  const DiamondFillParams params{20, 20, 8, 8, 2};
  const auto filled = diamond_fill(boundary, {}, params);
  ASSERT_TRUE(filled);
  const auto profiles = analyze_profiles(*filled);
  ASSERT_TRUE(profiles.ready_for_extrude());
  EXPECT_EQ(profiles.faces.size(), std::size_t(9));
  // The boundary itself is not part of the hole sketch.
  for (const auto& face : profiles.faces) {
    EXPECT_EQ(face.outer.edges.size(), std::size_t(4));
    EXPECT_TRUE(face.holes.empty());
  }
}

TEST(SketchFill, FillsACircleAndKeepsDiamondsInside) {
  const Sketch boundary = circle({0, 0}, 30);
  const DiamondFillParams params{20, 20, 8, 8, 2};
  const auto filled = diamond_fill(boundary, {}, params);
  ASSERT_TRUE(filled);
  const auto profiles = analyze_profiles(*filled);
  ASSERT_TRUE(profiles.ready_for_extrude());
  EXPECT_EQ(profiles.faces.size(), std::size_t(5));
}

TEST(SketchFill, UsesSeedsToSelectOneClosedArea) {
  Sketch boundary = rectangle({-40, -30}, 80, 60);
  ASSERT_TRUE(boundary.create_rectangle({120, 0}, 40, 40));
  std::vector<EntityId> seeds;
  for (const auto& [id, entity] : boundary.entities()) {
    (void)entity;
    // Select the first rectangle by taking the lowest four line ids.
    if (std::holds_alternative<SketchLine>(boundary.entity(id).value()))
      seeds.push_back(id);
  }
  // Only the first contour's lines are passed as seeds.
  seeds.resize(4);
  const auto filled =
      diamond_fill(boundary, seeds, DiamondFillParams{20, 20, 8, 8, 2});
  ASSERT_TRUE(filled);
  const auto profiles = analyze_profiles(*filled);
  ASSERT_TRUE(profiles.ready_for_extrude());
  EXPECT_EQ(profiles.faces.size(), std::size_t(9));
}

TEST(SketchFill, RejectsInvalidParamsAndOverlappingDiamonds) {
  const Sketch boundary = rectangle({-40, -30}, 80, 60);
  EXPECT_FALSE(diamond_fill(boundary, {}, DiamondFillParams{0, 20, 8, 8, 2}));
  EXPECT_FALSE(diamond_fill(boundary, {}, DiamondFillParams{20, 20, 20, 8, 2}));
  EXPECT_FALSE(diamond_fill(Sketch{}, {}, DiamondFillParams{20, 20, 8, 8, 2}));
}

TEST(SketchFill, ReturnsNullWhenNoDiamondFits) {
  const Sketch boundary = rectangle({0, 0}, 10, 10);
  EXPECT_FALSE(diamond_fill(boundary, {}, DiamondFillParams{20, 20, 8, 8, 5}));
}

}  // namespace
}  // namespace sketchcad
