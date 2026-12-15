#include "sketchcad/extrusion.h"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <variant>

#include "sketchcad/sketch_edit.h"
#include "sketchcad/sketch_profile.h"

namespace sketchcad {
namespace {

TEST(Extrusion, RectangleProducesValidatedSolidAndBounds) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 50, 20));
  const auto result = extrude(sketch, 10);
  ASSERT_TRUE(std::holds_alternative<Extrusion>(result));
  const auto& solid = std::get<Extrusion>(result);
  EXPECT_FALSE(solid.shape.IsNull());
  EXPECT_NEAR(solid.volume, 10000, 1e-4);
  const std::array<double, 6> expected{0, 0, 0, 50, 20, 10};
  for (std::size_t i = 0; i < expected.size(); ++i) {
    EXPECT_NEAR(solid.bounds[i], expected[i], 1e-5);
  }
}

TEST(Extrusion, RetainsCircularHoleAndExactArcOutline) {
  Sketch sketch;
  const auto rect = sketch.create_rectangle({0, 0}, 50, 20);
  ASSERT_TRUE(rect);
  ASSERT_TRUE(fillet(sketch, rect->points[0], 3));
  ASSERT_TRUE(chamfer(sketch, rect->points[2], 2));
  const auto center = sketch.create_point({25, 10});
  ASSERT_TRUE(center);
  ASSERT_TRUE(sketch.create_circle(*center, 4));
  const auto result = extrude(sketch, 10);
  ASSERT_TRUE(std::holds_alternative<Extrusion>(result));
  constexpr double pi = std::numbers::pi;
  const double area = 1000 - 9 * (1 - pi / 4) - 2 - 16 * pi;
  EXPECT_NEAR(std::get<Extrusion>(result).volume, area * 10, 1e-4);
}

TEST(Extrusion, CircleProducesExactCylinder) {
  Sketch sketch;
  const auto center = sketch.create_point({2, 3});
  ASSERT_TRUE(center);
  ASSERT_TRUE(sketch.create_circle(*center, 5));
  const auto result = extrude(sketch, 7);
  ASSERT_TRUE(std::holds_alternative<Extrusion>(result));
  EXPECT_NEAR(std::get<Extrusion>(result).volume,
              175 * std::numbers::pi, 1e-5);
}

TEST(Extrusion, AcceptsArcEndpointsWithinProfileTolerance) {
  for (double offset : {2e-7, 1e-6, 9e-6}) {
    for (bool vertical : {false, true}) {
      Sketch sketch;
      const auto center = *sketch.create_point({0, 0});
      ASSERT_TRUE(sketch.create_arc(center, 10, 0, std::numbers::pi));
      const double dx = vertical ? 0 : offset;
      const double dy = vertical ? offset : 0;
      const auto a = *sketch.create_point({-10 + dx, dy});
      const auto b = *sketch.create_point({10 + dx, dy});
      ASSERT_TRUE(sketch.create_line(a, b));
      ASSERT_TRUE(analyze_profiles(sketch).ready_for_extrude());
      const auto result = extrude(sketch, 10);
      EXPECT_TRUE(std::holds_alternative<Extrusion>(result))
          << offset << ", " << vertical << ", error="
          << (std::holds_alternative<ExtrusionError>(result)
                  ? static_cast<int>(std::get<ExtrusionError>(result)) : -1);
    }
  }
}

TEST(Extrusion, RetainsClockwiseBoundaryAndArcSlotHole) {
  Sketch sketch;
  const std::array<Position, 4> outline{{{0, 0}, {0, 60}, {100, 60}, {100, 0}}};
  ASSERT_TRUE(sketch.create_polyline(outline, true));
  const auto bl = *sketch.create_point({55, 25});
  const auto br = *sketch.create_point({75, 25});
  const auto tr = *sketch.create_point({75, 35});
  const auto tl = *sketch.create_point({55, 35});
  ASSERT_TRUE(sketch.create_line(bl, br));
  ASSERT_TRUE(sketch.create_line(tr, tl));
  const auto left = *sketch.create_point({55, 30});
  const auto right = *sketch.create_point({75, 30});
  ASSERT_TRUE(sketch.create_arc(left, 5, std::numbers::pi / 2, std::numbers::pi));
  ASSERT_TRUE(sketch.create_arc(right, 5, -std::numbers::pi / 2, std::numbers::pi));
  const auto result = extrude(sketch, 3);
  ASSERT_TRUE(std::holds_alternative<Extrusion>(result));
  EXPECT_NEAR(std::get<Extrusion>(result).volume,
              (6000 - 200 - 25 * std::numbers::pi) * 3, 2e-4);
}

TEST(Extrusion, RejectsInvalidHeightWithoutChangingSource) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 50, 20));
  const Sketch original = sketch;
  for (const double height : {0., -1., 1e-5, 1e6 + 1,
                              std::numeric_limits<double>::infinity(),
                              std::numeric_limits<double>::quiet_NaN()}) {
    const auto result = extrude(sketch, height);
    ASSERT_TRUE(std::holds_alternative<ExtrusionError>(result));
    EXPECT_EQ(std::get<ExtrusionError>(result), ExtrusionError::kInvalidHeight);
    EXPECT_EQ(sketch, original);
  }
}

TEST(Extrusion, RejectsOpenProfileAndMultipleIslands) {
  Sketch sketch;
  const auto a = sketch.create_point({0, 0});
  const auto b = sketch.create_point({10, 0});
  ASSERT_TRUE(a && b);
  ASSERT_TRUE(sketch.create_line(*a, *b));
  auto result = extrude(sketch, 10);
  ASSERT_TRUE(std::holds_alternative<ExtrusionError>(result));
  EXPECT_EQ(std::get<ExtrusionError>(result), ExtrusionError::kInvalidProfile);

  Sketch islands;
  ASSERT_TRUE(islands.create_rectangle({0, 0}, 50, 20));
  ASSERT_TRUE(islands.create_rectangle({100, 0}, 20, 20));
  result = extrude(islands, 10);
  ASSERT_TRUE(std::holds_alternative<ExtrusionError>(result));
  EXPECT_EQ(std::get<ExtrusionError>(result), ExtrusionError::kMultipleProfiles);
}

TEST(Extrusion, RejectsUnsatisfiedDrivingConstraintsWithoutSolvingSource) {
  Sketch sketch;
  const auto rect = *sketch.create_rectangle({0, 0}, 50, 20);
  ASSERT_TRUE(sketch.add_dimension(ConstraintKind::kLength, rect.lines[0], 0, 60));
  const Sketch before = sketch;
  const auto result = extrude(sketch, 10);
  ASSERT_TRUE(std::holds_alternative<ExtrusionError>(result));
  EXPECT_EQ(std::get<ExtrusionError>(result), ExtrusionError::kUnsatisfiedConstraints);
  EXPECT_EQ(sketch, before);
}

TEST(ExtrudedPart, RecomputesHeightAndSourceAndRetainsLastGoodResult) {
  ExtrudedPart part;
  EXPECT_FALSE(part.result());
  Sketch source;
  ASSERT_TRUE(source.create_rectangle({0, 0}, 50, 20));
  ASSERT_FALSE(part.update(source, 10));
  ASSERT_TRUE(part.result());
  EXPECT_NEAR(part.result()->volume, 10000, 1e-4);
  ASSERT_FALSE(part.update(source, 15));
  EXPECT_NEAR(part.result()->volume, 15000, 1e-4);
  const auto saved_shape = part.result()->shape;
  const auto error = part.update(source, -1);
  ASSERT_TRUE(error);
  EXPECT_EQ(*error, ExtrusionError::kInvalidHeight);
  EXPECT_EQ(part.height(), 15);
  EXPECT_TRUE(part.result()->shape.IsSame(saved_shape));
  EXPECT_EQ(*part.source(), source);
  Sketch empty;
  ASSERT_TRUE(part.update(empty, 5));
  EXPECT_EQ(part.height(), 15);
  EXPECT_TRUE(part.result()->shape.IsSame(saved_shape));
  EXPECT_EQ(*part.source(), source);
  Sketch changed;
  ASSERT_TRUE(changed.create_rectangle({0, 0}, 40, 20));
  ASSERT_FALSE(part.update(changed, 5));
  EXPECT_EQ(part.height(), 5);
  EXPECT_NEAR(part.result()->volume, 4000, 1e-4);
  EXPECT_EQ(*part.source(), changed);
}


TEST(Extrusion, MultipleDisjointProfilesWhenExplicitlyAllowed) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 10, 10));
  ASSERT_TRUE(sketch.create_rectangle({20, 0}, 10, 10));
  EXPECT_EQ(std::get<ExtrusionError>(extrude(sketch, 10)),
            ExtrusionError::kMultipleProfiles);
  const auto result = extrude(sketch, 10, true);
  ASSERT_TRUE(std::holds_alternative<Extrusion>(result))
      << int(std::get<ExtrusionError>(result));
  const auto& body = std::get<Extrusion>(result);
  EXPECT_NEAR(body.volume, 2000.0, 1e-6);
  EXPECT_NEAR(body.bounds[3] - body.bounds[0], 30.0, 1e-6);
}


TEST(Extrusion, TaperedExtrusionBuildsFrustumAndRejectsHoles) {
  Sketch square;
  ASSERT_TRUE(square.create_rectangle({-10, -10}, 20, 20));
  const auto result = extrude_tapered(square, 10, 0.5);
  ASSERT_TRUE(std::holds_alternative<Extrusion>(result));
  const auto& frustum = std::get<Extrusion>(result);
  EXPECT_NEAR(frustum.volume, 10.0 / 3.0 * (400.0 + 100.0 + 200.0), 1e-4);
  EXPECT_NEAR(frustum.bounds[0], -10.0, 1e-6);
  EXPECT_NEAR(frustum.bounds[1], -10.0, 1e-6);
  EXPECT_NEAR(frustum.bounds[2], 0.0, 1e-5);
  EXPECT_NEAR(frustum.bounds[3], 10.0, 1e-6);
  EXPECT_NEAR(frustum.bounds[4], 10.0, 1e-6);
  EXPECT_NEAR(frustum.bounds[5], 10.0, 1e-4);

  Sketch holed;
  ASSERT_TRUE(holed.create_rectangle({-10, -10}, 20, 20));
  const auto center = holed.create_point({0, 0});
  ASSERT_TRUE(center);
  ASSERT_TRUE(holed.create_circle(*center, 4));
  EXPECT_EQ(std::get<ExtrusionError>(extrude_tapered(holed, 10, 0.5)),
            ExtrusionError::kInvalidProfile);
  EXPECT_EQ(std::get<ExtrusionError>(extrude_tapered(square, 10, 0.0)),
            ExtrusionError::kInvalidTaper);
  EXPECT_EQ(std::get<ExtrusionError>(extrude_tapered(square, 10, 101.0)),
            ExtrusionError::kInvalidTaper);
}

TEST(Extrusion, TaperedExtrusionCanBuildInward) {
  Sketch square;
  ASSERT_TRUE(square.create_rectangle({-10, -10}, 20, 20));
  const auto result = extrude_tapered(square, 10, 0.5, true);
  ASSERT_TRUE(std::holds_alternative<Extrusion>(result));
  const auto& frustum = std::get<Extrusion>(result);
  EXPECT_NEAR(frustum.volume, 10.0 / 3.0 * (400.0 + 100.0 + 200.0), 1e-4);
  EXPECT_NEAR(frustum.bounds[2], -10.0, 1e-4);
  EXPECT_NEAR(frustum.bounds[5], 0.0, 1e-5);
}
}  // namespace
}  // namespace sketchcad
