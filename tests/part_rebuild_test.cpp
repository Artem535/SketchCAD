#include "sketchcad/part_rebuild.h"
#include "sketchcad/gear_generator.h"
#include "sketchcad/extrusion.h"
#include "sketchcad/model_builder.h"
#include "sketchcad/sketch_text.h"

#include "sketchcad/dimension_parameters.h"

#include <gtest/gtest.h>

#include <BRepClass3d_SolidClassifier.hxx>
#include <BRepBuilderAPI_Copy.hxx>
#include <BRep_Builder.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Pnt.hxx>

#include <cmath>
#include <limits>
#include <numbers>

namespace sketchcad {
namespace {

Sketch rectangle(double width = 60, double height = 40,
                 Position origin = {0, 0}) {
  Sketch result;
  EXPECT_TRUE(result.create_rectangle(origin, width, height));
  return result;
}

Sketch circle(Position center = {0, 0}, double radius = 6) {
  Sketch result;
  const auto point = result.create_point(center);
  EXPECT_TRUE(point);
  if (point) {
    EXPECT_TRUE(result.create_circle(*point, radius));
  }
  return result;
}

PartDefinition drilled_part() {
  return {{{1, PartSketch{rectangle(), SketchSupport::plane(SketchPlane::kXy)}},
           {2, PartExtrusion{1, 16}},
           {3, PartSketch{circle(), SketchSupport::body(2, BodyFace::kTop)}},
           {4, PartThroughCut{3, 2}}}};
}

TEST(PartRebuild, AllEdgesFilletRebuildsAndRejectsInvalidRadius) {
  PartDefinition part{{{1, PartSketch{rectangle(20, 20), SketchSupport::plane(SketchPlane::kXy)}},
                       {2, PartExtrusion{1, 20}}, {3, PartFilletAllEdges{2, 2}}}};
  PartModel model;
  ASSERT_FALSE(model.update(part));
  ASSERT_NE(model.snapshot(), nullptr);
  const double volume = model.snapshot()->build.body.volume;
  EXPECT_LT(volume, 8000);
  EXPECT_GT(volume, 7000);
  const auto* previous = model.snapshot();
  std::get<PartFilletAllEdges>(part.features.back().operation).radius = 100;
  EXPECT_TRUE(model.update(part));
  EXPECT_EQ(model.snapshot(), previous);
  std::get<PartFilletAllEdges>(part.features.back().operation).radius = 0;
  EXPECT_TRUE(model.update(part));
  EXPECT_EQ(model.snapshot(), previous);
}

TEST(PartRebuild, ReversedExtrusionBuildsBelowTheSupportPlane) {
  PartDefinition part{{{1, PartSketch{rectangle(20, 20),
                                       SketchSupport::plane(SketchPlane::kXy)}},
                       {2, PartExtrusion{1, 20, true}}}};
  const auto result = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result));
  const auto& body = std::get<PartBuild>(result).body;
  EXPECT_NEAR(body.bounds[2], -20, 1e-6);
  EXPECT_NEAR(body.bounds[5], 0, 1e-6);
  EXPECT_NEAR(body.volume, 8000, 1e-4);
}

TEST(PartRebuild, StraightEdgeReferenceFollowsBoxResize) {
  PartDefinition part{{{1, PartSketch{rectangle(20, 20), SketchSupport::plane(SketchPlane::kXy)}},
                       {2, PartExtrusion{1, 20}}}};
  const auto first = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(first));
  const auto& shape = std::get<PartBuild>(first).body.shape;
  TopExp_Explorer edges(shape, TopAbs_EDGE);
  ASSERT_TRUE(edges.More());
  const auto reference = describe_straight_edge(shape, edges.Current());
  ASSERT_TRUE(reference);
  ASSERT_TRUE(resolve_straight_edge(shape, *reference));
  std::get<PartSketch>(part.features[0].operation).sketch = rectangle(35, 20);
  const auto resized = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(resized));
  EXPECT_TRUE(resolve_straight_edge(std::get<PartBuild>(resized).body.shape, *reference));
  auto invalid = *reference;
  invalid[0] = .123456;
  EXPECT_FALSE(resolve_straight_edge(shape, invalid));
  BRepBuilderAPI_Copy copy(edges.Current());
  ASSERT_TRUE(copy.IsDone());
  BRep_Builder builder;
  TopoDS_Compound ambiguous;
  builder.MakeCompound(ambiguous);
  builder.Add(ambiguous, shape);
  builder.Add(ambiguous, copy.Shape());
  EXPECT_FALSE(resolve_straight_edge(ambiguous, *reference));
}

// The vertical edge at the normalized (0, 0) corner keeps its reference when
// the base rectangle is resized, because its endpoints stay at the low bounds.
std::optional<EdgeReference> low_corner_vertical(const TopoDS_Shape& body) {
  for (TopExp_Explorer it(body, TopAbs_EDGE); it.More(); it.Next())
    if (const auto described = describe_straight_edge(body, it.Current());
        described && (*described)[0] == 0 && (*described)[1] == 0 &&
        (*described)[2] == 0 && (*described)[5] == 1)
      return described;
  return std::nullopt;
}

std::optional<EdgeReference> vertical_at(const TopoDS_Shape& body, double x,
                                         double y) {
  for (TopExp_Explorer it(body, TopAbs_EDGE); it.More(); it.Next())
    if (const auto described = describe_straight_edge(body, it.Current());
        described && std::abs((*described)[0] - x) < 1e-6 &&
        std::abs((*described)[1] - y) < 1e-6 && (*described)[2] == 0 &&
        (*described)[5] == 1)
      return described;
  return std::nullopt;
}

TEST(PartRebuild, MultipleChamfersUseSeparateSemanticSelectors) {
  PartDefinition base{
      {{1, PartSketch{rectangle(60, 40), SketchSupport::plane(SketchPlane::kXy)}},
       {2, PartExtrusion{1, 16}}}};
  const auto base_build = rebuild_part(base);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(base_build));
  const auto first =
      vertical_at(std::get<PartBuild>(base_build).body.shape, 0.0, 0.0);
  const auto second =
      vertical_at(std::get<PartBuild>(base_build).body.shape, 1.0, 1.0);
  ASSERT_TRUE(first && second);
  PartDefinition part = base;
  part.features.push_back({3, PartChamferEdges{2, 2, {*first}}});
  part.features.push_back({4, PartChamferEdges{3, 2, {*second}}});
  part.parameters = {{"c1", "2"}, {"c2", "2"}};
  part.parameter_bindings = {
      {"c1", "feature.3.chamfer.distance"},
      {"c2", "feature.4.chamfer.distance"}};
  const auto before = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(before))
      << static_cast<int>(std::get<PartFailure>(before).reason);
  const double volume = std::get<PartBuild>(before).body.volume;
  part.parameters.front().expression = "4";
  const auto larger_first = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(larger_first));
  const double first_volume = std::get<PartBuild>(larger_first).body.volume;
  EXPECT_LT(first_volume, volume);
  part.parameters.front().expression = "2";
  part.parameters.back().expression = "4";
  const auto larger_second = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(larger_second));
  EXPECT_LT(std::get<PartBuild>(larger_second).body.volume, volume);
  EXPECT_DOUBLE_EQ(first_volume, std::get<PartBuild>(larger_second).body.volume);
}

TEST(PartRebuild, SelectedEdgeFilletTracksResizeAndRejectsBadReferences) {
  PartDefinition part{{{1, PartSketch{rectangle(60, 40), SketchSupport::plane(SketchPlane::kXy)}},
                       {2, PartExtrusion{1, 16}}}};
  PartModel base;
  ASSERT_FALSE(base.update(part));
  const auto corner = low_corner_vertical(base.snapshot()->build.body.shape);
  ASSERT_TRUE(corner);
  const double cut = 16 * 9 * (1 - std::numbers::pi_v<double> / 4);
  part.features.push_back({3, PartFilletEdges{2, 3, {*corner}}});
  PartModel model;
  ASSERT_FALSE(model.update(part));
  ASSERT_NE(model.snapshot(), nullptr);
  EXPECT_NEAR(model.snapshot()->build.body.volume, 60 * 40 * 16 - cut, 1e-4);
  std::get<PartSketch>(part.features[0].operation).sketch = rectangle(80, 40);
  ASSERT_FALSE(model.update(part));
  EXPECT_NEAR(model.snapshot()->build.body.volume, 80 * 40 * 16 - cut, 1e-4);
  const auto* last_good = model.snapshot();
  auto missing = *corner;
  missing[0] = .5;
  std::get<PartSketch>(part.features[0].operation).sketch = rectangle(60, 40);
  auto& edges = std::get<PartFilletEdges>(part.features.back().operation).edges;
  edges = {missing};
  EXPECT_TRUE(model.update(part));
  EXPECT_EQ(model.snapshot(), last_good);
  edges = {*corner, *corner};
  EXPECT_TRUE(model.update(part));
  EXPECT_EQ(model.snapshot(), last_good);
  auto& fillet = std::get<PartFilletEdges>(part.features.back().operation);
  for (const double radius : {0., -2., std::numeric_limits<double>::quiet_NaN()}) {
    fillet.radius = radius;
    EXPECT_TRUE(model.update(part));
    EXPECT_EQ(model.snapshot(), last_good);
  }
  const PartDefinition unfiltered{
      {{1, PartSketch{rectangle(60, 40), SketchSupport::plane(SketchPlane::kXy)}},
       {2, PartExtrusion{1, 16}}, {3, PartFilletEdges{2, 3, {}}}}};
  EXPECT_FALSE(valid_part_definition(unfiltered));
}

TEST(PartRebuild, SelectedAndAllEdgeFilletsCompose) {
  PartDefinition base{{{1, PartSketch{rectangle(60, 40), SketchSupport::plane(SketchPlane::kXy)}},
                       {2, PartExtrusion{1, 16}}}};
  const auto first = rebuild_part(base);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(first));
  const auto corner = low_corner_vertical(std::get<PartBuild>(first).body.shape);
  ASSERT_TRUE(corner);
  base.features.push_back({3, PartFilletEdges{2, 3, {*corner}}});
  base.features.push_back({4, PartFilletAllEdges{3, 1}});
  const auto chained = rebuild_part(base);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(chained));
  const double single = 60 * 40 * 16 - 16 * 9 * (1 - std::numbers::pi_v<double> / 4);
  EXPECT_LT(std::get<PartBuild>(chained).body.volume, single);
}

TEST(PartRebuild, AllEdgesChamferRebuildsAndRejectsInvalidDistance) {
  PartDefinition part{{{1, PartSketch{rectangle(20, 20), SketchSupport::plane(SketchPlane::kXy)}},
                       {2, PartExtrusion{1, 20}}, {3, PartChamferAllEdges{2, 2}}}};
  PartModel model;
  ASSERT_FALSE(model.update(part));
  ASSERT_NE(model.snapshot(), nullptr);
  const double volume = model.snapshot()->build.body.volume;
  EXPECT_LT(volume, 8000);
  EXPECT_GT(volume, 7000);
  const auto* previous = model.snapshot();
  std::get<PartChamferAllEdges>(part.features.back().operation).distance = 100;
  EXPECT_TRUE(model.update(part));
  EXPECT_EQ(model.snapshot(), previous);
  std::get<PartChamferAllEdges>(part.features.back().operation).distance = 0;
  EXPECT_TRUE(model.update(part));
  EXPECT_EQ(model.snapshot(), previous);
}

TEST(PartRebuild, ParameterSpecsEnforceRangeAndIntegerConstraints) {
  PartDefinition part{
      {{1, PartSketch{rectangle(20, 20), SketchSupport::plane(SketchPlane::kXy)}},
       {2, PartExtrusion{1, 20}}},
      {{"w", "20"}, {"n", "2"}}};
  PartParameterSpec width;
  width.name = "w";
  width.minimum = 10.0;
  width.maximum = 30.0;
  PartParameterSpec count;
  count.name = "n";
  count.type = PartParameterType::kInteger;
  part.parameter_specs = {width, count};
  EXPECT_TRUE(valid_part_definition(part));
  part.parameters.front().expression = "5";
  EXPECT_FALSE(valid_part_definition(part));
  part.parameters.front().expression = "35";
  EXPECT_FALSE(valid_part_definition(part));
  part.parameters.front().expression = "20";
  part.parameters.back().expression = "2.5";
  EXPECT_FALSE(valid_part_definition(part));
}

TEST(PartRebuild, IndependentBoxBodiesFormCompound) {
  PartDefinition part{
      {{1, PartBoxPrimitive{0, {0, 0, 0}, {5, 5, 5}}},
       {2, PartBoxPrimitive{0, {20, 0, 0}, {5, 5, 5}}}}};
  EXPECT_TRUE(valid_part_definition(part));
  const auto result = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result));
  const auto& body = std::get<PartBuild>(result).body;
  EXPECT_NEAR(body.volume, 2000.0, 1e-6);
  EXPECT_NEAR(body.bounds[0], -5.0, 1e-6);
  EXPECT_NEAR(body.bounds[3], 25.0, 1e-6);
  EXPECT_EQ(std::get<PartBuild>(result).bodies.size(), 2u);
}

TEST(PartRebuild, ParameterBindingTracksBoxDimensionsAndCenter) {
  PartDefinition part{
      {{1, PartBoxPrimitive{0, {0, 0, 0}, {10, 5, 2}}}}, {{"w", "10"}}};
  part.parameter_bindings.push_back({"w", "feature.1.box.half_x"});
  const auto before = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(before));
  EXPECT_NEAR(std::get<PartBuild>(before).body.volume, 800.0, 1e-6);
  part.parameters.front().expression = "20";
  const auto after = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(after));
  EXPECT_NEAR(std::get<PartBuild>(after).body.volume, 1600.0, 1e-6);
  part.parameters.front().expression = "10";
  part.parameter_bindings.back().target = "feature.1.box.center_z";
  const auto moved = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(moved));
  EXPECT_NEAR(std::get<PartBuild>(moved).body.bounds[2], 8.0, 1e-6);
  EXPECT_NEAR(std::get<PartBuild>(moved).body.bounds[5], 12.0, 1e-6);
}

TEST(PartRebuild, ParameterBindingTracksChamferDistance) {
  PartDefinition part{
      {{1, PartSketch{rectangle(20, 20), SketchSupport::plane(SketchPlane::kXy)}},
       {2, PartExtrusion{1, 20}}, {3, PartChamferAllEdges{2, 2}}},
      {{"c", "2"}}};
  part.parameter_bindings.push_back(
      {"c", "feature.3.chamfer.distance"});
  const auto before = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(before));
  const double sharp = std::get<PartBuild>(before).body.volume;
  part.parameters.front().expression = "4";
  const auto after = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(after));
  const double wider = std::get<PartBuild>(after).body.volume;
  EXPECT_LT(wider, 8000);
  EXPECT_GT(wider, 0);
  EXPECT_NE(wider, sharp);
}

TEST(PartRebuild, ParameterBindingsRejectUnknownTargets) {
  PartDefinition part{
      {{1, PartSketch{rectangle(20, 20), SketchSupport::plane(SketchPlane::kXy)}},
       {2, PartExtrusion{1, 20}}, {3, PartChamferAllEdges{2, 2}}},
      {{"c", "2"}}};
  part.parameter_bindings.push_back(
      {"c", "feature.3.chamfer.distance"});
  EXPECT_TRUE(valid_part_definition(part));
  part.parameter_bindings.back().target = "feature.99.chamfer.distance";
  EXPECT_FALSE(valid_part_definition(part));
  part.parameter_bindings.back().target = "feature.3.chamfer.radius";
  EXPECT_FALSE(valid_part_definition(part));
  part.parameter_bindings.back().target = "feature.3.chamfer.distance";
  part.parameter_bindings.back().parameter = "missing";
  EXPECT_FALSE(valid_part_definition(part));
}

TEST(PartRebuild, ParameterBindingTracksPatternCount) {
  PartDefinition part{
      {{1, PartSketch{rectangle(20, 20), SketchSupport::plane(SketchPlane::kXy)}},
       {2, PartExtrusion{1, 20}},
       {3, PartBodyPattern{2, 1, 1, 30, 0}}},
      {{"n", "1"}}};
  part.parameter_bindings.push_back(
      {"n", "feature.3.body_pattern.count_x"});
  const auto one = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(one));
  const double one_volume = std::get<PartBuild>(one).body.volume;
  part.parameters.front().expression = "2";
  const auto two = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(two));
  const double two_volume = std::get<PartBuild>(two).body.volume;
  EXPECT_GT(two_volume, one_volume * 1.5);
}

TEST(PartRebuild, SelectedEdgeChamferTracksResizeAndRejectsBadReferences) {
  PartDefinition part{{{1, PartSketch{rectangle(60, 40), SketchSupport::plane(SketchPlane::kXy)}},
                       {2, PartExtrusion{1, 16}}}};
  PartModel base;
  ASSERT_FALSE(base.update(part));
  const auto corner = low_corner_vertical(base.snapshot()->build.body.shape);
  ASSERT_TRUE(corner);
  const double cut = 16 * 0.5 * 3.0 * 3.0;
  part.features.push_back({3, PartChamferEdges{2, 3, {*corner}}});
  PartModel model;
  ASSERT_FALSE(model.update(part));
  ASSERT_NE(model.snapshot(), nullptr);
  EXPECT_NEAR(model.snapshot()->build.body.volume, 60 * 40 * 16 - cut, 1e-4);
  std::get<PartSketch>(part.features[0].operation).sketch = rectangle(80, 40);
  ASSERT_FALSE(model.update(part));
  EXPECT_NEAR(model.snapshot()->build.body.volume, 80 * 40 * 16 - cut, 1e-4);
  const auto* last_good = model.snapshot();
  auto missing = *corner;
  missing[0] = .5;
  std::get<PartSketch>(part.features[0].operation).sketch = rectangle(60, 40);
  auto& edges = std::get<PartChamferEdges>(part.features.back().operation).edges;
  edges = {missing};
  EXPECT_TRUE(model.update(part));
  EXPECT_EQ(model.snapshot(), last_good);
  edges = {*corner, *corner};
  EXPECT_TRUE(model.update(part));
  EXPECT_EQ(model.snapshot(), last_good);
  auto& chamfer = std::get<PartChamferEdges>(part.features.back().operation);
  for (const double distance : {0., -2., std::numeric_limits<double>::quiet_NaN()}) {
    chamfer.distance = distance;
    EXPECT_TRUE(model.update(part));
    EXPECT_EQ(model.snapshot(), last_good);
  }
  const PartDefinition unfiltered{
      {{1, PartSketch{rectangle(60, 40), SketchSupport::plane(SketchPlane::kXy)}},
       {2, PartExtrusion{1, 16}}, {3, PartChamferEdges{2, 3, {}}}}};
  EXPECT_FALSE(valid_part_definition(unfiltered));
}

TEST(PartRebuild, FaceSupportedSketchFollowsExtrusionHeight) {
  const FaceReference top{0.5, 0.5, 1.0, 0.0, 0.0, 1.0, 1.0, 0.0, 0.0};
  auto definition = [&](double height, double offset) {
    return PartDefinition{
        {{1, PartSketch{rectangle(20, 20),
                        SketchSupport::plane(SketchPlane::kXy)}},
         {2, PartExtrusion{1, height}},
         {3, PartSketch{Sketch{},
                        SketchSupport::face_plane(2, top, offset)}}}};
  };
  const auto low = rebuild_part(definition(20, 0));
  ASSERT_TRUE(std::holds_alternative<PartBuild>(low));
  EXPECT_NEAR(std::get<PartBuild>(low).sketch_origins.at(3)[2], 20.0, 1e-6);
  const auto high = rebuild_part(definition(30, 0));
  ASSERT_TRUE(std::holds_alternative<PartBuild>(high));
  EXPECT_NEAR(std::get<PartBuild>(high).sketch_origins.at(3)[2], 30.0, 1e-6);
  const auto offset = rebuild_part(definition(30, 2));
  ASSERT_TRUE(std::holds_alternative<PartBuild>(offset));
  EXPECT_NEAR(std::get<PartBuild>(offset).sketch_origins.at(3)[2], 32.0, 1e-6);
  auto missing = definition(30, 0);
  std::get<PartSketch>(missing.features.back().operation).support.face_reference =
      FaceReference{0.5, 0.5, 1.0, 0.0, 0.0, -1.0, 1.0, 0.0, 0.0};
  const auto failed = rebuild_part(missing);
  ASSERT_TRUE(std::holds_alternative<PartFailure>(failed));
  EXPECT_EQ(std::get<PartFailure>(failed).feature, 3);
  EXPECT_EQ(std::get<PartFailure>(failed).reason, PartError::kInvalidReference);
}

TEST(PartRebuild, BodyMirrorAndPatternProduceCompounds) {
  PartDefinition mirrored{
      {{1, PartSketch{rectangle(10, 10, {20, 0}),
                      SketchSupport::plane(SketchPlane::kXy)}},
       {2, PartExtrusion{1, 10}},
       {3, PartBodyMirror{2, PrimitiveAxis::kX}}}};
  const auto mirror_result = rebuild_part(mirrored);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(mirror_result));
  const auto& mirror_body = std::get<PartBuild>(mirror_result).body;
  EXPECT_NEAR(mirror_body.volume, 2000.0, 1e-4);
  EXPECT_NEAR(mirror_body.bounds[0], -30.0, 1e-6);
  EXPECT_NEAR(mirror_body.bounds[3], 30.0, 1e-6);

  PartDefinition patterned{
      {{1, PartSketch{rectangle(10, 10), SketchSupport::plane(SketchPlane::kXy)}},
       {2, PartExtrusion{1, 10}},
       {3, PartBodyPattern{2, 2, 2, 20, 20}}}};
  const auto pattern_result = rebuild_part(patterned);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(pattern_result));
  const auto& pattern_body = std::get<PartBuild>(pattern_result).body;
  EXPECT_NEAR(pattern_body.volume, 4000.0, 1e-4);
  EXPECT_NEAR(pattern_body.bounds[3], 30.0, 1e-6);
  EXPECT_NEAR(pattern_body.bounds[4], 30.0, 1e-6);
  PartDefinition invalid{
      {{1, PartSketch{rectangle(10, 10), SketchSupport::plane(SketchPlane::kXy)}},
       {2, PartExtrusion{1, 10}},
       {3, PartBodyPattern{2, 1, 1, 20, 0}}}};
  EXPECT_FALSE(valid_part_definition(invalid));
}

TEST(PartRebuild, ExactHoleAndSemanticSupportOrigin) {
  const auto definition = drilled_part();
  const auto original = definition;
  const auto result = rebuild_part(definition);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result));
  const auto& built = std::get<PartBuild>(result);
  EXPECT_EQ(built.tip, 4);
  EXPECT_NEAR(built.body.volume, (2400 - 36 * std::numbers::pi) * 16, 1e-4);
  EXPECT_EQ(built.sketch_origins.at(1), (std::array<double, 3>{0, 0, 0}));
  EXPECT_EQ(built.sketch_origins.at(3), (std::array<double, 3>{30, 20, 16}));
  EXPECT_EQ(definition, original);
}

TEST(PartRebuild, RebuildsDescendantsAfterWidthAndHeightChange) {
  PartModel model;
  auto definition = drilled_part();
  ASSERT_FALSE(model.update(definition));
  std::get<PartSketch>(definition.features[0].operation).sketch = rectangle(80);
  std::get<PartExtrusion>(definition.features[1].operation).height = 24;
  ASSERT_FALSE(model.update(definition));
  const auto* snapshot = model.snapshot();
  ASSERT_NE(snapshot, nullptr);
  EXPECT_EQ(snapshot->definition, definition);
  EXPECT_EQ(snapshot->build.tip, 4);
  EXPECT_NEAR(snapshot->build.body.volume,
              (3200 - 36 * std::numbers::pi) * 24, 1e-4);
  EXPECT_EQ(snapshot->build.sketch_origins.at(3),
            (std::array<double, 3>{40, 20, 24}));
  EXPECT_NEAR(snapshot->build.body.bounds[3], 80, 1e-6);
  EXPECT_NEAR(snapshot->build.body.bounds[5], 24, 1e-6);
  BRepClass3d_SolidClassifier at_hole(snapshot->build.body.shape,
                                     gp_Pnt(40, 20, 12), 1e-7);
  BRepClass3d_SolidClassifier at_old_center(snapshot->build.body.shape,
                                           gp_Pnt(30, 20, 12), 1e-7);
  EXPECT_EQ(at_hole.State(), TopAbs_OUT);
  EXPECT_EQ(at_old_center.State(), TopAbs_IN);
}

TEST(PartRebuild, ThroughPaddingAlsoWorksAtMaximumExtrusionHeight) {
  auto definition = drilled_part();
  std::get<PartExtrusion>(definition.features[1].operation).height = 1e6;
  const auto result = rebuild_part(definition);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result));
  EXPECT_NEAR(std::get<PartBuild>(result).body.volume,
              (2400 - 36 * std::numbers::pi) * 1e6, 1);
}

TEST(PartRebuild, IntersectingEdgeProfileMakesExactNotch) {
  auto definition = drilled_part();
  std::get<PartSketch>(definition.features[2].operation).sketch = circle({30, 0});
  const auto result = rebuild_part(definition);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result));
  EXPECT_NEAR(std::get<PartBuild>(result).body.volume,
              (2400 - 18 * std::numbers::pi) * 16, 1e-4);
}

TEST(PartRebuild, SequentialCutsAndUnusedSketchKeepOneBody) {
  auto definition = drilled_part();
  definition.features.push_back({5, PartSketch{circle({15, 0}, 3), SketchSupport::body(4, BodyFace::kTop)}});
  definition.features.push_back({6, PartThroughCut{5, 4}});
  // Draft contours need not be closed until an operation consumes them.
  definition.features.push_back({7, PartSketch{Sketch{}, SketchSupport::body(6, BodyFace::kTop)}});
  const auto result = rebuild_part(definition);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result));
  EXPECT_EQ(std::get<PartBuild>(result).tip, 6);
  EXPECT_NEAR(std::get<PartBuild>(result).body.volume,
              (2400 - 45 * std::numbers::pi) * 16, 1e-4);
}

TEST(PartRebuild, RejectsInvalidIdsAndReferencesTransactionally) {
  const auto good = drilled_part();
  PartModel model;
  ASSERT_FALSE(model.update(good));
  const auto* original = model.snapshot();
  const auto expect_failure = [&](const PartDefinition& bad, FeatureId id,
                                  PartError reason) {
    const auto error = model.update(bad);
    ASSERT_TRUE(error);
    EXPECT_EQ(error->feature, id);
    EXPECT_EQ(error->reason, reason);
    EXPECT_EQ(model.snapshot(), original);
    EXPECT_EQ(model.snapshot()->definition, good);
  };
  auto bad = good;
  bad.features[3].id = 0;
  expect_failure(bad, 0, PartError::kInvalidId);
  bad = good;
  bad.features[3].id = 2;
  expect_failure(bad, 2, PartError::kInvalidId);
  bad = good;
  std::get<PartExtrusion>(bad.features[1].operation).sketch = 3;
  expect_failure(bad, 2, PartError::kInvalidReference);
  bad = good;
  std::get<PartThroughCut>(bad.features[3].operation).sketch = 2;
  expect_failure(bad, 4, PartError::kInvalidReference);
  bad = good;
  std::get<PartSketch>(bad.features[2].operation).support =
      SketchSupport::body(1, BodyFace::kTop);
  expect_failure(bad, 3, PartError::kInvalidReference);
  bad = good;
  bad.features.push_back({5, PartExtrusion{1, 10}});
  expect_failure(bad, 5, PartError::kUnsupportedSequence);
  bad = good;
  bad.features.push_back({5, PartSketch{circle({15, 0}),
                                        SketchSupport::body(2, BodyFace::kTop)}});
  // Body 2 was consumed by the through cut; multi-body references must point
  // at a current tip, so this is an invalid reference rather than a sequence.
  expect_failure(bad, 5, PartError::kInvalidReference);
  bad = good;
  std::get<PartSketch>(bad.features[2].operation).support =
      SketchSupport::plane(SketchPlane::kXy);
  // The sketch with the illegal support is the reported culprit.
  expect_failure(bad, 3, PartError::kUnsupportedSequence);
}

TEST(PartRebuild, RejectsInvalidGeometryWithoutChangingLastGoodShape) {
  PartModel model;
  const auto good = drilled_part();
  ASSERT_FALSE(model.update(good));
  const auto* original = model.snapshot();
  const auto expect_failure = [&](Sketch sketch, PartError reason) {
    auto bad = good;
    std::get<PartSketch>(bad.features[2].operation).sketch = std::move(sketch);
    const auto error = model.update(bad);
    ASSERT_TRUE(error);
    EXPECT_EQ(error->feature, 4);
    EXPECT_EQ(error->reason, reason);
    EXPECT_EQ(model.snapshot(), original);
    EXPECT_EQ(model.snapshot()->definition, good);
  };
  expect_failure(Sketch{}, PartError::kInvalidSketch);
  expect_failure(circle({100, 0}), PartError::kIneffectiveCut);
  expect_failure(circle({36, 0}), PartError::kIneffectiveCut);
  expect_failure(rectangle(2, 42, {-1, -21}), PartError::kInvalidSolid);
  expect_failure(rectangle(80, 60, {-40, -30}), PartError::kInvalidSolid);
  auto bad = good;
  std::get<PartExtrusion>(bad.features[1].operation).height =
      std::numeric_limits<double>::quiet_NaN();
  const auto error = model.update(bad);
  ASSERT_TRUE(error);
  EXPECT_EQ(error->feature, 2);
  EXPECT_EQ(error->extrusion_error, ExtrusionError::kInvalidHeight);
  EXPECT_EQ(model.snapshot(), original);
}

TEST(PartRebuild, ReportsNoBodyAndMissingSupportWithoutPublishing) {
  PartModel model;
  EXPECT_EQ(model.snapshot(), nullptr);
  auto error = model.update({});
  ASSERT_TRUE(error);
  EXPECT_EQ(error->reason, PartError::kNoBody);
  error = model.update({{{1, PartSketch{rectangle(), SketchSupport::plane(SketchPlane::kXy)}}}});
  ASSERT_TRUE(error);
  EXPECT_EQ(error->reason, PartError::kNoBody);
  error = model.update({{{1, PartSketch{circle(), SketchSupport::body(2, BodyFace::kTop)}}}});
  ASSERT_TRUE(error);
  EXPECT_EQ(error->reason, PartError::kInvalidReference);
  EXPECT_EQ(model.snapshot(), nullptr);
}
TEST(PartRebuild, SideSupportsCutAlongTheirOwnNormal) {
  const auto base = [](SketchPlane plane) {
    return PartDefinition{{{1, PartSketch{rectangle(), SketchSupport::plane(plane)}},
                           {2, PartExtrusion{1, 16}}}};
  };
  // XZ extrudes toward -Y and YZ toward +X, both from the global origin.
  const auto xz = rebuild_part(base(SketchPlane::kXz));
  ASSERT_TRUE(std::holds_alternative<PartBuild>(xz));
  EXPECT_NEAR(std::get<PartBuild>(xz).body.volume, 60 * 40 * 16, 1e-6);
  EXPECT_NEAR(std::get<PartBuild>(xz).body.bounds[1], -16, 1e-9);
  EXPECT_NEAR(std::get<PartBuild>(xz).body.bounds[4], 0, 1e-9);
  const auto yz = rebuild_part(base(SketchPlane::kYz));
  ASSERT_TRUE(std::holds_alternative<PartBuild>(yz));
  EXPECT_NEAR(std::get<PartBuild>(yz).body.bounds[0], 0, 1e-9);
  EXPECT_NEAR(std::get<PartBuild>(yz).body.bounds[3], 16, 1e-9);

  PartDefinition part = {{{1, PartSketch{rectangle(), SketchSupport::plane(SketchPlane::kXy)}},
                          {2, PartExtrusion{1, 16}}}};

  // The hole removes a 12 mm cylinder across the body along its own normal:
  // 60 mm for right/front-depth is the X span, 40 mm the Y span, 16 mm the Z.
  const struct {
    BodyFace face;
    double depth;
  } faces[] = {{BodyFace::kRight, 60}, {BodyFace::kFront, 40},
               {BodyFace::kBottom, 16}};
  for (const auto& entry : faces) {
    auto candidate = part;
    candidate.features.push_back(
        {3, PartSketch{circle(), SketchSupport::body(2, entry.face)}});
    candidate.features.push_back({4, PartThroughCut{3, 2}});
    const auto result = rebuild_part(candidate);
    ASSERT_TRUE(std::holds_alternative<PartBuild>(result))
        << "face " << int(entry.face);
    EXPECT_NEAR(std::get<PartBuild>(result).body.volume,
                60 * 40 * 16 - 36 * std::numbers::pi * entry.depth, 1e-4);
  }
}

TEST(PartRebuild, SideHoleFollowsBodyResize) {
  PartDefinition definition{{
      {1, PartSketch{rectangle(), SketchSupport::plane(SketchPlane::kXy)}},
      {2, PartExtrusion{1, 16}},
      {3, PartSketch{circle(), SketchSupport::body(2, BodyFace::kRight)}},
      {4, PartThroughCut{3, 2}}}};
  const auto original = rebuild_part(definition);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(original));
  EXPECT_NEAR(std::get<PartBuild>(original).body.volume,
              60 * 40 * 16 - 36 * std::numbers::pi * 60, 1e-4);
  // The right-face hole runs along X at the (y, z) bounding-box center.
  BRepClass3d_SolidClassifier before(std::get<PartBuild>(original).body.shape,
                                     gp_Pnt(30, 20, 8), 1e-7);
  EXPECT_EQ(before.State(), TopAbs_OUT);

  std::get<PartSketch>(definition.features[0].operation).sketch = rectangle(80);
  std::get<PartExtrusion>(definition.features[1].operation).height = 24;
  const auto resized = rebuild_part(definition);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(resized));
  EXPECT_NEAR(std::get<PartBuild>(resized).body.volume,
              80 * 40 * 24 - 36 * std::numbers::pi * 80, 1e-4);
  // Still centered on the resized bounding box: (y, z) moved 20->20 and 8->12.
  BRepClass3d_SolidClassifier after(std::get<PartBuild>(resized).body.shape,
                                    gp_Pnt(40, 20, 12), 1e-7);
  EXPECT_EQ(after.State(), TopAbs_OUT);
  // The old hole centre is on the boundary; probe a point safely inside.
  BRepClass3d_SolidClassifier solid_probe(
      std::get<PartBuild>(resized).body.shape, gp_Pnt(40, 20, 2), 1e-7);
  EXPECT_EQ(solid_probe.State(), TopAbs_IN);
}

TEST(PartRebuild, RejectsBranchedAndUnsupportedSpatialChains) {
  PartModel model;
  const auto good = drilled_part();
  ASSERT_FALSE(model.update(good));
  const auto expect_failure = [&](const PartDefinition& bad, FeatureId id,
                                  PartError reason) {
    const auto error = model.update(bad);
    ASSERT_TRUE(error);
    EXPECT_EQ(error->feature, id);
    EXPECT_EQ(error->reason, reason);
    EXPECT_EQ(model.snapshot()->definition, good);
  };
  // A datum-plane sketch cannot extend an existing body.
  auto bad = good;
  bad.features.push_back(
      {5, PartSketch{Sketch{}, SketchSupport::plane(SketchPlane::kXz)}});
  expect_failure(bad, 5, PartError::kUnsupportedSequence);
  // The base sketch is global XY, never a body support.
  bad = good;
  std::get<PartSketch>(bad.features[0].operation).support = SketchSupport::body(1, BodyFace::kTop);
  expect_failure(bad, 1, PartError::kInvalidReference);
  // A stale solid reference.
  bad = good;
  std::get<PartSketch>(bad.features[2].operation).support =
      SketchSupport::body(1, BodyFace::kTop);
  expect_failure(bad, 3, PartError::kInvalidReference);
}

TEST(PartRebuild, BoundedTopCutRemovesExactVolumeAndTracksResize) {
  PartDefinition part{{{1, PartSketch{rectangle(60, 40), SketchSupport::plane(SketchPlane::kXy)}},
                       {2, PartExtrusion{1, 16}},
                       {3, PartSketch{circle(), SketchSupport::body(2, BodyFace::kTop)}},
                       {4, PartBoundedCut{3, 2, 2}}}};
  PartModel model;
  ASSERT_FALSE(model.update(part));
  ASSERT_NE(model.snapshot(), nullptr);
  const double pocket = 36 * std::numbers::pi_v<double> * 2;
  EXPECT_NEAR(model.snapshot()->build.body.volume, 60 * 40 * 16 - pocket, 1e-4);
  std::get<PartSketch>(part.features[0].operation).sketch = rectangle(80, 40);
  std::get<PartExtrusion>(part.features[1].operation).height = 24;
  ASSERT_FALSE(model.update(part));
  EXPECT_NEAR(model.snapshot()->build.body.volume, 80 * 40 * 24 - pocket, 1e-4);
  const auto* last_good = model.snapshot();
  auto& cut = std::get<PartBoundedCut>(part.features.back().operation);
  for (const double depth : {0., -2., std::numeric_limits<double>::quiet_NaN(),
                             std::numeric_limits<double>::infinity(), 24., 100.}) {
    cut.depth = depth;
    const auto failure = model.update(part);
    ASSERT_TRUE(failure);
    EXPECT_EQ(failure->reason, PartError::kInvalidDepth);
    EXPECT_EQ(model.snapshot(), last_good);
  }
}

TEST(PartRebuild, ParameterDrivenHeightRebuildsAndRollsBack) {
  PartDefinition part{
      {{1, PartSketch{rectangle(60, 40), SketchSupport::plane(SketchPlane::kXy)}},
       {2, PartExtrusion{1, Length{std::string("h*2")}}}},
      {{"h", "8"}}};
  PartModel model;
  ASSERT_FALSE(model.update(part));
  ASSERT_NE(model.snapshot(), nullptr);
  EXPECT_NEAR(model.snapshot()->build.body.volume, 60 * 40 * 16, 1e-4);
  auto& height = part.parameters.front();
  height.expression = "10";
  ASSERT_FALSE(model.update(part));
  EXPECT_NEAR(model.snapshot()->build.body.volume, 60 * 40 * 20, 1e-4);
  const auto* last_good = model.snapshot();
  height.expression = "missing";
  const auto failure = model.update(part);
  ASSERT_TRUE(failure);
  EXPECT_EQ(failure->reason, PartError::kInvalidParameter);
  ASSERT_TRUE(failure->parameter);
  EXPECT_EQ(failure->parameter->reason, ParameterError::kUnknownName);
  EXPECT_EQ(model.snapshot(), last_good);
}

TEST(PartRebuild, ParameterDrivenPocketDepthRebuildsAndRejectsInvalidDepth) {
  PartDefinition part{
      {{1, PartSketch{rectangle(60, 40), SketchSupport::plane(SketchPlane::kXy)}},
       {2, PartExtrusion{1, 16}},
       {3, PartSketch{circle(), SketchSupport::body(2, BodyFace::kTop)}},
       {4, PartBoundedCut{3, 2, Length{std::string("d")}}}},
      {{"d", "2"}}};
  PartModel model;
  ASSERT_FALSE(model.update(part));
  ASSERT_NE(model.snapshot(), nullptr);
  const double base = 60 * 40 * 16;
  const double pocket = 36 * std::numbers::pi_v<double>;
  EXPECT_NEAR(model.snapshot()->build.body.volume, base - pocket * 2, 1e-4);
  auto& depth = part.parameters.front();
  depth.expression = "3";
  ASSERT_FALSE(model.update(part));
  EXPECT_NEAR(model.snapshot()->build.body.volume, base - pocket * 3, 1e-4);
  depth.expression = "-1";
  const auto failure = model.update(part);
  ASSERT_TRUE(failure);
  EXPECT_EQ(failure->reason, PartError::kInvalidDepth);
}

TEST(PartRebuild, BoundedSidePocketUsesInwardSupportNormal) {
  PartDefinition part{{{1, PartSketch{rectangle(60, 40), SketchSupport::plane(SketchPlane::kXy)}},
                       {2, PartExtrusion{1, 16}},
                       {3, PartSketch{circle(), SketchSupport::body(2, BodyFace::kRight)}},
                       {4, PartBoundedCut{3, 2, 5}}}};
  const auto result = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result));
  const auto& body = std::get<PartBuild>(result).body;
  EXPECT_NEAR(body.volume, 60 * 40 * 16 - 36 * std::numbers::pi_v<double> * 5, 1e-4);
  BRepClass3d_SolidClassifier classifier(body.shape);
  classifier.Perform(gp_Pnt(57, 20, 8), 1e-7);
  EXPECT_EQ(classifier.State(), TopAbs_OUT);
  classifier.Perform(gp_Pnt(54, 20, 8), 1e-7);
  EXPECT_EQ(classifier.State(), TopAbs_IN);
}


TEST(PartRebuild, WidthDimensionFromParameterRebuildsVolume) {
  Sketch sketch;
  const auto polyline = sketch.create_rectangle({0, 0}, 60, 40);
  ASSERT_TRUE(polyline);
  ASSERT_TRUE(sketch.add_constraint(ConstraintKind::kHorizontal,
                                    polyline->lines[0]));
  ASSERT_TRUE(sketch.add_constraint(ConstraintKind::kVertical,
                                    polyline->lines[1]));
  ASSERT_TRUE(sketch.add_constraint(ConstraintKind::kHorizontal,
                                    polyline->lines[2]));
  ASSERT_TRUE(sketch.add_constraint(ConstraintKind::kVertical,
                                    polyline->lines[3]));
  const auto line = polyline->lines[0];
  const auto width = measure(sketch, ConstraintKind::kLength, line);
  ASSERT_TRUE(width);
  const auto dimension = sketch.add_dimension(
      ConstraintKind::kLength, line, 0, *width);
  ASSERT_TRUE(dimension);
  const auto height = measure(sketch, ConstraintKind::kLength,
                              polyline->lines[1]);
  ASSERT_TRUE(height);
  const auto height_dimension = sketch.add_dimension(
      ConstraintKind::kLength, polyline->lines[1], 0, *height);
  ASSERT_TRUE(height_dimension);
  ASSERT_TRUE(sketch.set_dimension(*dimension, *width, std::string("w")));
  PartDefinition part{
      {{1, PartSketch{sketch, SketchSupport::plane(SketchPlane::kXy)}},
       {2, PartExtrusion{1, 10}}},
      {{"w", "60"}}};
  auto resolved = resolve_part_dimensions(part);
  ASSERT_TRUE(std::holds_alternative<PartDefinition>(resolved));
  const auto first = rebuild_part(std::get<PartDefinition>(resolved));
  ASSERT_TRUE(std::holds_alternative<PartBuild>(first));
  EXPECT_NEAR(std::get<PartBuild>(first).body.volume, 60 * 40 * 10, 1e-4);

  part.parameters.front().expression = "80";
  resolved = resolve_part_dimensions(part);
  ASSERT_TRUE(std::holds_alternative<PartDefinition>(resolved));
  const auto second = rebuild_part(std::get<PartDefinition>(resolved));
  ASSERT_TRUE(std::holds_alternative<PartBuild>(second));
  EXPECT_NEAR(std::get<PartBuild>(second).body.volume, 80 * 40 * 10, 1e-4);
}


TEST(PartRebuild, FixedPlaneCanStartABody) {
  Sketch rectangle;
  ASSERT_TRUE(rectangle.create_rectangle({-10, -10}, 20, 20));
  PartDefinition part{
      {{1, PartSketch{rectangle, SketchSupport::fixed_plane(
                                    FixedPlane{{0, 0, 20},
                                               {0, 0, 1},
                                               {1, 0, 0}})}},
       {2, PartExtrusion{1, 10}}}};
  const auto result = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result))
      << int(std::get<PartFailure>(result).reason);
  const auto& body = std::get<PartBuild>(result).body;
  EXPECT_NEAR(body.volume, 4000.0, 1e-6);
  EXPECT_NEAR(body.bounds[2], 20.0, 1e-4);
  EXPECT_NEAR(body.bounds[5], 30.0, 1e-4);
}

TEST(PartRebuild, FixedPlaneCutsTheCurrentBody) {
  Sketch pocket;
  ASSERT_TRUE(pocket.create_rectangle({-5, -5}, 10, 10));
  PartDefinition part{
      {{1, PartBoxPrimitive{0, {10, 10, 5}, {10, 10, 5}}},
       {2, PartSketch{pocket, SketchSupport::fixed_plane(
                                   FixedPlane{{10, 10, 10},
                                              {0, 0, 1},
                                              {1, 0, 0}})}},
       {3, PartBoundedCut{2, 1, 2}}}};
  const auto result = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result))
      << int(std::get<PartFailure>(result).reason);
  EXPECT_NEAR(std::get<PartBuild>(result).body.volume, 4000.0 - 200.0, 1e-3);
}

TEST(PartRebuild, FixedPlaneThroughCutGoesThroughTheBody) {
  Sketch hole;
  const auto center = hole.create_point({0, 0});
  ASSERT_TRUE(center);
  ASSERT_TRUE(hole.create_circle(*center, 2));
  PartDefinition part{
      {{1, PartBoxPrimitive{0, {10, 10, 5}, {10, 10, 5}}},
       {2, PartSketch{hole, SketchSupport::fixed_plane(
                                FixedPlane{{10, 10, 10},
                                           {0, 0, 1},
                                           {1, 0, 0}})}},
       {3, PartThroughCut{2, 1}}}};
  const auto result = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result))
      << int(std::get<PartFailure>(result).reason);
  const double removed = 3.14159265358979323846 * 4 * 10;
  EXPECT_NEAR(std::get<PartBuild>(result).body.volume, 4000.0 - removed, 1e-2);
}

TEST(PartRebuild, FixedPlaneExtrusionAfterABodyIsRejected) {
  Sketch rectangle;
  ASSERT_TRUE(rectangle.create_rectangle({-5, -5}, 10, 10));
  PartDefinition part{
      {{1, PartBoxPrimitive{0, {10, 10, 5}, {10, 10, 5}}},
       {2, PartSketch{rectangle, SketchSupport::fixed_plane(
                                     FixedPlane{{0, 0, 10},
                                                {0, 0, 1},
                                                {1, 0, 0}})}},
       {3, PartExtrusion{2, 5}}}};
  EXPECT_FALSE(valid_part_definition(part));
}


TEST(PartRebuild, ScriptBodyBecomesTheBaseBody) {
  PartDefinition part{
      {{1, PartScriptBody{"cube([10, 10, 10]);", 0}}}};
  const auto result = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result))
      << int(std::get<PartFailure>(result).reason);
  const auto& body = std::get<PartBuild>(result).body;
  EXPECT_NEAR(body.volume, 1000.0, 1e-6);
  EXPECT_NEAR(body.bounds[3], 10.0, 1e-6);
}

TEST(PartRebuild, ScriptBodySelectsTheRequestedSolid) {
  const std::string script =
      "cube([10, 10, 10]);\ntranslate([20, 0, 0]) cube([5, 5, 5]);\n";
  PartDefinition first{{{1, PartScriptBody{script, 0}}}};
  const auto first_result = rebuild_part(first);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(first_result));
  EXPECT_NEAR(std::get<PartBuild>(first_result).body.volume, 1000.0, 1e-6);
  PartDefinition second{{{1, PartScriptBody{script, 1}}}};
  const auto second_result = rebuild_part(second);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(second_result));
  EXPECT_NEAR(std::get<PartBuild>(second_result).body.volume, 125.0, 1e-6);
  PartDefinition missing{{{1, PartScriptBody{script, 2}}}};
  const auto missing_result = rebuild_part(missing);
  ASSERT_TRUE(std::holds_alternative<PartFailure>(missing_result));
  EXPECT_EQ(std::get<PartFailure>(missing_result).reason,
            PartError::kInvalidScript);
}

TEST(PartRebuild, ScriptBodyThenBoundedCut) {
  Sketch pocket;
  ASSERT_TRUE(pocket.create_rectangle({-5, -5}, 10, 10));
  PartDefinition part{
      {{1, PartScriptBody{"cube([20, 20, 10]);", 0}},
       {2, PartSketch{pocket, SketchSupport::body(1, BodyFace::kTop)}},
       {3, PartBoundedCut{2, 1, 2}}}};
  const auto result = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result))
      << int(std::get<PartFailure>(result).reason);
  EXPECT_NEAR(std::get<PartBuild>(result).body.volume, 4000.0 - 200.0, 1e-3);
}

TEST(PartRebuild, ScriptBodyStartsANewChainAfterABody) {
  PartDefinition part{
      {{1, PartBoxPrimitive{0, {5, 5, 5}, {5, 5, 5}}},
       {2, PartScriptBody{"cube([10, 10, 10]);", 0}}}};
  EXPECT_TRUE(valid_part_definition(part));
  const auto result = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result));
  EXPECT_EQ(std::get<PartBuild>(result).bodies.size(), std::size_t(2));
  EXPECT_NEAR(std::get<PartBuild>(result).body.volume, 2000.0, 1e-6);
}


TEST(PartRebuild, MultipleScriptBodiesAggregateIntoACompound) {
  const std::string script =
      "cube([10, 10, 10]);\ntranslate([20, 0, 0]) cube([5, 5, 5]);\n";
  PartDefinition part{
      {{1, PartScriptBody{script, 0}}, {2, PartScriptBody{script, 1}}}};
  const auto result = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result))
      << int(std::get<PartFailure>(result).reason);
  const auto& build = std::get<PartBuild>(result);
  ASSERT_EQ(build.bodies.size(), std::size_t(2));
  EXPECT_NEAR(build.bodies[0].volume, 1000.0, 1e-6);
  EXPECT_NEAR(build.bodies[1].volume, 125.0, 1e-6);
  EXPECT_NEAR(build.body.volume, 1125.0, 1e-6);
  EXPECT_NEAR(build.body.bounds[0], 0.0, 1e-6);
  EXPECT_NEAR(build.body.bounds[3], 25.0, 1e-6);
}

TEST(PartRebuild, LaterFeaturesOnlyChangeTheLastChain) {
  Sketch pocket;
  ASSERT_TRUE(pocket.create_rectangle({-5, -5}, 10, 10));
  PartDefinition part{
      {{1, PartScriptBody{"cube([10, 10, 10]);", 0}},
       {2, PartScriptBody{"cube([20, 20, 10]);", 0}},
       {3, PartSketch{pocket, SketchSupport::body(2, BodyFace::kTop)}},
       {4, PartBoundedCut{3, 2, 2}}}};
  const auto result = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result))
      << int(std::get<PartFailure>(result).reason);
  const auto& build = std::get<PartBuild>(result);
  ASSERT_EQ(build.bodies.size(), std::size_t(2));
  EXPECT_NEAR(build.bodies[0].volume, 1000.0, 1e-6);
  EXPECT_NEAR(build.bodies[1].volume, 4000.0 - 200.0, 1e-3);
  EXPECT_NEAR(build.body.volume, 1000.0 + 3800.0, 1e-3);
}

TEST(PartRebuild, MultiBodyAllowsCuttingAnEarlierChain) {
  Sketch pocket;
  ASSERT_TRUE(pocket.create_rectangle({-5, -5}, 10, 10));
  PartDefinition part{
      {{1, PartScriptBody{"cube([10, 10, 10]);", 0}},
       {2, PartScriptBody{"cube([20, 20, 10]);", 0}},
       {3, PartSketch{pocket, SketchSupport::body(1, BodyFace::kTop)}},
       {4, PartBoundedCut{3, 1, 2}}}};
  EXPECT_TRUE(valid_part_definition(part));
  const auto result = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result))
      << int(std::get<PartFailure>(result).reason);
  const auto& build = std::get<PartBuild>(result);
  ASSERT_EQ(build.bodies.size(), std::size_t(2));
  // Current tips are ordered by their feature: body 2 (untouched) comes before
  // the recut body 4.
  ASSERT_EQ(build.body_ids.size(), std::size_t(2));
  EXPECT_EQ(build.body_ids[0], 2u);
  EXPECT_EQ(build.body_ids[1], 4u);
  EXPECT_NEAR(build.bodies[0].volume, 4000.0, 1e-3);
  EXPECT_NEAR(build.bodies[1].volume, 1000.0 - 200.0, 1e-3);
}


TEST(PartRebuild, NewBodyExtrusionStartsASecondBody) {
  PartDefinition part{
      {{1, PartScriptBody{"cube([10, 10, 10]);", 0}},
       {2, PartSketch{rectangle(10, 10),
                      SketchSupport::fixed_plane(
                          FixedPlane{{0, 0, 20}, {0, 0, 1}, {1, 0, 0}})}},
       {3, PartExtrusion{2, 5, false, true}}}};
  EXPECT_TRUE(valid_part_definition(part));
  const auto result = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result))
      << int(std::get<PartFailure>(result).reason);
  const auto& build = std::get<PartBuild>(result);
  ASSERT_EQ(build.bodies.size(), std::size_t(2));
  EXPECT_NEAR(build.bodies[0].volume, 1000.0, 1e-6);
  EXPECT_NEAR(build.bodies[1].volume, 500.0, 1e-6);
  EXPECT_NEAR(build.body.volume, 1500.0, 1e-6);
}

TEST(PartRebuild, NormalExtrusionAfterABodyIsRejected) {
  PartDefinition part{
      {{1, PartScriptBody{"cube([10, 10, 10]);", 0}},
       {2, PartSketch{rectangle(10, 10),
                      SketchSupport::fixed_plane(
                          FixedPlane{{0, 0, 20}, {0, 0, 1}, {1, 0, 0}})}},
       {3, PartExtrusion{2, 5, false, false}}}};
  EXPECT_FALSE(valid_part_definition(part));
  const auto result = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartFailure>(result));
  EXPECT_EQ(std::get<PartFailure>(result).reason,
            PartError::kUnsupportedSequence);
}



TEST(PartRebuild, TaperedExtrusionBuildsTruncatedPyramid) {
  PartDefinition part{
      {{1, PartSketch{rectangle(20, 20, {-10, -10}),
                      SketchSupport::plane(SketchPlane::kXy)}},
       {2, PartExtrusion{1, 10, false, false, 0.5}}}};
  EXPECT_TRUE(valid_part_definition(part));
  const auto result = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result))
      << int(std::get<PartFailure>(result).reason);
  const auto& body = std::get<PartBuild>(result).body;
  EXPECT_NEAR(body.volume, 10.0 / 3.0 * (400.0 + 100.0 + 200.0), 1e-3);
  EXPECT_NEAR(body.bounds[0], -10.0, 1e-5);
  EXPECT_NEAR(body.bounds[1], -10.0, 1e-5);
  EXPECT_NEAR(body.bounds[2], 0.0, 1e-5);
  EXPECT_NEAR(body.bounds[3], 10.0, 1e-5);
  EXPECT_NEAR(body.bounds[4], 10.0, 1e-5);
  EXPECT_NEAR(body.bounds[5], 10.0, 1e-5);
}

TEST(PartRebuild, TaperedExtrusionCanBuildInward) {
  PartDefinition part{
      {{1, PartSketch{rectangle(20, 20, {-10, -10}),
                      SketchSupport::plane(SketchPlane::kXy)}},
       {2, PartExtrusion{1, 10, true, false, 0.5}}}};
  EXPECT_TRUE(valid_part_definition(part));
  const auto result = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result))
      << int(std::get<PartFailure>(result).reason);
  const auto& body = std::get<PartBuild>(result).body;
  EXPECT_NEAR(body.volume, 10.0 / 3.0 * (400.0 + 100.0 + 200.0), 1e-3);
  EXPECT_NEAR(body.bounds[2], -10.0, 1e-4);
  EXPECT_NEAR(body.bounds[5], 0.0, 1e-5);
}

TEST(PartRebuild, TaperedExtrusionStartsAnIndependentFrustumBody) {
  PartDefinition part{
      {{1, PartScriptBody{"cube([10, 10, 10]);", 0}},
       {2, PartSketch{rectangle(10, 10, {-5, -5}),
                      SketchSupport::fixed_plane(
                          FixedPlane{{0, 0, 20}, {0, 0, 1}, {1, 0, 0}})}},
       {3, PartExtrusion{2, 5, false, true, 0.5}}}};
  EXPECT_TRUE(valid_part_definition(part));
  const auto result = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result))
      << int(std::get<PartFailure>(result).reason);
  const auto& build = std::get<PartBuild>(result);
  ASSERT_EQ(build.bodies.size(), std::size_t(2));
  EXPECT_NEAR(build.bodies[0].volume, 1000.0, 1e-6);
  EXPECT_NEAR(build.bodies[1].volume, 5.0 / 3.0 * (100.0 + 25.0 + 50.0), 1e-3);
}

TEST(PartRebuild, TaperedExtrusionRejectsInvalidScaleAndHoles) {
  PartDefinition valid{
      {{1, PartSketch{rectangle(20, 20, {-10, -10}),
                      SketchSupport::plane(SketchPlane::kXy)}},
       {2, PartExtrusion{1, 10, false, false, 0.5}}}};
  ASSERT_TRUE(valid_part_definition(valid));
  auto& scale = std::get<PartExtrusion>(valid.features[1].operation).top_scale;
  for (const double bad : {0.0, -1.0, 101.0,
                           std::numeric_limits<double>::quiet_NaN()}) {
    scale = bad;
    EXPECT_FALSE(valid_part_definition(valid));
  }

  Sketch holed = rectangle(20, 20, {-10, -10});
  const auto center = holed.create_point({0, 0});
  ASSERT_TRUE(center);
  ASSERT_TRUE(holed.create_circle(*center, 4));
  PartDefinition with_hole{
      {{1, PartSketch{std::move(holed), SketchSupport::plane(SketchPlane::kXy)}},
       {2, PartExtrusion{1, 10, false, false, 0.5}}}};
  EXPECT_FALSE(valid_part_definition(with_hole));
}

TEST(PartRebuild, NewBodyExtrusionRejectsABodyFaceSupport) {
  PartDefinition part{
      {{1, PartScriptBody{"cube([10, 10, 10]);", 0}},
       {2, PartSketch{rectangle(5, 5),
                      SketchSupport::body(1, BodyFace::kTop)}},
       {3, PartExtrusion{2, 5, false, true}}}};
  EXPECT_FALSE(valid_part_definition(part));
}

TEST(PartRebuild, AiScriptImportBuildsAValidBody) {
  ModelSession session;
  ASSERT_TRUE(
      session.apply(ScriptImportTool{"cube([20, 20, 10]);", 0}).ok);
  const auto result = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result))
      << int(std::get<PartFailure>(result).reason);
  const auto& build = std::get<PartBuild>(result);
  EXPECT_NEAR(build.body.volume, 4000.0, 1e-6);
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S2", SketchSupportRef::body_face("S1", BodyFace::kTop)}).ok);
  ASSERT_TRUE(session.apply(AddRectangleTool{"S2", 0, 0, 5, 5}).ok);
  ASSERT_TRUE(session.apply(CutDepthTool{"S2", "C1", 2}).ok);
  const auto cut = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(cut));
  EXPECT_NEAR(std::get<PartBuild>(cut).body.volume, 4000.0 - 50.0, 1e-2);
}


TEST(PartRebuild, AiPatternCutBuildsTheWholeHoleGrid) {
  ModelSession session;
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  ASSERT_TRUE(session.apply(AddRectangleTool{"S1", -40, -30, 80, 60}).ok);
  ASSERT_TRUE(session.apply(ExtrudeTool{"S1", "B1", 20}).ok);
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "Holes", SketchSupportRef::body_face("B1", BodyFace::kTop)}).ok);
  ASSERT_TRUE(session.apply(AddCircleTool{"Holes", -20, -10, 4}).ok);
  const auto pattern =
      session.apply(SketchPatternTool{"Holes", 3, 2, 20, 20});
  ASSERT_TRUE(pattern.ok) << pattern.error;
  const auto cut = session.apply(CutThroughTool{pattern.name, "VentCut"});
  ASSERT_TRUE(cut.ok) << cut.error;
  const auto result = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result))
      << int(std::get<PartFailure>(result).reason);
  const auto& build = std::get<PartBuild>(result);
  const double expected =
      80.0 * 60.0 * 20.0 - 6.0 * std::numbers::pi_v<double> * 16.0 * 20.0;
  EXPECT_NEAR(build.body.volume, expected, 1.0);
  EXPECT_EQ(build.body_ids.size(), std::size_t(1));
}

TEST(PartRebuild, AiTextTargetsANamedBody) {
  const std::string script =
      "cube([40,30,20]); translate([50,0,0]) cube([40,30,20]);";
  ModelSession session;
  ASSERT_TRUE(session.apply(ScriptImportTool{script, 0, true, 2}).ok);
  const auto applied = session.apply(
      TextTool{"AIR", 6, 1, false, BodyFace::kFront, "S1"});
  ASSERT_TRUE(applied.ok) << applied.error;
  const auto glyphs = make_text_sketch("AIR", 6);
  ASSERT_TRUE(glyphs);
  const auto unit = extrude(*glyphs, 1.0, true);
  ASSERT_TRUE(std::holds_alternative<Extrusion>(unit));
  const double removed = std::get<Extrusion>(unit).volume;
  const auto result = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result))
      << int(std::get<PartFailure>(result).reason);
  const auto& build = std::get<PartBuild>(result);
  EXPECT_EQ(build.bodies.size(), std::size_t(2));
  EXPECT_NEAR(build.body.volume, 2.0 * 40.0 * 30.0 * 20.0 - removed, 1e-2);
  const auto cut = session.find(applied.name);
  ASSERT_TRUE(cut);
  EXPECT_NE(std::find(build.body_ids.begin(), build.body_ids.end(), *cut),
            build.body_ids.end());
}

TEST(PartRebuild, EraseFeatureRemovesTransitiveDependents) {
  const auto part = drilled_part();
  auto only_cut = part;
  ASSERT_TRUE(erase_feature(only_cut, 4));
  EXPECT_EQ(only_cut.features.size(), std::size_t(3));
  EXPECT_TRUE(valid_part_definition(only_cut));

  auto with_base = part;
  ASSERT_TRUE(erase_feature(with_base, 2));
  ASSERT_EQ(with_base.features.size(), std::size_t(1));
  EXPECT_EQ(with_base.features.front().id, 1u);

  auto base = part;
  ASSERT_TRUE(erase_feature(base, 1));
  EXPECT_TRUE(base.features.empty());

  auto missing = part;
  EXPECT_FALSE(erase_feature(missing, 99));
  EXPECT_EQ(missing, part);
}


TEST(PartRebuild, HelixSweepBuildsAVisibleBody) {
  PartDefinition part{{{1, PartHelixSweep{10.0, 12.0, 60.0, 8.0, 3.0, true}}}};
  const auto result = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result))
      << int(std::get<PartFailure>(result).reason);
  const auto& body = std::get<PartBuild>(result).body;
  const double turns = 60.0 / 12.0;
  const double length =
      turns * std::sqrt(std::pow(2.0 * std::numbers::pi * 10.0, 2.0) +
                        12.0 * 12.0);
  EXPECT_NEAR(body.volume, 8.0 * 3.0 * length, length);
  EXPECT_NEAR(body.bounds[2], -4.0, 0.6);
  EXPECT_NEAR(body.bounds[5], 64.0, 0.6);
  EXPECT_LE(body.bounds[3] - body.bounds[0], 29.0);
}


TEST(PartRebuild, ClearanceEnlargesCircularCuts) {
  auto part = drilled_part();
  const auto before = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(before));
  const double base_volume = std::get<PartBuild>(before).body.volume;
  part.clearance = 0.5;
  const auto after = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(after));
  const double expected =
      std::numbers::pi * (std::pow(6.5, 2) - std::pow(6.0, 2)) * 16.0;
  EXPECT_NEAR(base_volume - std::get<PartBuild>(after).body.volume, expected,
              expected * 0.01);
  part.clearance = -1;
  EXPECT_FALSE(valid_part_definition(part));
}

TEST(PartRebuild, RaisedTextEmbossAddsEveryGlyph) {
  auto text = make_text_sketch("AIR", 4);
  ASSERT_TRUE(text);
  const auto unit = extrude(*text, 1.0, true);
  ASSERT_TRUE(std::holds_alternative<Extrusion>(unit));
  const double added = std::get<Extrusion>(unit).volume;
  PartDefinition part{{{1, PartScriptBody{"cube([40, 20, 10]);", 0}},
                       {2, PartSketch{std::move(*text),
                                      SketchSupport::body(1, BodyFace::kTop)}},
                       {3, PartEmboss{2, 1, 1.0}}}};
  const auto result = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result))
      << int(std::get<PartFailure>(result).reason);
  EXPECT_NEAR(std::get<PartBuild>(result).body.volume,
              40.0 * 20.0 * 10.0 + added, 1e-2);
  EXPECT_GT(std::get<PartBuild>(result).body.bounds[5], 10.0);
}

TEST(PartRebuild, BooleanUnionAndCutOfTwoBodies) {
  PartDefinition part{{{1, PartScriptBody{"cube([10, 10, 10]);", 0}},
                       {2, PartScriptBody{
                              "translate([5, 0, 0]) cube([10, 10, 10]);", 0}},
                       {3, PartBoolean{1, 2, BooleanOperation::kUnion}}}};
  const auto union_result = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(union_result));
  EXPECT_NEAR(std::get<PartBuild>(union_result).body.volume, 1500.0, 1e-3);
  part.features.back().operation =
      PartBoolean{1, 2, BooleanOperation::kCut};
  const auto cut_result = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(cut_result));
  EXPECT_NEAR(std::get<PartBuild>(cut_result).body.volume, 500.0, 1e-3);
}

TEST(PartRebuild, HelixUsesASketchProfile) {
  Sketch profile;
  ASSERT_TRUE(profile.create_rectangle({-1, -1}, 2, 2));
  PartDefinition part{{{1, PartSketch{profile,
                                      SketchSupport::plane(SketchPlane::kXy)}},
                       {2, PartHelixSweep{10, 12, 60, 0, 0, true, 1}}}};
  const auto result = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result))
      << int(std::get<PartFailure>(result).reason);
  const double turns = 60.0 / 12.0;
  const double length =
      turns * std::sqrt(std::pow(2.0 * std::numbers::pi * 10.0, 2.0) +
                        12.0 * 12.0);
  const double expected = 4.0 * length;
  EXPECT_NEAR(std::get<PartBuild>(result).body.volume, expected,
              expected * 0.03);
}

TEST(PartRebuild, ParametricSketchPatternRebuildsFromCount) {
  Sketch source;
  ASSERT_TRUE(source.create_rectangle({3, -1}, 2, 2));
  std::vector<EntityId> seeds;
  for (const auto& [id, entity] : source.entities())
    if (std::holds_alternative<SketchLine>(entity)) seeds.push_back(id);
  ASSERT_FALSE(seeds.empty());
  PartSketchPattern pattern;
  pattern.source = 2;
  pattern.seeds = seeds;
  pattern.circular = true;
  pattern.count = 2;
  pattern.step_degrees = 180;
  PartDefinition part{{{1, PartScriptBody{"cube([20, 20, 10]);", 0}},
                       {2, PartSketch{source,
                                      SketchSupport::body(1, BodyFace::kTop)}},
                       {3, pattern},
                       {4, PartBoundedCut{3, 1, 1.0}}}};
  const auto two = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(two));
  const double two_volume = std::get<PartBuild>(two).body.volume;
  std::get<PartSketchPattern>(part.features[2].operation).count = 4;
  std::get<PartSketchPattern>(part.features[2].operation).step_degrees = 90;
  const auto four = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(four));
  EXPECT_LT(std::get<PartBuild>(four).body.volume, two_volume);
}

TEST(PartRebuild, ParametricMirrorRebuildsDerivedSketch) {
  Sketch source;
  ASSERT_TRUE(source.create_rectangle({2, -1}, 2, 2));
  std::vector<EntityId> seeds;
  for (const auto& [id, entity] : source.entities())
    if (std::holds_alternative<SketchLine>(entity)) seeds.push_back(id);
  PartDefinition part{{{1, PartScriptBody{"cube([30, 20, 10]);", 0}},
                       {2, PartSketch{source, SketchSupport::body(1, BodyFace::kTop)}},
                       {3, PartSketchMirror{2, seeds, false}},
                       {4, PartBoundedCut{3, 1, 1.0}}}};
  const auto built = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(built))
      << int(std::get<PartFailure>(built).reason);
  EXPECT_LT(std::get<PartBuild>(built).body.volume, 30.0 * 20.0 * 10.0);
}

TEST(PartRebuild, ParametricTextRebuildsFromHeight) {
  PartDefinition part{{{1, PartScriptBody{"cube([40, 20, 10]);", 0}},
                       {2, PartSketchText{1, "PASTA", 6}},
                       {3, PartBoundedCut{2, 1, 1.0}}}};
  const auto built = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(built));
  const double small = std::get<PartBuild>(built).body.volume;
  std::get<PartSketchText>(part.features[1].operation).height = 10;
  const auto larger = rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(larger));
  EXPECT_LT(std::get<PartBuild>(larger).body.volume, small);
}


TEST(PartRebuild, GearGeneratorBuildsAnInvoluteGearWithHubAndBore) {
  GearParameters parameters;
  const auto part = make_gear_part(parameters);
  ASSERT_TRUE(part);
  const auto result = rebuild_part(*part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result));
  const auto& body = std::get<PartBuild>(result).body;
  EXPECT_NEAR(body.bounds[0], -15.0, 0.05);
  EXPECT_NEAR(body.bounds[3], 15.0, 0.05);
  EXPECT_NEAR(body.bounds[2], 0.0, 1e-9);
  EXPECT_NEAR(body.bounds[5], 18.0, 1e-9);
  EXPECT_NEAR(body.bounds[3] - body.bounds[0], 30.0, 0.1);
  EXPECT_GT(body.volume, 0.0);
  BRepClass3d_SolidClassifier at_bore(body.shape, gp_Pnt(0, 0, 9), 1e-7);
  BRepClass3d_SolidClassifier at_hub(body.shape, gp_Pnt(8, 0, 9), 1e-7);
  BRepClass3d_SolidClassifier at_tooth(body.shape, gp_Pnt(13, 0, 9), 1e-7);
  BRepClass3d_SolidClassifier at_hub_top(body.shape, gp_Pnt(8, 0, 17), 1e-7);
  BRepClass3d_SolidClassifier at_web_top(body.shape, gp_Pnt(13, 0, 17), 1e-7);
  EXPECT_EQ(at_bore.State(), TopAbs_OUT);
  EXPECT_EQ(at_hub.State(), TopAbs_IN);
  EXPECT_EQ(at_tooth.State(), TopAbs_IN);
  EXPECT_EQ(at_hub_top.State(), TopAbs_IN);
  EXPECT_EQ(at_web_top.State(), TopAbs_OUT);
}

TEST(PartRebuild, GearGeneratorBuildsAnOddToothGear) {
  GearParameters parameters;
  parameters.teeth = 9;
  parameters.hub_diameter = 6.0;
  parameters.bore_diameter = 3.0;
  parameters.hub_protrusion = 2.0;
  const auto part = make_gear_part(parameters);
  ASSERT_TRUE(part);
  const auto result = rebuild_part(*part);
  ASSERT_TRUE(std::holds_alternative<PartBuild>(result));
  const auto& body = std::get<PartBuild>(result).body;
  EXPECT_NEAR(body.bounds[5], 18.0, 1e-9);
  EXPECT_GT(body.volume, 0.0);
  BRepClass3d_SolidClassifier bore_plus(body.shape, gp_Pnt(1.55, 0, 9), 1e-7);
  BRepClass3d_SolidClassifier bore_minus(body.shape, gp_Pnt(-1.55, 0, 9), 1e-7);
  EXPECT_EQ(bore_plus.State(), TopAbs_IN);
  EXPECT_EQ(bore_minus.State(), TopAbs_IN);
}

TEST(PartRebuild, ShellOpensTheTopAndRejectsInvalidThickness) {
  PartDefinition part{{{1, PartSketch{rectangle(20, 20), SketchSupport::plane(SketchPlane::kXy)}},
                       {2, PartExtrusion{1, 20}},
                       {3, PartShell{2, 2, BodyFace::kTop}}}};
  PartModel model;
  ASSERT_FALSE(model.update(part));
  ASSERT_NE(model.snapshot(), nullptr);
  EXPECT_NEAR(model.snapshot()->build.body.volume, 3392.0, 1e-2);
  const auto* previous = model.snapshot();
  auto& shell = std::get<PartShell>(part.features.back().operation);
  for (const double thickness :
       {0., -2., std::numeric_limits<double>::quiet_NaN(), 30.}) {
    shell.thickness = thickness;
    EXPECT_TRUE(model.update(part));
    EXPECT_EQ(model.snapshot(), previous);
  }
}

}  // namespace
}  // namespace sketchcad
