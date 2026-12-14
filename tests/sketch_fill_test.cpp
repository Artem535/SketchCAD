#include "sketchcad/sketch_fill.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <vector>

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

std::vector<Position> face_starts(const ProfileFace& face) {
  std::vector<Position> points;
  for (const auto& edge : face.outer.edges) points.push_back(edge.start);
  return points;
}

std::size_t top_vertex_count(const ProfileFace& face) {
  const auto points = face_starts(face);
  double top = -std::numeric_limits<double>::infinity();
  for (const auto& point : points) top = std::max(top, point.y);
  std::size_t count = 0;
  for (const auto& point : points)
    if (std::abs(point.y - top) < 1e-9) ++count;
  return count;
}

TEST(SketchFill, FillsARectangleWithHexagons) {
  const Sketch boundary = rectangle({-40, -30}, 80, 60);
  const HoneycombFillParams params{6, 2, 0.5, false};
  const auto filled = honeycomb_fill(boundary, {}, params);
  ASSERT_TRUE(filled);
  const auto profiles = analyze_profiles(*filled);
  ASSERT_TRUE(profiles.ready_for_extrude());
  EXPECT_EQ(profiles.faces.size(), std::size_t(67));
  const double hex_area = std::numbers::sqrt3 / 2.0 * 36.0;
  for (const auto& face : profiles.faces) {
    EXPECT_EQ(face.outer.edges.size(), std::size_t(6));
    EXPECT_TRUE(face.holes.empty());
    EXPECT_NEAR(std::abs(face.area), hex_area, 1e-6);
    EXPECT_EQ(top_vertex_count(face), std::size_t(1));
  }
}

TEST(SketchFill, FlatTopOrientatesTheHexagons) {
  const Sketch boundary = rectangle({-40, -30}, 80, 60);
  const auto pointy =
      honeycomb_fill(boundary, {}, HoneycombFillParams{6, 2, 0.5, false});
  const auto flat =
      honeycomb_fill(boundary, {}, HoneycombFillParams{6, 2, 0.5, true});
  ASSERT_TRUE(pointy);
  ASSERT_TRUE(flat);
  const auto pointy_profiles = analyze_profiles(*pointy);
  const auto flat_profiles = analyze_profiles(*flat);
  ASSERT_TRUE(pointy_profiles.ready_for_extrude());
  ASSERT_TRUE(flat_profiles.ready_for_extrude());
  ASSERT_FALSE(pointy_profiles.faces.empty());
  ASSERT_FALSE(flat_profiles.faces.empty());
  EXPECT_EQ(top_vertex_count(pointy_profiles.faces.front()), std::size_t(1));
  EXPECT_EQ(top_vertex_count(flat_profiles.faces.front()), std::size_t(2));
}

TEST(SketchFill, HoneycombKeepsCellsInsideACircle) {
  const Sketch boundary = circle({0, 0}, 30);
  const auto filled =
      honeycomb_fill(boundary, {}, HoneycombFillParams{6, 2, 0.5, false});
  ASSERT_TRUE(filled);
  const auto profiles = analyze_profiles(*filled);
  ASSERT_TRUE(profiles.ready_for_extrude());
  ASSERT_GT(profiles.faces.size(), 0u);
  for (const auto& face : profiles.faces) {
    ASSERT_EQ(face.outer.edges.size(), std::size_t(6));
    for (const auto& point : face_starts(face))
      EXPECT_LT(std::hypot(point.x, point.y), 30.0);
  }
}

TEST(SketchFill, HoneycombUsesSeedsToSelectOneClosedArea) {
  Sketch boundary = rectangle({-40, -30}, 80, 60);
  ASSERT_TRUE(boundary.create_rectangle({120, 0}, 40, 40));
  std::vector<EntityId> seeds;
  for (const auto& [id, entity] : boundary.entities()) {
    (void)entity;
    if (std::holds_alternative<SketchLine>(boundary.entity(id).value()))
      seeds.push_back(id);
  }
  seeds.resize(4);
  const auto filled = honeycomb_fill(boundary, seeds,
                                     HoneycombFillParams{6, 2, 0.5, false});
  ASSERT_TRUE(filled);
  const auto profiles = analyze_profiles(*filled);
  ASSERT_TRUE(profiles.ready_for_extrude());
  EXPECT_EQ(profiles.faces.size(), std::size_t(67));
}

TEST(SketchFill, RejectsInvalidHoneycombParamsAndTinyAreas) {
  const Sketch boundary = rectangle({-40, -30}, 80, 60);
  EXPECT_FALSE(honeycomb_fill(boundary, {}, HoneycombFillParams{0, 2, 1, false}));
  EXPECT_FALSE(honeycomb_fill(boundary, {}, HoneycombFillParams{6, 0, 1, false}));
  EXPECT_FALSE(honeycomb_fill(boundary, {}, HoneycombFillParams{6, 2, -1, false}));
  EXPECT_FALSE(honeycomb_fill(
      boundary, {}, HoneycombFillParams{std::numeric_limits<double>::quiet_NaN(),
                                        2, 1, false}));
  EXPECT_FALSE(honeycomb_fill(Sketch{}, {},
                              HoneycombFillParams{6, 2, 0.5, false}));
  EXPECT_FALSE(honeycomb_fill(rectangle({0, 0}, 10, 10), {},
                              HoneycombFillParams{6, 2, 5, false}));
  EXPECT_FALSE(honeycomb_fill(boundary, {},
                              HoneycombFillParams{0.1, 0.05, 0, false}));
}

}  // namespace
}  // namespace sketchcad
