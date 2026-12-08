#include "sketchcad/ai_examples.h"
#include "sketchcad/ai_provider.h"
#include "sketchcad/model_builder.h"
#include "sketchcad/part_rebuild.h"
#include "sketchcad/project_io.h"

#include <gtest/gtest.h>

#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>

#include <cmath>
#include <numbers>
#include <limits>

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
  EXPECT_FALSE(
      empty.apply(AddBoxTool{{0, 0, 0}, {1, 1, 1}, true}).ok);
  auto session = make_plate(20, 20, 5);
  EXPECT_FALSE(
      session.apply(AddTorusTool{{0, 0, 0}, 2, 2}).ok);
  EXPECT_FALSE(session.apply(
      AddBoxTool{{0, 0, 3}, {-1, 1, 1}, true}).ok);
}

TEST(PartPrimitive, RejectsTubeLikePrimitiveProportions) {
  auto session = make_plate(30, 30, 5);
  EXPECT_FALSE(session.apply(
      AddEllipsoidTool{{0, 0, 20}, {100, 1, 1}}).ok);
  EXPECT_FALSE(session.apply(
      AddBoxTool{{0, 0, 10}, {100, 1, 1}}).ok);
  EXPECT_FALSE(session.apply(
      AddCylinderTool{{0, 0, 0}, 1, 100, PrimitiveAxis::kZ}).ok);
  EXPECT_FALSE(session.apply(
      AddTorusTool{{0, 0, 10}, 50, 1, PrimitiveAxis::kY}).ok);
  // The reasonably proportioned versions still work.
  EXPECT_TRUE(session.apply(
      AddEllipsoidTool{{0, 0, 20}, {8, 6, 7}}).ok);
}

TEST(PartPrimitive, PrimitiveFirstBuildsWithoutSketch) {
  ModelSession session;
  ASSERT_TRUE(session.apply(
      AddEllipsoidTool{{0, 0, 20}, {16, 14, 16}}).ok);
  ASSERT_EQ(session.definition().features.size(), 1u);
  ASSERT_TRUE(session.apply(
      AddEllipsoidTool{{0, -13, 24}, {9, 8, 10}}).ok);
  ASSERT_TRUE(session.apply(
      AddTorusTool{{0, 0, 37.5}, 5, 1.5, PrimitiveAxis::kY}).ok);

  const auto built = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(built))
      << "feature " << std::get<PartFailure>(built).feature << " reason "
      << static_cast<int>(std::get<PartFailure>(built).reason);
  EXPECT_GT(std::get<PartBuild>(built).body.volume, 1000.0);

  ProjectData project{Sketch{}, 3, std::nullopt, session.definition(), 4};
  const auto bytes = encode_project(project);
  ASSERT_TRUE(bytes);
  const auto decoded = decode_project(*bytes);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  EXPECT_EQ(std::get<ProjectData>(decoded).part, project.part);
  EXPECT_TRUE(std::get<ProjectData>(decoded).sketch.entities().empty());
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

TEST(PartPrimitive, GenericPrimitiveSelectsEachShape) {
  const auto cube = parse_tool_call(
      "solid_primitive",
      R"({"shape":"cube","x":1,"y":2,"z":3,"hx":4})");
  ASSERT_TRUE(cube.ok) << cube.error;
  const auto* box = std::get_if<AddBoxTool>(&*cube.tool);
  ASSERT_TRUE(box);
  EXPECT_DOUBLE_EQ(box->half_extents[0], 4.0);
  EXPECT_DOUBLE_EQ(box->half_extents[1], 4.0);
  EXPECT_DOUBLE_EQ(box->half_extents[2], 4.0);

  const auto sphere = parse_tool_call(
      "solid_primitive",
      R"({"shape":"sphere","x":0,"y":0,"z":0,"radius":5})");
  ASSERT_TRUE(sphere.ok) << sphere.error;
  EXPECT_DOUBLE_EQ(std::get<AddEllipsoidTool>(*sphere.tool).radii[2], 5.0);

  const auto cylinder = parse_tool_call(
      "solid_primitive",
      R"({"shape":"cylinder","x":0,"y":0,"z":0,"radius":2,"height":5,"axis":"x"})");
  ASSERT_TRUE(cylinder.ok) << cylinder.error;
  EXPECT_EQ(std::get<AddCylinderTool>(*cylinder.tool).axis,
            PrimitiveAxis::kX);

  const auto torus = parse_tool_call(
      "solid_primitive",
      R"({"shape":"torus","x":0,"y":0,"z":0,"major_radius":5,"minor_radius":1})");
  ASSERT_TRUE(torus.ok) << torus.error;

  const auto wool = parse_tool_call(
      "solid_primitive",
      R"({"shape":"wool","x":0,"y":0,"z":10,"rx":10,"ry":8,"rz":9,"bump_radius":2,"rings":4,"segments":6})");
  ASSERT_TRUE(wool.ok) << wool.error;
  EXPECT_EQ(std::get<AddWoolTool>(*wool.tool).rings, 4);

  EXPECT_FALSE(parse_tool_call(
                   "solid_primitive",
                   R"({"shape":"cube","x":0,"y":0,"z":0})")
                   .ok);
  EXPECT_FALSE(parse_tool_call(
                   "solid_primitive",
                   R"({"shape":"pyramid","x":0,"y":0,"z":0})")
                   .ok);
  bool has_generic = false, has_legacy = false;
  for (const auto& definition : tool_definitions()) {
    has_generic = has_generic || definition.name == "solid_primitive";
    has_legacy = has_legacy || definition.name == "solid_box";
  }
  EXPECT_TRUE(has_generic);
  EXPECT_FALSE(has_legacy);
}

TEST(PartPrimitive, WoolBumpsFuseIntoOneBody) {
  auto session = make_plate(10, 10, 10);
  ASSERT_TRUE(session.apply(
      AddEllipsoidTool{{0, 0, 20}, {12, 10, 12}}).ok);
  const auto before = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(before));
  const double body_volume = std::get<PartBuild>(before).body.volume;
  ASSERT_TRUE(session.apply(
      AddWoolTool{{0, 0, 20}, {12, 10, 12}, 2.5, 4, 6}).ok);
  const auto after = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(after))
      << "feature " << std::get<PartFailure>(after).feature << " reason "
      << static_cast<int>(std::get<PartFailure>(after).reason);
  EXPECT_GT(std::get<PartBuild>(after).body.volume, body_volume);
}

TEST(PartPrimitive, WoolOnACylinderBaseEllipsoid) {
  ModelSession session;
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  ASSERT_TRUE(session.apply(AddCircleTool{"S1", 0, 0, 4}).ok);
  ASSERT_TRUE(session.apply(ExtrudeTool{"S1", "base_pad", 8}).ok);
  ASSERT_TRUE(session.apply(
      AddEllipsoidTool{{0, 0, 20}, {16, 14, 16}}).ok);
  const auto wool =
      session.apply(AddWoolTool{{0, 0, 20}, {16, 14, 16}, 2.5, 5, 8});
  ASSERT_TRUE(wool.ok) << wool.error;
  const auto built = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(built))
      << "feature " << std::get<PartFailure>(built).feature << " reason "
      << static_cast<int>(std::get<PartFailure>(built).reason);
}

TEST(PartPrimitive, WoolFortyBumpsOnTheSameEllipsoid) {
  auto session = make_plate(10, 10, 10);
  ASSERT_TRUE(session.apply(
      AddEllipsoidTool{{0, 0, 20}, {16, 14, 16}}).ok);
  ASSERT_TRUE(session.apply(
      AddWoolTool{{0, 0, 20}, {16, 14, 16}, 2.5, 5, 8}).ok);
  const auto built = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(built))
      << "feature " << std::get<PartFailure>(built).feature << " reason "
      << static_cast<int>(std::get<PartFailure>(built).reason);
  EXPECT_GT(std::get<PartBuild>(built).body.volume, 0);
}




TEST(PartPrimitive, RotatedCylinderChangesBounds) {
  ModelSession session;
  ASSERT_TRUE(session.apply(AddCylinderTool{
      {0, 0, 0}, 2, 10, PrimitiveAxis::kZ, false, {90, 0, 0}}).ok);
  const auto built = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(built))
      << "feature " << std::get<PartFailure>(built).feature << " reason "
      << static_cast<int>(std::get<PartFailure>(built).reason);
  const auto& bounds = std::get<PartBuild>(built).body.bounds;
  // Local +Z becomes -Y: the cylinder lies along Y with radius 2 in XZ.
  EXPECT_NEAR(bounds[0], -2.0, 1e-6);
  EXPECT_NEAR(bounds[1], -10.0, 1e-6);
  EXPECT_NEAR(bounds[2], -2.0, 1e-6);
  EXPECT_NEAR(bounds[3], 2.0, 1e-6);
  EXPECT_NEAR(bounds[4], 0.0, 1e-6);
  EXPECT_NEAR(bounds[5], 2.0, 1e-6);
}

TEST(PartPrimitive, RotatedEllipsoidUsesItsTiltedExtent) {
  ModelSession session;
  ASSERT_TRUE(session.apply(AddEllipsoidTool{
      {0, 0, 0}, {4, 4, 8}, false, {0, 45, 0}}).ok);
  const auto built = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(built))
      << "feature " << std::get<PartFailure>(built).feature << " reason "
      << static_cast<int>(std::get<PartFailure>(built).reason);
  const auto& bounds = std::get<PartBuild>(built).body.bounds;
  const double tilted = std::sqrt(4.0 * 4.0 / 2 + 8.0 * 8.0 / 2);
  EXPECT_NEAR(bounds[0], -tilted, 1e-6);
  EXPECT_NEAR(bounds[3], tilted, 1e-6);
  EXPECT_NEAR(bounds[1], -4.0, 1e-6);
  EXPECT_NEAR(bounds[4], 4.0, 1e-6);
}

TEST(PartPrimitive, RejectsNonFiniteRotation) {
  ModelSession session;
  ASSERT_TRUE(session.apply(AddEllipsoidTool{{0, 0, 10}, {8, 6, 5}}).ok);
  const auto nan = std::numeric_limits<double>::quiet_NaN();
  EXPECT_FALSE(session.apply(
      AddEllipsoidTool{{0, -10, 12}, {4, 3, 4}, false, {0, nan, 0}}).ok);
  EXPECT_FALSE(session.apply(
      AddEllipsoidTool{{0, -10, 12}, {4, 3, 4}, false, {0, 4000, 0}}).ok);
}

TEST(PartPrimitive, WoolCoatIsAppliedAfterLaterSolids) {
  ModelSession session;
  ASSERT_TRUE(session.apply(AddEllipsoidTool{{0, 0, 20}, {16, 14, 16}}).ok);
  ASSERT_TRUE(session.apply(
      AddWoolTool{{0, 0, 20}, {16, 14, 16}, 2.5, 5, 8}).ok);
  ASSERT_TRUE(session.apply(AddEllipsoidTool{{0, -13, 24}, {9, 8, 10}}).ok);
  ASSERT_TRUE(session.apply(AddEllipsoidTool{{14, -8, 28}, {6, 4, 5}}).ok);
  const auto built = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(built))
      << "feature " << std::get<PartFailure>(built).feature << " reason "
      << static_cast<int>(std::get<PartFailure>(built).reason);
  int solids = 0;
  for (TopExp_Explorer it(std::get<PartBuild>(built).body.shape, TopAbs_SOLID);
       it.More(); it.Next())
    ++solids;
  EXPECT_EQ(solids, 1);
  EXPECT_GT(std::get<PartBuild>(built).body.volume, 15000.0);
}

TEST(PartPrimitive, WoolCoatKeepsOneBodySurface) {
  ModelSession session;
  ASSERT_TRUE(session.apply(AddEllipsoidTool{{0, 0, 20}, {16, 14, 16}}).ok);
  const auto plain = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(plain));
  double plain_area = 0;
  int plain_faces = 0;
  for (TopExp_Explorer it(std::get<PartBuild>(plain).body.shape, TopAbs_FACE);
       it.More(); it.Next()) {
    GProp_GProps properties;
    BRepGProp::SurfaceProperties(TopoDS::Face(it.Current()), properties);
    plain_area += properties.Mass();
    ++plain_faces;
  }
  ASSERT_TRUE(session.apply(
      AddWoolTool{{0, 0, 20}, {16, 14, 16}, 2.5, 5, 8}).ok);
  const auto built = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(built))
      << "feature " << std::get<PartFailure>(built).feature << " reason "
      << static_cast<int>(std::get<PartFailure>(built).reason);
  double area = 0;
  int faces = 0;
  for (TopExp_Explorer it(std::get<PartBuild>(built).body.shape, TopAbs_FACE);
       it.More(); it.Next()) {
    GProp_GProps properties;
    BRepGProp::SurfaceProperties(TopoDS::Face(it.Current()), properties);
    area += properties.Mass();
    ++faces;
  }
  EXPECT_EQ(plain_faces, 1);
  EXPECT_LE(faces, 40 + 6);
  EXPECT_LT(area, plain_area * 1.35);
  EXPECT_GT(area, plain_area);
}

TEST(PartPrimitive, FullSheepWithCylinderBaseAndWoolBuilds) {
  ModelSession session;
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "base_sketch", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  ASSERT_TRUE(session.apply(AddCircleTool{"base_sketch", 0, 0, 4}).ok);
  ASSERT_TRUE(session.apply(ExtrudeTool{"base_sketch", "base_pad", 8}).ok);
  ASSERT_TRUE(session.apply(
      AddEllipsoidTool{{0, 0, 20}, {16, 14, 16}}).ok);
  ASSERT_TRUE(session.apply(
      AddWoolTool{{0, 0, 20}, {16, 14, 16}, 2.5, 5, 8}).ok);
  ASSERT_TRUE(session.apply(
      AddEllipsoidTool{{0, -13, 24}, {9, 8, 10}}).ok);
  ASSERT_TRUE(session.apply(
      AddEllipsoidTool{{14, -8, 28}, {6, 4, 5}}).ok);
  ASSERT_TRUE(session.apply(
      AddEllipsoidTool{{-14, -8, 28}, {6, 4, 5}}).ok);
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
  EXPECT_GT(std::get<PartBuild>(built).body.volume, 15000.0);
}

TEST(PartPrimitive, ProjectRoundTripAtVersionNine) {
  auto session = make_plate(30, 20, 4);
  ASSERT_TRUE(session.apply(AddBoxTool{{0, 0, 6}, {3, 3, 2}}).ok);
  ASSERT_TRUE(session.apply(AddEllipsoidTool{{0, 0, 8}, {4, 3, 2}}).ok);
  ASSERT_TRUE(session.apply(AddWoolTool{{0, 0, 8}, {4, 3, 2}, 1.0, 3, 4}).ok);
  const auto& sketch =
      std::get<PartSketch>(session.definition().features.front().operation)
          .sketch;
  ProjectData project{sketch, 9, 4, session.definition(), 10};
  const auto bytes = encode_project(project);
  ASSERT_TRUE(bytes);
  EXPECT_NE(bytes->find("\"version\":9"), std::string::npos);
  EXPECT_NE(bytes->find("\"kind\":\"ellipsoid\""), std::string::npos);
  EXPECT_NE(bytes->find("\"kind\":\"wool\""), std::string::npos);
  const auto decoded = decode_project(*bytes);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  EXPECT_EQ(std::get<ProjectData>(decoded).part, project.part);
}

TEST(PartPrimitive, ProjectRoundTripKeepsPrimitiveRotationAtVersionTen) {
  auto session = make_plate(30, 20, 4);
  ASSERT_TRUE(session.apply(AddEllipsoidTool{
      {0, 0, 8}, {8, 4, 8}, false, {0, 30, -15}}).ok);
  const auto& definition = session.definition();
  const auto& sketch =
      std::get<PartSketch>(definition.features.front().operation).sketch;
  ProjectData project{sketch, 10, 4, definition, 4};
  const auto bytes = encode_project(project);
  ASSERT_TRUE(bytes);
  EXPECT_NE(bytes->find("\"version\":10"), std::string::npos);
  EXPECT_NE(bytes->find("\"rotation\":[0,30,-15]"), std::string::npos);
  const auto decoded = decode_project(*bytes);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  EXPECT_EQ(std::get<ProjectData>(decoded).part, definition);
}


TEST(PartPrimitive, MirrorDuplicatesThePreviousPrimitive) {
  ModelSession session;
  ASSERT_TRUE(session.apply(AddEllipsoidTool{
      {0, 0, 10}, {12, 8, 8}, false}).ok);
  ASSERT_TRUE(session.apply(AddEllipsoidTool{
      {-10, 0, 12}, {4, 3, 4}, false}).ok);
  ASSERT_TRUE(session.apply(MirrorTool{PrimitiveAxis::kX}).ok);
  const auto built = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(built))
      << "feature " << std::get<PartFailure>(built).feature << " reason "
      << static_cast<int>(std::get<PartFailure>(built).reason);
  const auto& bounds = std::get<PartBuild>(built).body.bounds;
  EXPECT_NEAR(bounds[0], -14.0, 1e-2);
  EXPECT_NEAR(bounds[3], 14.0, 1e-2);
}

TEST(PartPrimitive, PatternFusesAGridOfCopies) {
  auto session = make_plate(40, 40, 4);
  ASSERT_TRUE(session.apply(
      AddCylinderTool{{-6, -6, 3}, 2, 6, PrimitiveAxis::kZ}).ok);
  ASSERT_TRUE(session.apply(PatternTool{2, 2, 12, 12}).ok);
  const auto built = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(built))
      << "feature " << std::get<PartFailure>(built).feature << " reason "
      << static_cast<int>(std::get<PartFailure>(built).reason);
  const auto& body = std::get<PartBuild>(built).body;
  const double leg = std::numbers::pi * 4.0 * 5.0;
  EXPECT_NEAR(body.volume, 40.0 * 40.0 * 4.0 + 4 * leg, 4.0);
  EXPECT_NEAR(body.bounds[5], 9.0, 1e-6);
}

TEST(PartPrimitive, RejectsDuplicatingANonPrimitive) {
  auto session = make_plate(40, 40, 4);
  ASSERT_TRUE(session.apply(AddBoxTool{{0, 0, 6}, {4, 4, 4}, true}).ok);
  EXPECT_FALSE(session.apply(PatternTool{2, 1, 10, 0}).ok);
  EXPECT_FALSE(session.apply(MirrorTool{PrimitiveAxis::kX}).ok);
}

TEST(PartPrimitive, RejectsInvalidPatternCounts) {
  auto session = make_plate(40, 40, 4);
  ASSERT_TRUE(session.apply(AddCylinderTool{{-5, 0, 5}, 2, 6}).ok);
  EXPECT_FALSE(session.apply(PatternTool{1, 1, 0, 0}).ok);
  EXPECT_FALSE(session.apply(PatternTool{2, 1, 0, 0}).ok);
  EXPECT_TRUE(session.apply(PatternTool{2, 1, 10, 0}).ok);
}

TEST(PartPrimitive, ProjectRoundTripAtVersionEleven) {
  auto session = make_plate(40, 30, 4);
  ASSERT_TRUE(session.apply(
      AddCylinderTool{{-6, -4, 3}, 2, 6, PrimitiveAxis::kZ}).ok);
  ASSERT_TRUE(session.apply(PatternTool{2, 2, 12, 8}).ok);
  const auto& definition = session.definition();
  const auto& sketch =
      std::get<PartSketch>(definition.features.front().operation).sketch;
  ProjectData project{sketch, 11, 4, definition, 5};
  const auto bytes = encode_project(project);
  ASSERT_TRUE(bytes);
  EXPECT_NE(bytes->find("\"version\":11"), std::string::npos);
  EXPECT_NE(bytes->find("\"kind\":\"pattern\""), std::string::npos);
  const auto decoded = decode_project(*bytes);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  EXPECT_EQ(std::get<ProjectData>(decoded).part, definition);
}


TEST(PartPrimitive, EveryExampleReachesAValidBody) {
  for (const auto& example : ai_examples()) {
    bool uses_trace = false;
    for (const auto& call : example.calls)
      uses_trace = uses_trace || call.first == "sketch_trace";
    if (uses_trace) continue;
    ModelSession session;
    for (const auto& call : example.calls) {
      const auto parsed = parse_tool_call(call.first, call.second);
      ASSERT_TRUE(parsed.ok) << example.name << " " << call.first << ": "
                             << parsed.error;
      const auto applied = session.apply(*parsed.tool);
      ASSERT_TRUE(applied.ok) << example.name << " " << call.first << ": "
                              << applied.error;
    }
    const auto built = rebuild_part(session.definition());
    ASSERT_TRUE(std::holds_alternative<PartBuild>(built))
        << example.name << " feature " << std::get<PartFailure>(built).feature
        << " reason "
        << static_cast<int>(std::get<PartFailure>(built).reason);
  }
}

TEST(PartPrimitive, RejectsRotationOnAProjectBelowVersionTen) {
  ModelSession session;
  ASSERT_TRUE(session.apply(AddEllipsoidTool{
      {0, 0, 10}, {8, 4, 8}, false, {0, 30, 0}}).ok);
  const auto bytes = encode_project(
      ProjectData{Sketch{}, 10, 10, session.definition(), 2});
  ASSERT_TRUE(bytes);
  auto downgraded = *bytes;
  downgraded.replace(downgraded.find("\"version\":10"),
                     std::string("\"version\":10").size(),
                     "\"version\":9");
  const auto decoded = decode_project(downgraded);
  EXPECT_TRUE(std::holds_alternative<ProjectError>(decoded));
}

}  // namespace
}  // namespace sketchcad
