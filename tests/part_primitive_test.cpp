#include "sketchcad/ai_provider.h"
#include "sketchcad/model_builder.h"
#include "sketchcad/part_rebuild.h"
#include "sketchcad/project_io.h"

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>

namespace sketchcad {
namespace {

ModelSession make_plate(double width, double depth, double height) {
  ModelSession session;
  EXPECT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  EXPECT_TRUE(session.apply(AddRectangleTool{
      "S1", -width / 2, -depth / 2, width, depth}).ok);
  EXPECT_TRUE(session.apply(ExtrudeTool{"S1", "B1", height}).ok);
  return session;
}

TEST(PartPrimitive, BoxAndEllipsoidFuseIntoOneSolid) {
  auto session = make_plate(40, 40, 10);
  ASSERT_TRUE(session.apply(AddBoxTool{{0, 0, 11}, {5, 5, 2}}).ok);
  ASSERT_TRUE(
      session.apply(AddEllipsoidTool{{0, 0, 12}, {10, 6, 4}}).ok);
  const auto built = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(built))
      << "feature " << std::get<PartFailure>(built).feature << " reason "
      << static_cast<int>(std::get<PartFailure>(built).reason);
  const auto& body = std::get<PartBuild>(built).body;
  EXPECT_GT(body.volume, 40.0 * 40.0 * 10.0);
  EXPECT_LT(body.volume, 40.0 * 40.0 * 10.0 + 1000.0 + 1005.0);
}

TEST(PartPrimitive, BoxCutRemovesMaterial) {
  auto session = make_plate(40, 40, 10);
  ASSERT_TRUE(session.apply(AddBoxTool{{0, 0, 5}, {5, 5, 5}, true}).ok);
  const auto built = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(built))
      << "feature " << std::get<PartFailure>(built).feature << " reason "
      << static_cast<int>(std::get<PartFailure>(built).reason);
  const auto& body = std::get<PartBuild>(built).body;
  EXPECT_NEAR(body.volume, 40.0 * 40.0 * 10.0 - 1000.0, 1e-6);
}

TEST(PartPrimitive, CylinderAndTorusFuse) {
  auto session = make_plate(60, 60, 2);
  ASSERT_TRUE(session.apply(
      AddCylinderTool{{0, 0, 2}, 5, 10, PrimitiveAxis::kZ}).ok);
  ASSERT_TRUE(session.apply(
      AddTorusTool{{0, 0, 12}, 5, 1, PrimitiveAxis::kY}).ok);
  const auto built = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(built))
      << "feature " << std::get<PartFailure>(built).feature << " reason "
      << static_cast<int>(std::get<PartFailure>(built).reason);
  const auto& body = std::get<PartBuild>(built).body;
  EXPECT_GT(body.volume, 60.0 * 60.0 * 2.0);
  EXPECT_NEAR(body.bounds[2], 0.0, 1e-6);
  EXPECT_GT(body.bounds[5], 12.0);
}

TEST(PartPrimitive, SheepLikeAssemblyBuildsOneSolid) {
  auto session = make_plate(10, 10, 10);
  ASSERT_TRUE(session.apply(
      AddEllipsoidTool{{0, 0, 20}, {16, 14, 16}}).ok);
  ASSERT_TRUE(session.apply(
      AddEllipsoidTool{{0, -13, 24}, {9, 8, 10}}).ok);
  ASSERT_TRUE(session.apply(
      AddEllipsoidTool{{-14, -8, 28}, {6, 4, 5}}).ok);
  ASSERT_TRUE(session.apply(
      AddEllipsoidTool{{14, -8, 28}, {6, 4, 5}}).ok);
  for (const double x : {-7.0, 7.0})
    for (const double y : {-6.0, 6.0})
      ASSERT_TRUE(session.apply(
          AddCylinderTool{{x, y, 0}, 3, 10, PrimitiveAxis::kZ}).ok);
  ASSERT_TRUE(session.apply(
      AddTorusTool{{0, 0, 37.5}, 5, 1.5, PrimitiveAxis::kY}).ok);

  const auto built = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(built))
      << "feature " << std::get<PartFailure>(built).feature << " reason "
      << static_cast<int>(std::get<PartFailure>(built).reason);
  const auto& body = std::get<PartBuild>(built).body;
  EXPECT_GT(body.volume, 15000.0);
  EXPECT_NEAR(body.bounds[2], 0.0, 1e-6);
  EXPECT_GT(body.bounds[5], 40.0);
}

TEST(PartPrimitive, CutWithoutBodyAndInvalidTorusAreRejected) {
  ModelSession empty;
  EXPECT_FALSE(empty.apply(AddBoxTool{{0, 0, 0}, {1, 1, 1}}).ok);
  auto session = make_plate(20, 20, 5);
  EXPECT_FALSE(
      session.apply(AddTorusTool{{0, 0, 0}, 2, 2}).ok);
  EXPECT_FALSE(session.apply(
      AddBoxTool{{0, 0, 3}, {-1, 1, 1}, true}).ok);
}

TEST(PartPrimitive, ParserKnowsEachPrimitive) {
  const auto box = parse_tool_call(
      "solid_box", R"({"x":0,"y":0,"z":5,"hx":2,"hy":3,"hz":4})");
  ASSERT_TRUE(box.ok) << box.error;
  const auto* parsed_box = std::get_if<AddBoxTool>(&*box.tool);
  ASSERT_TRUE(parsed_box);
  EXPECT_DOUBLE_EQ(parsed_box->half_extents[1], 3.0);

  const auto ellipsoid = parse_tool_call(
      "solid_ellipsoid", R"({"x":0,"y":0,"z":5,"rx":2,"ry":3,"rz":4,"cut":true})");
  ASSERT_TRUE(ellipsoid.ok) << ellipsoid.error;
  EXPECT_TRUE(std::get<AddEllipsoidTool>(*ellipsoid.tool).cut);

  const auto cylinder = parse_tool_call(
      "solid_cylinder",
      R"({"x":0,"y":0,"z":0,"radius":2,"height":5,"axis":"y"})");
  ASSERT_TRUE(cylinder.ok) << cylinder.error;
  EXPECT_EQ(std::get<AddCylinderTool>(*cylinder.tool).axis,
            PrimitiveAxis::kY);

  const auto torus = parse_tool_call(
      "solid_torus",
      R"({"x":0,"y":0,"z":0,"major_radius":5,"minor_radius":1,"axis":"x"})");
  ASSERT_TRUE(torus.ok) << torus.error;
  EXPECT_EQ(std::get<AddTorusTool>(*torus.tool).axis, PrimitiveAxis::kX);

  EXPECT_FALSE(parse_tool_call(
                   "solid_torus",
                   R"({"x":0,"y":0,"z":0,"major_radius":1,"minor_radius":2})")
                   .ok);
}

TEST(PartPrimitive, ProjectRoundTripAtVersionNine) {
  auto session = make_plate(30, 20, 4);
  ASSERT_TRUE(session.apply(AddBoxTool{{0, 0, 6}, {3, 3, 2}}).ok);
  ASSERT_TRUE(session.apply(AddEllipsoidTool{{0, 0, 8}, {4, 3, 2}}).ok);
  const auto& sketch =
      std::get<PartSketch>(session.definition().features.front().operation)
          .sketch;
  ProjectData project{sketch, 9, 4, session.definition(), 10};
  const auto bytes = encode_project(project);
  ASSERT_TRUE(bytes);
  EXPECT_NE(bytes->find("\"version\":9"), std::string::npos);
  EXPECT_NE(bytes->find("\"kind\":\"ellipsoid\""), std::string::npos);
  const auto decoded = decode_project(*bytes);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  EXPECT_EQ(std::get<ProjectData>(decoded).part, project.part);
}

}  // namespace
}  // namespace sketchcad
