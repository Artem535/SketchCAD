#include "sketchcad/sketch_offset.h"

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>
#include <string>
#include <variant>
#include <vector>

#include "sketchcad/sketch_profile.h"
#include "sketchcad/sketch_view.h"

namespace sketchcad {
namespace {

Sketch square(double size) {
  Sketch sketch;
  const std::vector<Position> corners{
      {0, 0}, {size, 0}, {size, size}, {0, size}};
  EXPECT_TRUE(sketch.create_polyline(corners, true).has_value());
  return sketch;
}

Sketch square_with_hole(double hole_size) {
  Sketch sketch = square(20);
  const double offset = (20 - hole_size) / 2;
  const std::vector<Position> hole{
      {offset, offset},
      {offset + hole_size, offset},
      {offset + hole_size, offset + hole_size},
      {offset, offset + hole_size}};
  EXPECT_TRUE(sketch.create_polyline(hole, true).has_value());
  return sketch;
}

const Sketch& expect_sketch(const SketchOffsetResult& result) {
  EXPECT_TRUE(std::holds_alternative<Sketch>(result))
      << std::get<std::string>(result);
  static const Sketch empty;
  return std::holds_alternative<Sketch>(result) ? std::get<Sketch>(result)
                                                : empty;
}

TEST(SketchOffset, SharpGrowsOuterAndShrinksHole) {
  const auto result = offset_sketch(square_with_hole(8), 1.0, OffsetJoin::kSharp);
  const auto& offset = expect_sketch(result);
  const auto profiles = analyze_profiles(offset);
  ASSERT_TRUE(profiles.ready_for_extrude());
  ASSERT_EQ(profiles.faces.size(), std::size_t(1));
  EXPECT_NEAR(profiles.faces[0].area, 448.0, 1e-4);
  ASSERT_EQ(profiles.faces[0].holes.size(), std::size_t(1));
  EXPECT_NEAR(std::abs(profiles.faces[0].holes[0].signed_area), 36.0, 1e-4);
  const auto box = bounds(offset);
  ASSERT_TRUE(box);
  EXPECT_NEAR(box->min.x, -1.0, 1e-5);
  EXPECT_NEAR(box->max.x, 21.0, 1e-5);
  EXPECT_NEAR(box->min.y, -1.0, 1e-5);
  EXPECT_NEAR(box->max.y, 21.0, 1e-5);
}

TEST(SketchOffset, SharpShrinksOuterAndGrowsHole) {
  const auto result =
      offset_sketch(square_with_hole(8), -1.0, OffsetJoin::kSharp);
  const auto& offset = expect_sketch(result);
  const auto profiles = analyze_profiles(offset);
  ASSERT_TRUE(profiles.ready_for_extrude());
  ASSERT_EQ(profiles.faces.size(), std::size_t(1));
  EXPECT_NEAR(profiles.faces[0].area, 224.0, 1e-4);
  ASSERT_EQ(profiles.faces[0].holes.size(), std::size_t(1));
  EXPECT_NEAR(std::abs(profiles.faces[0].holes[0].signed_area), 100.0, 1e-4);
  const auto box = bounds(offset);
  ASSERT_TRUE(box);
  EXPECT_NEAR(box->min.x, 1.0, 1e-5);
  EXPECT_NEAR(box->max.x, 19.0, 1e-5);
}

TEST(SketchOffset, RoundJoinDiffersFromSharp) {
  const auto sharp = offset_sketch(square(20), 1.0, OffsetJoin::kSharp);
  const auto round = offset_sketch(square(20), 1.0, OffsetJoin::kRound);
  const auto& sharp_sketch = expect_sketch(sharp);
  const auto& round_sketch = expect_sketch(round);
  const auto sharp_profiles = analyze_profiles(sharp_sketch);
  const auto round_profiles = analyze_profiles(round_sketch);
  ASSERT_TRUE(sharp_profiles.ready_for_extrude());
  ASSERT_TRUE(round_profiles.ready_for_extrude());
  EXPECT_NEAR(sharp_profiles.faces[0].area, 484.0, 1e-4);
  const double expected =
      400.0 + 80.0 + std::numbers::pi * 1.0 * 1.0;
  EXPECT_NEAR(round_profiles.faces[0].area, expected, 0.05);
  EXPECT_GT(round_sketch.entities().size(), sharp_sketch.entities().size());
}

TEST(SketchOffset, CircleKeepsOneExpandedProfile) {
  Sketch circle;
  const auto center = circle.create_point({0, 0});
  ASSERT_TRUE(center);
  ASSERT_TRUE(circle.create_circle(*center, 10));
  const auto result = offset_sketch(circle, 2.0, OffsetJoin::kRound);
  const auto& offset = expect_sketch(result);
  const auto profiles = analyze_profiles(offset);
  ASSERT_TRUE(profiles.ready_for_extrude());
  ASSERT_EQ(profiles.faces.size(), std::size_t(1));
  EXPECT_NEAR(profiles.faces.front().area, std::numbers::pi * 144.0, 1.0);
  const auto box = bounds(offset);
  ASSERT_TRUE(box);
  EXPECT_NEAR(box->min.x, -12.0, 0.05);
  EXPECT_NEAR(box->max.x, 12.0, 0.05);
  EXPECT_NEAR(box->min.y, -12.0, 0.05);
  EXPECT_NEAR(box->max.y, 12.0, 0.05);
}

TEST(SketchOffset, CollapsedHoleDisappears) {
  const auto result =
      offset_sketch(square_with_hole(2), 5.0, OffsetJoin::kSharp);
  const auto& offset = expect_sketch(result);
  const auto profiles = analyze_profiles(offset);
  ASSERT_TRUE(profiles.ready_for_extrude());
  ASSERT_EQ(profiles.faces.size(), std::size_t(1));
  EXPECT_TRUE(profiles.faces[0].holes.empty());
  EXPECT_NEAR(profiles.faces[0].area, 900.0, 1e-4);
}

TEST(SketchOffset, RejectsOpenZeroAndCollapsedOuter) {
  {
    Sketch open;
    const std::vector<Position> line{{0, 0}, {10, 0}};
    ASSERT_TRUE(open.create_polyline(line, false));
    const auto result = offset_sketch(open, 1.0);
    EXPECT_TRUE(std::holds_alternative<std::string>(result));
  }
  {
    const auto result = offset_sketch(square(20), 0.0);
    EXPECT_TRUE(std::holds_alternative<std::string>(result));
  }
  {
    const auto result = offset_sketch(square(20), -15.0);
    EXPECT_TRUE(std::holds_alternative<std::string>(result));
  }
  {
    const auto result = offset_sketch(Sketch{}, 1.0);
    EXPECT_TRUE(std::holds_alternative<std::string>(result));
  }
}

}  // namespace
}  // namespace sketchcad
