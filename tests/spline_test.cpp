#include "sketchcad/ai_provider.h"
#include "sketchcad/model_builder.h"
#include "sketchcad/project_io.h"
#include "sketchcad/sketch.h"
#include "sketchcad/sketch_profile.h"
#include "sketchcad/spline.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <string>
#include <vector>

namespace sketchcad {
namespace {

std::vector<Position> circle_points(double radius, int count) {
  std::vector<Position> points;
  points.reserve(count);
  for (int i = 0; i < count; ++i) {
    const double angle = 2.0 * std::numbers::pi * i / count;
    points.push_back({radius * std::cos(angle), radius * std::sin(angle)});
  }
  return points;
}

const PartSketch& first_sketch(const PartDefinition& definition) {
  return std::get<PartSketch>(definition.features.front().operation);
}

TEST(Spline, CreatesOpenAndClosedWithSharedPoints) {
  Sketch sketch;
  const std::vector<Position> open_points{{0, 0}, {10, 0}, {10, 10}};
  const auto open = sketch.create_spline(open_points, false);
  ASSERT_TRUE(open);
  const auto open_spline = std::get<SketchSpline>(*sketch.entity(*open));
  ASSERT_EQ(open_spline.points.size(), 3u);
  EXPECT_FALSE(open_spline.closed);
  EXPECT_FALSE(open_spline.construction);
  for (EntityId point : open_spline.points)
    EXPECT_TRUE(std::holds_alternative<SketchPoint>(*sketch.entity(point)));

  // A repeated closing vertex is accepted and normalised away.
  const std::vector<Position> closed_points{{0, 0}, {10, 0}, {10, 10}, {0, 0}};
  const auto closed = sketch.create_spline(closed_points, true);
  ASSERT_TRUE(closed);
  const auto closed_spline = std::get<SketchSpline>(*sketch.entity(*closed));
  EXPECT_TRUE(closed_spline.closed);
  EXPECT_EQ(closed_spline.points.size(), 3u);

  const auto construction = sketch.create_spline(open_points, true, true);
  ASSERT_TRUE(construction);
  const auto constructed = std::get<SketchSpline>(*sketch.entity(*construction));
  EXPECT_TRUE(constructed.construction);
}

TEST(Spline, RejectsInvalidInputWithoutChangingSketch) {
  Sketch sketch;
  const Sketch before = sketch;
  const std::vector<Position> two{{0, 0}, {1, 1}};
  const std::vector<Position> coincident{{0, 0}, {0, 0}, {1, 1}};
  const std::vector<Position> not_finite{{0, 0}, {std::nan(""), 1}};
  const std::vector<Position> closed_two{{0, 0}, {1, 1}};
  std::vector<Position> too_many;
  for (std::size_t i = 0; i <= kSplineMaxPoints; ++i)
    too_many.push_back({static_cast<double>(i), 0});

  EXPECT_FALSE(sketch.create_spline(closed_two, true));
  EXPECT_FALSE(sketch.create_spline(two, true));
  EXPECT_FALSE(sketch.create_spline(coincident, false));
  EXPECT_FALSE(sketch.create_spline(not_finite, false));
  EXPECT_FALSE(sketch.create_spline(too_many, false));
  EXPECT_EQ(sketch, before);
}

TEST(Spline, EraseProtectsReferencedVertices) {
  Sketch sketch;
  const std::vector<Position> positions{{0, 0}, {10, 0}, {10, 10}};
  const auto id = *sketch.create_spline(positions, true);
  const auto spline = std::get<SketchSpline>(*sketch.entity(id));
  EXPECT_FALSE(sketch.erase(spline.points.front()));
  EXPECT_TRUE(sketch.erase(id));
  EXPECT_FALSE(sketch.entity(id));
  EXPECT_TRUE(sketch.erase(spline.points.front()));
}

TEST(Spline, SnapshotRoundTripPreservesOrderAndClosedFlag) {
  Sketch sketch;
  const std::vector<Position> positions{{0, 0}, {10, 0}, {12, 8}, {2, 7}};
  const auto id = *sketch.create_spline(positions, true);
  const auto snapshot = sketch.snapshot();
  const auto restored = Sketch::from_snapshot(snapshot);
  ASSERT_TRUE(restored);
  EXPECT_EQ(*restored, sketch);
  const auto spline = std::get<SketchSpline>(*restored->entity(id));
  EXPECT_TRUE(spline.closed);
  ASSERT_EQ(spline.points.size(), 4u);

  auto broken = snapshot;
  std::get<SketchSpline>(broken.entities.back()).points.front() = 999;
  EXPECT_FALSE(Sketch::from_snapshot(broken));
}

TEST(SplineProfiles, ClosedSplineIsOneExtrudeReadyFace) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_spline(circle_points(10, 8), true));
  const auto profile = analyze_profiles(sketch);
  ASSERT_TRUE(profile.ready_for_extrude());
  ASSERT_EQ(profile.faces.size(), 1u);
  EXPECT_TRUE(profile.faces[0].holes.empty());
  EXPECT_NEAR(profile.faces[0].area, std::numbers::pi * 100.0,
              0.01 * std::numbers::pi * 100.0);
}

TEST(SplineProfiles, OpenSplineReportsTwoOpenEndpoints) {
  Sketch sketch;
  const std::vector<Position> positions{{0, 0}, {10, 2}, {20, 0}, {30, 6}};
  ASSERT_TRUE(sketch.create_spline(positions, false));
  const auto profile = analyze_profiles(sketch);
  EXPECT_FALSE(profile.ready_for_extrude());
  EXPECT_TRUE(profile.faces.empty());
  EXPECT_EQ(profile.open_endpoints.size(), 2u);
}

TEST(SplineProfiles, ClosedSplineInsideSplineBecomesHole) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_spline(circle_points(20, 12), true));
  ASSERT_TRUE(sketch.create_spline(circle_points(5, 8), true));
  const auto profile = analyze_profiles(sketch);
  ASSERT_TRUE(profile.ready_for_extrude());
  ASSERT_EQ(profile.faces.size(), 1u);
  ASSERT_EQ(profile.faces[0].holes.size(), 1u);
  EXPECT_NEAR(profile.faces[0].area, std::numbers::pi * (400.0 - 25.0),
              0.01 * std::numbers::pi * 400.0);
}

TEST(SplinePersistence, RoundTripsSplineEntity) {
  Sketch sketch;
  const auto id = *sketch.create_spline(circle_points(12, 9), true);
  const auto bytes = encode_project({sketch, 7});
  ASSERT_TRUE(bytes);
  const auto decoded = decode_project(*bytes);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  const auto& restored = std::get<ProjectData>(decoded);
  EXPECT_EQ(restored.revision, 7u);
  EXPECT_TRUE(restored.sketch == sketch);
  const auto spline = std::get<SketchSpline>(*restored.sketch.entity(id));
  EXPECT_TRUE(spline.closed);
  EXPECT_EQ(spline.points.size(), 9u);
}

TEST(SplinePersistence, RejectsMalformedSplineRecord) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_spline(circle_points(12, 6), true));
  const auto bytes = encode_project({sketch, 0});
  ASSERT_TRUE(bytes);
  auto broken = *bytes;
  const auto at = broken.find("\"closed\":true");
  ASSERT_NE(at, std::string::npos);
  broken.replace(at, std::string("\"closed\":true").size(), "\"closed\":1");
  EXPECT_TRUE(std::holds_alternative<ProjectError>(decode_project(broken)));
}

TEST(SplineTool, SchemaAndParserAcceptSpline) {
  bool found = false;
  for (const auto& definition : tool_definitions()) {
    if (definition.name != "sketch_spline") continue;
    found = true;
    EXPECT_NE(definition.parameters_json.find("\"points\""), std::string::npos);
    EXPECT_NE(definition.parameters_json.find("\"closed\""), std::string::npos);
  }
  EXPECT_TRUE(found);

  const auto closed = parse_tool_call(
      "sketch_spline",
      R"({"sketch":"S1","points":[[0,0],[10,0],[12,8]],"closed":true})");
  ASSERT_TRUE(closed.ok) << closed.error;
  const auto* spline = std::get_if<AddSplineTool>(&*closed.tool);
  ASSERT_TRUE(spline);
  EXPECT_EQ(spline->sketch, "S1");
  EXPECT_TRUE(spline->closed);
  ASSERT_EQ(spline->points.size(), 3u);
  EXPECT_DOUBLE_EQ(spline->points[1][0], 10.0);

  const auto open = parse_tool_call(
      "sketch_spline", R"({"sketch":"S1","points":[[0,0],[10,0]]})");
  ASSERT_TRUE(open.ok) << open.error;
  const auto* open_spline = std::get_if<AddSplineTool>(&*open.tool);
  ASSERT_TRUE(open_spline);
  EXPECT_FALSE(open_spline->closed);

  EXPECT_FALSE(parse_tool_call(
                   "sketch_spline", R"({"sketch":"S1","points":[[0,0]]})")
                   .ok);
  EXPECT_FALSE(parse_tool_call(
                   "sketch_spline",
                   R"({"sketch":"S1","points":[[0,0],[1,1]],"closed":true})")
                   .ok);
  EXPECT_FALSE(parse_tool_call(
                   "sketch_spline",
                   R"({"sketch":"S1","points":[[0,0],[1,"x"]]})")
                   .ok);
}

TEST(SplineTool, ModelSessionAddsSplineAndRollsBackInvalidInput) {
  ModelSession session;
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  const std::vector<std::array<double, 2>> points{
      {0, 0}, {40, 0}, {44, 18}, {20, 30}, {-4, 18}};
  ASSERT_TRUE(session.apply(AddSplineTool{"S1", points, true}).ok);
  const auto& sketch = first_sketch(session.definition()).sketch;
  EXPECT_EQ(sketch.entities().size(), points.size() + 1);
  EXPECT_TRUE(analyze_profiles(sketch).ready_for_extrude());
  ASSERT_EQ(session.observe().sketches.size(), 1u);
  EXPECT_TRUE(session.observe().sketches[0].profile_ready);

  const auto features_before = session.definition().features.size();
  EXPECT_FALSE(session.apply(AddSplineTool{"S1", {{0, 0}, {1, 1}}, true}).ok);
  EXPECT_FALSE(session.apply(AddSplineTool{"S1", {{0, 0}, {0, 0}}, false}).ok);
  EXPECT_EQ(session.definition().features.size(), features_before);
  EXPECT_EQ(first_sketch(session.definition()).sketch, sketch);
}

TEST(SplineTool, SchemaDeclaresSplineKindAndName) {
  EXPECT_EQ(model_tool_name(ModelToolKind::kAddSpline), "sketch_spline");
  bool found = false;
  for (const auto& entry : model_tool_schema()) {
    if (entry.name != "sketch_spline") continue;
    found = true;
    EXPECT_NE(std::find(entry.required_arguments.begin(),
                        entry.required_arguments.end(), "sketch"),
              entry.required_arguments.end());
    EXPECT_NE(std::find(entry.required_arguments.begin(),
                        entry.required_arguments.end(), "points"),
              entry.required_arguments.end());
  }
  EXPECT_TRUE(found);
}


TEST(SplineGeometryMath, UnevenPointSpacingDoesNotOvershoot) {
  Sketch sketch;
  const std::vector<Position> points{{0, 0}, {10, 0}, {11, 0}, {20, 0}};
  ASSERT_TRUE(sketch.create_spline(points, false));
  const EntityId id = sketch.entities().rbegin()->first;
  const auto spline = std::get<SketchSpline>(*sketch.entity(id));
  const auto chords = tessellate_spline(sketch, spline);
  ASSERT_GE(chords.size(), 2u);
  for (const Position& p : chords) {
    EXPECT_GE(p.x, -1e-9);
    EXPECT_LE(p.x, 20.0 + 1e-9);
    EXPECT_NEAR(p.y, 0.0, 1e-9);
  }
}


TEST(Spline, InsertPointAddsAVertexOnTheCurve) {
  Sketch sketch;
  const auto id = *sketch.create_spline(
      std::vector<Position>{{0, 0}, {10, 0}, {10, 10}, {0, 10}}, true);
  const auto spline = std::get<SketchSpline>(*sketch.entity(id));
  const auto hit = nearest_spline_point(sketch, spline, {10, 5}, 10.0);
  ASSERT_TRUE(hit);
  const std::size_t before = spline.points.size();
  ASSERT_TRUE(sketch.insert_spline_point(id, hit->segment, hit->t));
  const auto updated = std::get<SketchSpline>(*sketch.entity(id));
  EXPECT_EQ(updated.points.size(), before + 1);
  EXPECT_TRUE(updated.closed);
  EXPECT_TRUE(analyze_profiles(sketch).ready_for_extrude());
  const Position inserted =
      std::get<SketchPoint>(*sketch.entity(updated.points[hit->segment + 1]))
          .position;
  EXPECT_NEAR(inserted.x, hit->position.x, 1e-9);
  EXPECT_NEAR(inserted.y, hit->position.y, 1e-9);
}

TEST(Spline, InsertPointRejectsSegmentEnds) {
  Sketch sketch;
  const auto id = *sketch.create_spline(
      std::vector<Position>{{0, 0}, {10, 0}, {10, 10}}, false);
  EXPECT_FALSE(sketch.insert_spline_point(id, 0, 0.0));
  EXPECT_FALSE(sketch.insert_spline_point(id, 0, 1.0));
  EXPECT_FALSE(sketch.insert_spline_point(id, 9, 0.5));
}

}  // namespace
}  // namespace sketchcad
