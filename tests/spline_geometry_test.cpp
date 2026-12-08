#include "sketchcad/model_builder.h"
#include "sketchcad/part_rebuild.h"
#include "sketchcad/sketch_profile.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace sketchcad {
namespace {

const PartSketch& first_sketch(const PartDefinition& definition) {
  return std::get<PartSketch>(definition.features.front().operation);
}

std::vector<std::array<double, 2>> keychain_outline() {
  // A closed organic silhouette: a broad head, a muzzle and an ear notch.
  return {{0, 12},   {4, 24},   {14, 30},  {26, 28},  {34, 20},
          {38, 10},  {33, 2},   {22, -2},  {12, 0},   {4, 2},
          {0, 12}};
}

TEST(SplineGeometry, ClosedSplineExtrudesOneSolidMatchingTheProfile) {
  ModelSession session;
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  ASSERT_TRUE(session.apply(AddSplineTool{"S1", keychain_outline(), true}).ok);
  ASSERT_TRUE(session.apply(ExtrudeTool{"S1", "B1", 4}).ok);

  const auto& sketch = first_sketch(session.definition()).sketch;
  const auto profile = analyze_profiles(sketch);
  ASSERT_TRUE(profile.ready_for_extrude());
  ASSERT_EQ(profile.faces.size(), 1u);
  const double area = profile.faces[0].area;
  EXPECT_GT(area, 300.0);
  EXPECT_LT(area, 1200.0);

  const auto built = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(built));
  const auto& body = std::get<PartBuild>(built).body;
  EXPECT_GT(body.volume, 0.0);
  EXPECT_NEAR(body.volume, area * 4.0, std::max(1e-6, area * 4.0 * 1e-8));
  EXPECT_NEAR(body.bounds[2], 0.0, 1e-6);
  EXPECT_NEAR(body.bounds[5], 4.0, 1e-6);
}

TEST(SplineGeometry, SplineCutThroughReducesTheVolume) {
  ModelSession session;
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  ASSERT_TRUE(session.apply(AddSplineTool{"S1", keychain_outline(), true}).ok);
  ASSERT_TRUE(session.apply(ExtrudeTool{"S1", "B1", 4}).ok);
  const auto before = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(before));
  const double volume_before = std::get<PartBuild>(before).body.volume;

  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S2", SketchSupportRef::body_face("B1", BodyFace::kTop)}).ok);
  // Body-face sketch coordinates are relative to the top-face origin.
  const std::vector<std::array<double, 2>> hole{
      {-6, -3}, {-2, -4}, {1, -1}, {-1, 3}, {-5, 2}};
  ASSERT_TRUE(session.apply(AddSplineTool{"S2", hole, true}).ok);
  ASSERT_TRUE(session.apply(CutThroughTool{"S2", "C1"}).ok);

  const auto after = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(after))
      << "feature " << std::get<PartFailure>(after).feature << " reason "
      << static_cast<int>(std::get<PartFailure>(after).reason);
  const auto& body = std::get<PartBuild>(after).body;
  EXPECT_GT(body.volume, 0.0);
  EXPECT_LT(body.volume, volume_before);
}

TEST(SplineGeometry, OpenSplineCannotBeExtruded) {
  ModelSession session;
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  ASSERT_TRUE(session.apply(
      AddSplineTool{"S1", {{0, 0}, {10, 4}, {20, 0}, {30, 6}}, false}).ok);
  EXPECT_FALSE(session.apply(ExtrudeTool{"S1", "B1", 4}).ok);
  EXPECT_EQ(session.definition().features.size(), 1u);
}

}  // namespace
}  // namespace sketchcad
