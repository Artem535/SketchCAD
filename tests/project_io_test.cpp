#include "sketchcad/project_io.h"
#include "sketchcad/gear_generator.h"

#include <gtest/gtest.h>

#include <cmath>
#include <fstream>
#include <limits>
#include <locale>
#include <numbers>

#include "sketchcad/solver.h"
using namespace sketchcad;
namespace {
const std::string empty =
    R"({"format":"SketchCAD","version":1,"units":"mm","revision":"0","next_id":"1","entities":[],"constraints":[]})";
std::string changed(std::string s, std::string_view a, std::string_view b) {
  s.replace(s.find(a), a.size(), b);
  return s;
}
}  // namespace
TEST(ProjectIo, EmptyAndFutureFixture) {
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decode_project(empty)));
  EXPECT_EQ(std::get<ProjectError>(decode_project(
                changed(empty, "\"version\":1", "\"version\":9"))),
            ProjectError::kUnsupportedVersion);
}
TEST(ProjectIo, RoundTripEveryPersistentField) {
  Sketch s;
  const auto a = *s.create_point({0, 0}, true), b = *s.create_point({10, 0});
  const auto c = *s.create_point({0, 0}), d = *s.create_point({0, 10});
  const auto e = *s.create_point({0, 20}), f = *s.create_point({10, 20});
  const auto l = *s.create_line(a, b, true), v = *s.create_line(c, d),
             parallel = *s.create_line(e, f);
  const auto center = *s.create_point({0, 5});
  const auto circle = *s.create_circle(center, 5);
  const auto inner = *s.create_circle(*s.create_point({0, 7}), 3, true);
  s.create_arc(*s.create_point({50, 50}), 3, 0.2, 1.5, true);
  using K = ConstraintKind;
  ASSERT_TRUE(s.add_constraint(K::kCoincident, a, c));
  ASSERT_TRUE(s.add_constraint(K::kHorizontal, l));
  ASSERT_TRUE(s.add_constraint(K::kVertical, v));
  ASSERT_TRUE(s.add_constraint(K::kParallel, l, parallel));
  ASSERT_TRUE(s.add_constraint(K::kPerpendicular, l, v));
  ASSERT_TRUE(s.add_constraint(K::kTangent, l, circle));
  ASSERT_TRUE(s.add_constraint(K::kTangent, circle, inner));
  ASSERT_TRUE(s.add_constraint(K::kEqual, l, v));
  ASSERT_TRUE(s.add_constraint(K::kFix, *s.create_point({72, 83})));
  ASSERT_TRUE(s.add_constraint(K::kOnCurve, c, l));
  const auto length = *s.add_dimension(K::kLength, l, 0, 10);
  ASSERT_TRUE(
      s.set_dimension_placement(length, DimensionPlacement{5, 0.25, 0}));
  ASSERT_TRUE(s.add_dimension(K::kDistance, a, b, 10, true));
  ASSERT_TRUE(s.add_dimension(K::kDistance, *s.create_point({0, -4}), l, 4));
  const auto angle = *s.add_dimension(K::kAngle, l, v, std::numbers::pi / 2);
  ASSERT_TRUE(s.set_dimension_placement(angle, DimensionPlacement{8, 0.5, 0}));
  const auto radius = *s.add_dimension(K::kRadius, circle, 0, 5, true);
  ASSERT_TRUE(
      s.set_dimension_placement(radius, DimensionPlacement{10, 0.5, 1.2}));
  const auto erased = *s.create_point({100, 100});
  s.erase(erased);
  ASSERT_EQ(check_constraints(s).status, SolveStatus::kSolved);
  const auto bytes = encode_project({s, 42});
  ASSERT_TRUE(bytes);
  const auto decoded = decode_project(*bytes);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  auto result = std::get<ProjectData>(decoded);
  EXPECT_EQ(result.revision, 42u);
  EXPECT_TRUE(result.sketch == s);
  EXPECT_EQ(result.sketch.snapshot().next_id, erased + 1);
  EXPECT_EQ(*result.sketch.create_point({0, 0}), erased + 1);
}
TEST(ProjectIo, RejectsMalformedAndWrongTypes) {
  const std::vector<std::string> invalid = {
      "{}",
      "null",
      empty + "x",
      empty.substr(0, empty.size() - 1),
      changed(empty, "\"version\":1", "\"version\":1,\"version\":1"),
      changed(empty, "\"version\":1", "\"version\":true"),
      changed(empty, "\"version\":1", "\"version\":1.0"),
      changed(empty, "\"next_id\":\"1\"", "\"next_id\":1"),
      changed(empty, "\"next_id\":\"1\"", "\"next_id\":\"01\""),
      changed(empty, "\"next_id\":\"1\"",
              "\"next_id\":\"18446744073709551616\""),
      changed(empty, "\"revision\":\"0\"",
              "\"revision\":\"18446744073709551615\""),
      changed(empty, "\"units\":\"mm\"", "\"units\":\"in\""),
      changed(empty, "\"units\":\"mm\"", "\"units\":\"mm\",\"extra\":1")};
  for (const auto& bytes : invalid)
    EXPECT_TRUE(std::holds_alternative<ProjectError>(decode_project(bytes)))
        << bytes;
}
TEST(ProjectIo, PreservesLargeAndExhaustedIds) {
  SketchSnapshot snap;
  snap.entities = {
      SketchPoint{9007199254740993ULL, {1.2345678901234567, -4.3}, true}};
  snap.next_id = 0;
  auto s = Sketch::from_snapshot(snap);
  ASSERT_TRUE(s);
  auto bytes = encode_project({*s, 9007199254740993ULL});
  ASSERT_TRUE(bytes);
  auto decoded = decode_project(*bytes);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  auto result = std::get<ProjectData>(decoded);
  EXPECT_TRUE(result.sketch == *s);
  EXPECT_FALSE(result.sketch.create_point({0, 0}));
}
TEST(ProjectIo, EnforcesLimitsAndDoesNotRepairConstraints) {
  EXPECT_EQ(std::get<ProjectError>(
                decode_project(std::string(kProjectMaxBytes + 1, ' '))),
            ProjectError::kTooLarge);
  EXPECT_TRUE(std::holds_alternative<ProjectError>(
      decode_project(std::string(100, '[') + std::string(100, ']'))));
  Sketch s;
  auto a = *s.create_point({0, 0}), b = *s.create_point({10, 1});
  auto l = *s.create_line(a, b);
  s.add_constraint(ConstraintKind::kHorizontal, l);
  EXPECT_FALSE(encode_project({s, 0}));
}

TEST(ProjectIo, RejectsMissingNullableAndInvalidGeometry) {
  Sketch s;
  const auto a = *s.create_point({0, 0}), b = *s.create_point({10, 0});
  const auto l = *s.create_line(a, b);
  s.add_dimension(ConstraintKind::kLength, l, 0, 10);
  auto bytes = encode_project({s, 0});
  ASSERT_TRUE(bytes);
  const std::vector<std::string> bad = {
      changed(*bytes, ",\"placement\":null", ""),
      changed(*bytes, "\"placement\":null", "\"placement\":{}"),
      changed(*bytes, "\"construction\":false", "\"construction\":0"),
      changed(*bytes, "\"end\":\"2\"", "\"end\":\"999\""),
      changed(*bytes, "\"id\":\"2\"", "\"id\":\"1\""),
      changed(*bytes, "\"kind\":\"point\"", "\"kind\":\"unknown\""),
      changed(*bytes, "\"reference\":false", "\"reference\":1"),
      changed(*bytes, "\"value\":10.0", "\"value\":20.0")};
  for (const auto& value : bad)
    EXPECT_TRUE(std::holds_alternative<ProjectError>(decode_project(value)))
        << value;
}
TEST(ProjectIo, FilletFeatureRoundTrip) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 20, 20));
  PartDefinition part{{{1, PartSketch{sketch, SketchSupport::plane(SketchPlane::kXy)}},
                       {2, PartExtrusion{1, 20}}, {3, PartFilletAllEdges{2, 2}}}};
  const auto encoded = encode_project(ProjectData{sketch, 0, 20, part, 4});
  ASSERT_TRUE(encoded);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, SelectedEdgeFilletRoundTrip) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 20, 20));
  PartDefinition part{{{1, PartSketch{sketch, SketchSupport::plane(SketchPlane::kXy)}},
                       {2, PartExtrusion{1, 20}},
                       {3, PartFilletEdges{2, 2, {{0, 0, 0, 0, 0, 1}}}}}};
  const auto encoded = encode_project(ProjectData{sketch, 0, 20, part, 4});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":7"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, MixedFilletsRoundTripAtVersionSeven) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 20, 20));
  PartDefinition part{{{1, PartSketch{sketch, SketchSupport::plane(SketchPlane::kXy)}},
                       {2, PartExtrusion{1, 20}}, {3, PartFilletAllEdges{2, 1}},
                       {4, PartFilletEdges{3, 2, {{0, 0, 0, 0, 0, 1}}}}}};
  const auto encoded = encode_project(ProjectData{sketch, 0, 20, part, 5});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":7"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, RejectsSelectedEdgeFilletViolations) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 20, 20));
  PartDefinition part{{{1, PartSketch{sketch, SketchSupport::plane(SketchPlane::kXy)}},
                       {2, PartExtrusion{1, 20}},
                       {3, PartFilletEdges{2, 2, {{0, 0, 0, 0, 0, 1}}}}}};
  const auto encoded = encode_project(ProjectData{sketch, 0, 20, part, 4});
  ASSERT_TRUE(encoded);
  const std::vector<std::string> bad = {
      changed(*encoded, "\"version\":7", "\"version\":6"),
      changed(*encoded, "[[0,0,0,0,0,1]]", "[]"),
      changed(*encoded, "[[0,0,0,0,0,1]]", "[[0,0,0,0,0]]"),
      changed(*encoded, "[[0,0,0,0,0,1]]", "[[0,0,0,0,0,1,2]]"),
      changed(*encoded, "[[0,0,0,0,0,1]]", "[[0,0,0,0,0,\"x\"]]"),
      changed(*encoded, "[[0,0,0,0,0,1]]", "[[0,0,0,0,0,1e999]]")};
  for (const auto& value : bad)
    EXPECT_TRUE(std::holds_alternative<ProjectError>(decode_project(value)))
        << value;
}

TEST(ProjectIo, ChamferFeaturesRoundTripAtVersionThirtyFour) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 20, 20));
  PartDefinition part{{{1, PartSketch{sketch, SketchSupport::plane(SketchPlane::kXy)}},
                       {2, PartExtrusion{1, 20}},
                       {3, PartChamferAllEdges{2, 2}},
                       {4, PartChamferEdges{3, 1, {{0, 0, 0, 0, 0, 1}}}}}};
  const auto encoded = encode_project(ProjectData{sketch, 0, 20, part, 5});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":34"), std::string::npos);
  EXPECT_NE(encoded->find("\"chamfer_all\""), std::string::npos);
  EXPECT_NE(encoded->find("\"chamfer_edges\""), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, ShellRoundTripAtVersionThirtyFive) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 20, 20));
  PartDefinition part{{{1, PartSketch{sketch, SketchSupport::plane(SketchPlane::kXy)}},
                       {2, PartExtrusion{1, 20}},
                       {3, PartShell{2, 2, BodyFace::kTop}}}};
  const auto encoded = encode_project(ProjectData{sketch, 0, 20, part, 4});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":35"), std::string::npos);
  EXPECT_NE(encoded->find("\"shell\""), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
  const auto old =
      changed(*encoded, "\"version\":35", "\"version\":34");
  EXPECT_TRUE(std::holds_alternative<ProjectError>(decode_project(old)));
}

TEST(ProjectIo, BodyArrayRoundTripAtVersionThirtySix) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 20, 20));
  PartDefinition part{{{1, PartSketch{sketch, SketchSupport::plane(SketchPlane::kXy)}},
                       {2, PartExtrusion{1, 20}},
                       {3, PartBodyMirror{2, PrimitiveAxis::kX}},
                       {4, PartBodyPattern{3, 2, 1, 20, 0}}}};
  const auto encoded = encode_project(ProjectData{sketch, 0, 20, part, 5});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":36"), std::string::npos);
  EXPECT_NE(encoded->find("body_mirror"), std::string::npos);
  EXPECT_NE(encoded->find("body_pattern"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
  const auto old = changed(*encoded, "\"version\":36", "\"version\":35");
  EXPECT_TRUE(std::holds_alternative<ProjectError>(decode_project(old)));
}

TEST(ProjectIo, FaceSupportedSketchRoundTripAtVersionThirtySeven) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 20, 20));
  const FaceReference reference{0.5, 0.5, 1.0, 0.0, 0.0, 1.0, 1.0, 0.0, 0.0};
  PartDefinition part{
      {{1, PartSketch{sketch, SketchSupport::plane(SketchPlane::kXy)}},
       {2, PartExtrusion{1, 20}},
       {3, PartSketch{Sketch{}, SketchSupport::face_plane(2, reference, 0.0)}}}};
  const auto encoded = encode_project(ProjectData{sketch, 0, 20, part, 4});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":37"), std::string::npos);
  EXPECT_NE(encoded->find("\"kind\":\"face\""), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
  const auto old = changed(*encoded, "\"version\":37", "\"version\":36");
  EXPECT_TRUE(std::holds_alternative<ProjectError>(decode_project(old)));
}

TEST(ProjectIo, RejectsChamferViolationsAndOldVersions) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 20, 20));
  PartDefinition part{{{1, PartSketch{sketch, SketchSupport::plane(SketchPlane::kXy)}},
                       {2, PartExtrusion{1, 20}},
                       {3, PartChamferEdges{2, 2, {{0, 0, 0, 0, 0, 1}}}}}};
  const auto encoded = encode_project(ProjectData{sketch, 0, 20, part, 4});
  ASSERT_TRUE(encoded);
  const std::vector<std::string> bad = {
      changed(*encoded, "\"version\":34", "\"version\":33"),
      changed(*encoded, "[[0,0,0,0,0,1]]", "[]"),
      changed(*encoded, "[[0,0,0,0,0,1]]", "[[0,0,0,0,0]]"),
      changed(*encoded, "[[0,0,0,0,0,1]]", "[[0,0,0,0,0,1,2]]"),
      changed(*encoded, "[[0,0,0,0,0,1]]", "[[0,0,0,0,0,\"x\"]]"),
      changed(*encoded, "[[0,0,0,0,0,1]]", "[[0,0,0,0,0,1e999]]")};
  for (const auto& value : bad)
    EXPECT_TRUE(std::holds_alternative<ProjectError>(decode_project(value)))
        << value;
}

TEST(ProjectIo, BoundedCutRoundTripAtVersionEight) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 20, 20));
  Sketch top;
  const auto center = top.create_point({0, 0});
  ASSERT_TRUE(center);
  ASSERT_TRUE(top.create_circle(*center, 3));
  PartDefinition part{{{1, PartSketch{sketch, SketchSupport::plane(SketchPlane::kXy)}},
                       {2, PartExtrusion{1, 20}},
                       {3, PartSketch{top, SketchSupport::body(2, BodyFace::kTop)}},
                       {4, PartBoundedCut{3, 2, 1.5}},
                       {5, PartFilletAllEdges{4, 1}}}};
  const auto encoded = encode_project(ProjectData{sketch, 0, 20, part, 6});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":8"), std::string::npos);
  EXPECT_NE(encoded->find("\"kind\":\"cut_depth\""), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, RejectsBoundedCutViolations) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 20, 20));
  Sketch top;
  const auto center = top.create_point({0, 0});
  ASSERT_TRUE(center);
  ASSERT_TRUE(top.create_circle(*center, 3));
  PartDefinition part{{{1, PartSketch{sketch, SketchSupport::plane(SketchPlane::kXy)}},
                       {2, PartExtrusion{1, 20}},
                       {3, PartSketch{top, SketchSupport::body(2, BodyFace::kTop)}},
                       {4, PartBoundedCut{3, 2, 1.5}}}};
  const auto encoded = encode_project(ProjectData{sketch, 0, 20, part, 5});
  ASSERT_TRUE(encoded);
  const std::vector<std::string> bad = {
      changed(*encoded, "\"version\":8", "\"version\":7"),
      changed(*encoded, "\"depth\":1.5", "\"depth\":0"),
      changed(*encoded, "\"depth\":1.5", "\"depth\":-1"),
      changed(*encoded, "\"depth\":1.5", "\"depth\":\"x\""),
      changed(*encoded, "\"depth\":1.5", "\"depth\":1e999"),
      changed(*encoded, ",\"depth\":1.5", "")};
  for (const auto& value : bad)
    EXPECT_TRUE(std::holds_alternative<ProjectError>(decode_project(value)))
        << value;
}

TEST(ProjectIo, RecordAndByteBoundaries) {
  std::string bytes = empty;
  bytes.insert(bytes.size() - 1,
               std::string(kProjectMaxBytes - empty.size(), ' '));
  ASSERT_EQ(bytes.size(), kProjectMaxBytes);
  EXPECT_TRUE(std::holds_alternative<ProjectData>(decode_project(bytes)));
  std::string records;
  for (std::size_t i = 0; i <= kProjectMaxRecords; ++i) {
    if (i) records += ',';
    records += "{\"id\":\"" + std::to_string(i + 1) +
               "\",\"kind\":\"point\",\"construction\":false,\"x\":0,\"y\":0}";
  }
  auto large = changed(empty, "\"next_id\":\"1\"", "\"next_id\":\"300000\"");
  large = changed(large, "\"entities\":[]", "\"entities\":[" + records + "]");
  auto result = decode_project(large);
  ASSERT_TRUE(std::holds_alternative<ProjectError>(result));
  EXPECT_EQ(std::get<ProjectError>(result), ProjectError::kTooLarge);
}

TEST(ProjectIo, OpensCommittedFixturesUnderCommaLocale) {
  struct Comma : std::numpunct<char> {
    char do_decimal_point() const override { return ','; }
  };
  struct Restore {
    std::locale saved = std::locale();
    ~Restore() { std::locale::global(saved); }
  } restore;
  std::locale::global(std::locale(std::locale::classic(), new Comma));
  std::ifstream file(std::string(PROJECT_FIXTURE_DIR) +
                     "/project-v1.sketchcad");
  ASSERT_TRUE(file.good());
  const std::string bytes((std::istreambuf_iterator<char>(file)), {});
  auto result = decode_project(bytes);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(result));
  auto data = std::get<ProjectData>(result);
  EXPECT_EQ(data.revision, 42u);
  EXPECT_EQ(
      std::get<SketchPoint>(*data.sketch.entity(9007199254740993ULL)).position,
      (Position{1.25, -2.5}));
  auto encoded = encode_project(data);
  ASSERT_TRUE(encoded);
  EXPECT_TRUE(std::holds_alternative<ProjectData>(decode_project(*encoded)));
  std::ifstream future(std::string(PROJECT_FIXTURE_DIR) +
                       "/project-future.sketchcad");
  const std::string newer((std::istreambuf_iterator<char>(future)), {});
  EXPECT_EQ(std::get<ProjectError>(decode_project(newer)),
            ProjectError::kUnsupportedVersion);
}

TEST(ProjectIo, RejectsSideBeforeNarrowing) {
  Sketch s;
  const auto a = *s.create_point({0, 0}), b = *s.create_point({10, 0});
  const auto l = *s.create_line(a, b);
  s.add_dimension(ConstraintKind::kLength, l, 0, 10);
  const auto bytes = encode_project({s, 0});
  ASSERT_TRUE(bytes);
  for (const std::string side : {"4294967297", "-4294967295", "4294967295",
                                 "-4294967297", "18446744073709551615"}) {
    const auto invalid = changed(*bytes, "\"side\":1", "\"side\":" + side);
    EXPECT_TRUE(std::holds_alternative<ProjectError>(decode_project(invalid)))
        << side;
  }
}
TEST(ProjectIo, FutureEnvelopeDoesNotRequireVersionOneFields) {
  const std::string future =
      R"({"format":"SketchCAD","version":9,"future_field":true})";
  const auto decoded = decode_project(future);
  ASSERT_TRUE(std::holds_alternative<ProjectError>(decoded));
  EXPECT_EQ(std::get<ProjectError>(decoded), ProjectError::kUnsupportedVersion);
}

TEST(ArcBindings, ProjectRoundTripAndRadiusAfterLoad) {
  using K = ConstraintKind;
  Sketch s;
  const auto c = *s.create_point({2, 2});
  const auto px = *s.create_point({2, 0}), fx = *s.create_point({10, 0});
  const auto py = *s.create_point({0, 2}), fy = *s.create_point({0, 10});
  const auto lx = *s.create_line(fx, px), ly = *s.create_line(py, fy);
  const auto arc = *s.create_arc(c, 2, 3.141592653589793, 1.570796326794897);
  ASSERT_TRUE(s.add_arc_tangency(K::kTangentStart, ly, arc, py));
  ASSERT_TRUE(s.add_arc_tangency(K::kTangentEnd, lx, arc, px));
  s.add_constraint(K::kFix, fx);
  s.add_constraint(K::kFix, fy);
  s.add_constraint(K::kHorizontal, lx);
  s.add_constraint(K::kVertical, ly);
  const auto radius = *s.add_dimension(K::kRadius, arc, 0, 2);
  const auto bytes = encode_project({s, 12});
  ASSERT_TRUE(bytes);
  EXPECT_NE(bytes->find("\"version\":2"), std::string::npos);
  auto legacy = *bytes;
  const auto version_start = legacy.find("\"version\":") + 10;
  legacy.replace(version_start, 1, "1");
  EXPECT_TRUE(std::holds_alternative<ProjectError>(decode_project(legacy)));
  EXPECT_NE(bytes->find("tangent_start"), std::string::npos);
  EXPECT_NE(bytes->find("tangent_end"), std::string::npos);
  const auto decoded = decode_project(*bytes);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  Sketch loaded = std::get<ProjectData>(decoded).sketch;
  EXPECT_EQ(loaded, s);
  ASSERT_TRUE(loaded.set_dimension(radius, 3));
  ASSERT_EQ(solve(loaded).status, SolveStatus::kSolved);
  const auto a = std::get<SketchArc>(*loaded.entity(arc));
  const auto center = std::get<SketchPoint>(*loaded.entity(c)).position;
  const auto contact = std::get<SketchPoint>(*loaded.entity(px)).position;
  EXPECT_NEAR(contact.x,
              center.x + a.radius * std::cos(a.start_angle + a.sweep_angle),
              1e-6);
  EXPECT_NEAR(contact.y,
              center.y + a.radius * std::sin(a.start_angle + a.sweep_angle),
              1e-6);
  EXPECT_TRUE(std::holds_alternative<ProjectError>(
      decode_project(changed(*bytes, "tangent_start", "unknown_binding"))));
  EXPECT_TRUE(std::holds_alternative<ProjectError>(
      decode_project(changed(*bytes, "\"side\":1", "\"side\":0"))));
}

TEST(ArcBindings, ProjectRejectsStaleBoundArcAnglesWithoutRepair) {
  using K = ConstraintKind;
  Sketch s;
  const auto center = *s.create_point({0, 2});
  const auto start = *s.create_point({-2, 2}), end = *s.create_point({0, 0});
  const auto l = *s.create_line(start, *s.create_point({-2, 8}));
  const auto l2 = *s.create_line(*s.create_point({8, 0}), end);
  const auto arc =
      *s.create_arc(center, 2, std::numbers::pi, std::numbers::pi / 2);
  ASSERT_TRUE(s.add_arc_tangency(K::kTangentStart, l, arc, start));
  ASSERT_TRUE(s.add_arc_tangency(K::kTangentEnd, l2, arc, end));
  const auto bytes = encode_project({s, 0});
  ASSERT_TRUE(bytes);
  for (const std::string field : {"start_angle", "sweep_angle"}) {
    auto malformed = *bytes;
    const auto value_start =
        malformed.find("\"" + field + "\":") + field.size() + 3;
    const auto value_end = malformed.find_first_of(",}", value_start);
    malformed.replace(value_start, value_end - value_start, "0.25");
    EXPECT_TRUE(std::holds_alternative<ProjectError>(decode_project(malformed)))
        << field;
    Sketch stale = s;
    const auto a = std::get<SketchArc>(*stale.entity(arc));
    ASSERT_TRUE(stale.update_arc(
        arc, center, 2, field == "start_angle" ? 0.25 : a.start_angle,
        field == "sweep_angle" ? 0.25 : a.sweep_angle));
    // Hard residuals remain satisfied; editing may synchronize this cache.
    ASSERT_EQ(check_constraints(stale).status, SolveStatus::kSolved);
    const auto before = stale.snapshot();
    EXPECT_FALSE(encode_project({stale, 0})) << field;
    EXPECT_EQ(stale.snapshot().entities, before.entities);
    ASSERT_EQ(solve(stale).status, SolveStatus::kSolved);
    EXPECT_TRUE(encode_project({stale, 0}));
  }
}

TEST(ArcBindings, ProjectRejectsFlippedNormalMetadata) {
  Sketch s;
  const auto p = *s.create_point({0, 0}), q = *s.create_point({4, 0});
  const auto center = *s.create_point({0, 2});
  const auto line = *s.create_line(q, p);
  const auto arc = *s.create_arc(center, 2, 0, 3 * std::numbers::pi / 2);
  ASSERT_TRUE(s.add_arc_tangency(ConstraintKind::kTangentEnd, line, arc, p));
  const auto bytes = encode_project({s, 0});
  ASSERT_TRUE(bytes);
  EXPECT_NE(bytes->find("\"internal\":true"), std::string::npos);
  const auto decoded = decode_project(*bytes);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  EXPECT_EQ(std::get<ProjectData>(decoded).sketch, s);
  auto flipped = *bytes;
  const auto value = flipped.find("\"internal\":") + 11;
  const auto end = flipped.find_first_of(",}", value);
  const bool was_true = flipped.substr(value, end - value) == "true";
  flipped.replace(value, end - value, was_true ? "false" : "true");
  EXPECT_TRUE(std::holds_alternative<ProjectError>(decode_project(flipped)));
}

TEST(ProjectIo, VersionOneAndTwoBackwardCompatibility) {
  const auto v1 = decode_project(empty);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(v1));
  const auto encoded = encode_project(std::get<ProjectData>(v1));
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":1"), std::string::npos);
  EXPECT_TRUE(std::holds_alternative<ProjectData>(decode_project(
      changed(empty, "\"version\":1", "\"version\":2"))));
}

TEST(ProjectIo, VersionThreePersistsExtrusionAndRejectsMalformedOperation) {
  ProjectData project;
  ASSERT_TRUE(project.sketch.create_rectangle({0, 0}, 50, 20));
  project.extrusion_height = 10;
  const auto encoded = encode_project(project);
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":3"), std::string::npos);
  auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  EXPECT_EQ(std::get<ProjectData>(decoded).extrusion_height, 10);
  EXPECT_EQ(std::get<ProjectData>(decoded).sketch, project.sketch);
  EXPECT_TRUE(std::holds_alternative<ProjectError>(decode_project(
      changed(*encoded, "\"height\":10", "\"height\":-1"))));
  EXPECT_TRUE(std::holds_alternative<ProjectError>(decode_project(
      changed(*encoded, "\"kind\":\"extrusion\"", "\"kind\":\"unknown\""))));
  project.extrusion_height.reset();
  const auto source_only = encode_project(project);
  ASSERT_TRUE(source_only);
  EXPECT_EQ(source_only->find("extrusion"), std::string::npos);
  EXPECT_NE(source_only->find("\"version\":1"), std::string::npos);
}

TEST(ProjectIo, VersionFourRetainsFeatureChainAndRejectsBrokenLinks) {
  Sketch base;
  ASSERT_TRUE(base.create_rectangle({0, 0}, 60, 40));
  Sketch hole;
  const auto center = hole.create_point({0, 0});
  ASSERT_TRUE(center);
  ASSERT_TRUE(hole.create_circle(*center, 6));
  ProjectData project{base, 42, 16};
  project.part = PartDefinition{{{1, PartSketch{base, SketchSupport::plane(SketchPlane::kXy)}},
                                {2, PartExtrusion{1, 16}},
                                {3, PartSketch{hole, SketchSupport::body(2, BodyFace::kTop)}},
                                {4, PartThroughCut{3, 2}}}};
  project.next_feature_id = 8;
  const auto bytes = encode_project(project);
  ASSERT_TRUE(bytes);
  EXPECT_NE(bytes->find("\"version\":5"), std::string::npos);
  const auto decoded = decode_project(*bytes);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  const auto& actual = std::get<ProjectData>(decoded);
  EXPECT_EQ(actual.part, project.part);
  EXPECT_EQ(actual.next_feature_id, 8u);
  EXPECT_EQ(actual.extrusion_height, 16);
  EXPECT_EQ(actual.sketch, base);
  EXPECT_EQ(actual.revision, 42u);
  for (const auto& bad : {
      changed(*bytes, "\"next_feature_id\":\"8\"", "\"next_feature_id\":\"4\""),
      changed(*bytes, "\"body\":\"2\"", "\"body\":\"99\""),
      changed(*bytes, "\"face\":\"top\"", "\"face\":\"up\""),
      changed(*bytes, "\"plane\":\"xy\"", "\"plane\":\"zw\""),
      changed(*bytes, "\"kind\":\"body\"", "\"kind\":\"surface\""),
      changed(*bytes, "\"kind\":\"through_cut\"", "\"kind\":\"unknown\"")}) {
    EXPECT_TRUE(std::holds_alternative<ProjectError>(decode_project(bad))) << bad;
  }
}

TEST(ProjectIo, VersionFiveRoundTripsEverySupportKind) {
  Sketch base;
  ASSERT_TRUE(base.create_rectangle({0, 0}, 60, 40));
  Sketch circle;
  const auto center = circle.create_point({0, 0});
  ASSERT_TRUE(center);
  ASSERT_TRUE(circle.create_circle(*center, 6));

  const auto plane_case = [&](SketchPlane plane) {
    ProjectData project{base, 7, 16};
    project.part = PartDefinition{{
        {1, PartSketch{base, SketchSupport::plane(plane)}},
        {2, PartExtrusion{1, 16}}}};
    project.next_feature_id = 3;
    const auto bytes = encode_project(project);
    ASSERT_TRUE(bytes);
    EXPECT_NE(bytes->find("\"version\":5"), std::string::npos);
    const auto decoded = decode_project(*bytes);
    ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
    EXPECT_EQ(std::get<ProjectData>(decoded).part, project.part);
  };
  plane_case(SketchPlane::kXy);
  plane_case(SketchPlane::kXz);
  plane_case(SketchPlane::kYz);

  for (const BodyFace face : {BodyFace::kTop, BodyFace::kBottom, BodyFace::kFront,
                              BodyFace::kBack, BodyFace::kRight, BodyFace::kLeft}) {
    ProjectData project{base, 7, 16};
    project.part = PartDefinition{{
        {1, PartSketch{base, SketchSupport::plane(SketchPlane::kXy)}},
        {2, PartExtrusion{1, 16}},
        {3, PartSketch{circle, SketchSupport::body(2, face)}},
        {4, PartThroughCut{3, 2}}}};
    project.next_feature_id = 5;
    const auto bytes = encode_project(project);
    ASSERT_TRUE(bytes);
    const auto decoded = decode_project(*bytes);
    ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
    EXPECT_EQ(std::get<ProjectData>(decoded).part, project.part);
  }
}

TEST(ProjectIo, VersionFourFileConvertsToTopSupportAndXyPlane) {
  // A v4 file as written before M06: support "0" means global XY, other values
  // mean the semantic top plane. The base profile must form one closed face.
  auto rectangle = [] {
    Sketch s;
    s.create_rectangle({0, 0}, 60, 40);
    return s;
  };
  const auto base_bytes = encode_project({rectangle(), 0});
  ASSERT_TRUE(base_bytes);
  auto circle_sketch = [] {
    Sketch s;
    const auto center = s.create_point({0, 0});
    if (center) s.create_circle(*center, 6);
    return s;
  };
  const auto hole_bytes = encode_project({circle_sketch(), 0});
  ASSERT_TRUE(hole_bytes);
  const std::string v4 =
      R"v4({"format":"SketchCAD","version":4,"units":"mm","revision":"9",)v4"
      R"v4("next_feature_id":"4","features":[)v4"
      R"v4({"id":"1","kind":"sketch","support":"0","sketch":)v4" + *base_bytes +
      R"v4(},)v4"
      R"v4({"id":"2","kind":"extrusion","source":"1","height":16},)v4"
      R"v4({"id":"3","kind":"sketch","support":"2","sketch":)v4" + *hole_bytes +
      "}]}";
  const auto decoded = decode_project(v4);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded)) << "v4 must stay readable";
  const auto& part = *std::get<ProjectData>(decoded).part;
  ASSERT_EQ(part.features.size(), 3u);
  EXPECT_EQ(std::get<PartSketch>(part.features[0].operation).support,
            SketchSupport::plane(SketchPlane::kXy));
  EXPECT_EQ(std::get<PartSketch>(part.features[2].operation).support,
            SketchSupport::body(2, BodyFace::kTop));
}

TEST(ProjectIo, VersionFiveRejectsIllegalSupportOrdering) {
  const std::string sketch = R"j({"format":"SketchCAD","version":1,"units":"mm",)"
      R"j("revision":"0","next_id":"1","entities":[],"constraints":[]})j";
  const auto encode_chain = [&](std::string first, std::string second) {
    return std::string(R"j({"format":"SketchCAD","version":5,"units":"mm",)"
        R"j("revision":"1","next_feature_id":"3","features":[)j") +
        first + "," + second + "]}";
  };
  const auto sketch_feature = [&](std::string support) {
    return R"j({"id":"1","kind":"sketch","support":)j" + support +
           R"j(,"sketch":)j" + sketch + "}";
  };
  // A datum-plane sketch may not follow a solid.
  const auto branched = std::string(R"j({"format":"SketchCAD","version":5,"units":"mm",)"
      R"j("revision":"1","next_feature_id":"3","features":[)j") +
      sketch_feature(R"j({"kind":"plane","plane":"xy"})j") + "," +
      R"j({"id":"2","kind":"sketch","support":{"kind":"plane","plane":"xz"},"sketch":)j" +
      sketch + "}]}";
  EXPECT_TRUE(std::holds_alternative<ProjectError>(decode_project(branched)));
  // A body support on the very first feature has no preceding solid.
  const auto orphan = encode_chain(
      sketch_feature(R"j({"kind":"body","body":"1","face":"top"})j"),
      R"j({"id":"2","kind":"extrusion","source":"1","height":16})j");
  EXPECT_TRUE(std::holds_alternative<ProjectError>(decode_project(orphan)));
  // A support object with an extra field is not accepted silently.
  const auto extra = encode_chain(
      sketch_feature(R"j({"kind":"plane","plane":"xy","extra":"1"})j"),
      R"j({"id":"2","kind":"extrusion","source":"1","height":16})j");
  EXPECT_TRUE(std::holds_alternative<ProjectError>(decode_project(extra)));
}

TEST(ProjectIo, ParameterRoundTripAtVersionTwelve) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 20, 20));
  PartDefinition part{
      {{1, PartSketch{sketch, SketchSupport::plane(SketchPlane::kXy)}},
       {2, PartExtrusion{1, Length{std::string("h*2")}}}},
      {{"h", "8"}}};
  const auto encoded = encode_project(ProjectData{sketch, 0, 16, part, 3});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":12"), std::string::npos);
  EXPECT_NE(encoded->find("\"parameters\":[{\"name\":\"h\",\"expression\":\"8\"}]"),
            std::string::npos);
  EXPECT_NE(encoded->find("\"height\":\"h*2\""), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, ParameterSpecsRoundTripAtVersionThirtyEight) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 20, 20));
  PartDefinition part{
      {{1, PartSketch{sketch, SketchSupport::plane(SketchPlane::kXy)}},
       {2, PartExtrusion{1, Length{std::string("h*2")}}}},
      {{"h", "8"}}};
  PartParameterSpec spec;
  spec.name = "h";
  spec.label = "Высота";
  spec.type = PartParameterType::kLength;
  spec.role = PartParameterRole::kInput;
  spec.unit = "mm";
  spec.favorite = true;
  spec.group = "Размеры";
  spec.order = 1;
  spec.minimum = 1.0;
  spec.maximum = 100.0;
  spec.step = 0.5;
  part.parameter_specs.push_back(spec);
  part.parameters.push_back({"panes", "2"});
  PartParameterSpec panes;
  panes.name = "panes";
  panes.label = "Число камер";
  panes.type = PartParameterType::kEnum;
  panes.role = PartParameterRole::kDerived;
  panes.unit = "count";
  panes.group = "Окно";
  panes.order = 2;
  panes.enum_values = {"1", "2", "3"};
  part.parameter_specs.push_back(panes);
  const auto encoded = encode_project(ProjectData{sketch, 0, 16, part, 3});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":38"), std::string::npos);
  EXPECT_NE(encoded->find("\"parameter_specs\""), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, ParameterSpecsValidateNamesRangesAndEnumValues) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 20, 20));
  PartDefinition part{
      {{1, PartSketch{sketch, SketchSupport::plane(SketchPlane::kXy)}},
       {2, PartExtrusion{1, 20}}},
      {{"h", "8"}}};
  PartParameterSpec spec;
  spec.name = "h";
  spec.favorite = true;
  part.parameter_specs.push_back(spec);
  EXPECT_TRUE(valid_part_definition(part));
  part.parameter_specs.front().name = "missing";
  EXPECT_FALSE(valid_part_definition(part));
  part.parameter_specs.front().name = "h";
  part.parameter_specs.front().minimum = 10.0;
  part.parameter_specs.front().maximum = 5.0;
  EXPECT_FALSE(valid_part_definition(part));
  part.parameter_specs.front().minimum.reset();
  part.parameter_specs.front().maximum.reset();
  part.parameter_specs.front().step = 0.0;
  EXPECT_FALSE(valid_part_definition(part));
  part.parameter_specs.front().step.reset();
  part.parameter_specs.front().type = PartParameterType::kEnum;
  EXPECT_FALSE(valid_part_definition(part));
  part.parameter_specs.front().enum_values = {"a", "b"};
  EXPECT_TRUE(valid_part_definition(part));
  part.parameter_specs.front().enum_values.push_back("a");
  EXPECT_FALSE(valid_part_definition(part));
}

TEST(ProjectIo, ParameterBindingsRoundTripAtVersionThirtyNine) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 20, 20));
  PartDefinition part{
      {{1, PartSketch{sketch, SketchSupport::plane(SketchPlane::kXy)}},
       {2, PartExtrusion{1, 20}}, {3, PartChamferAllEdges{2, 2}}},
      {{"c", "2"}}};
  part.parameter_bindings.push_back({"c", "feature.3.chamfer.distance"});
  part.parameter_bindings.push_back({"c", "feature.3.chamfer.distance"});
  const auto encoded = encode_project(ProjectData{sketch, 0, 20, part, 4});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":39"), std::string::npos);
  EXPECT_NE(encoded->find("\"parameter_bindings\""), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, ParametersWithoutExpressionsStillUseVersionTwelve) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 20, 20));
  PartDefinition part{
      {{1, PartSketch{sketch, SketchSupport::plane(SketchPlane::kXy)}},
       {2, PartExtrusion{1, 20}}},
      {{"unused", "5"}}};
  const auto encoded = encode_project(ProjectData{sketch, 0, 20, part, 3});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":12"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, LiteralPartKeepsPreParameterVersionAndNoParameters) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 20, 20));
  PartDefinition part{{{1, PartSketch{sketch, SketchSupport::plane(SketchPlane::kXy)}},
                       {2, PartExtrusion{1, 20}}}};
  const auto encoded = encode_project(ProjectData{sketch, 0, 20, part, 3});
  ASSERT_TRUE(encoded);
  EXPECT_EQ(encoded->find("\"parameters\""), std::string::npos);
  EXPECT_EQ(encoded->find("\"version\":12"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, RejectsInvalidParameterJson) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 20, 20));
  PartDefinition part{
      {{1, PartSketch{sketch, SketchSupport::plane(SketchPlane::kXy)}},
       {2, PartExtrusion{1, Length{std::string("h*2")}}}},
      {{"h", "8"}}};
  const auto encoded = encode_project(ProjectData{sketch, 0, 16, part, 3});
  ASSERT_TRUE(encoded);
  const std::vector<std::string> bad = {
      changed(*encoded, "\"name\":\"h\"", "\"name\":\"2h\""),
      changed(*encoded, "\"name\":\"h\"", "\"name\":\"\""),
      changed(*encoded, "\"expression\":\"8\"", "\"expression\":\"\""),
      changed(*encoded, "\"expression\":\"8\"", "\"expression\":\"1/0\""),
      changed(*encoded, "\"expression\":\"8\"", "\"expression\":8"),
      changed(*encoded, "\"height\":\"h*2\"", "\"height\":true"),
      changed(*encoded, "\"parameters\":[", "\"parameters\":{\"h\":8},\"extra\":[")};
  for (const auto& value : bad)
    EXPECT_TRUE(std::holds_alternative<ProjectError>(decode_project(value)))
        << value;
}

TEST(ProjectIo, SketchDimensionExpressionRoundTripsAtVersionFour) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 20, 20));
  EntityId line = 0;
  for (const auto& [id, entity] : sketch.entities())
    if (std::holds_alternative<SketchLine>(entity) && !line) line = id;
  ASSERT_NE(line, 0u);
  const auto width = measure(sketch, ConstraintKind::kLength, line);
  ASSERT_TRUE(width);
  const auto dimension =
      sketch.add_dimension(ConstraintKind::kLength, line, 0, *width);
  ASSERT_TRUE(dimension);
  ASSERT_TRUE(sketch.set_dimension(*dimension, *width, std::string("w")));
  const auto encoded = encode_project(ProjectData{sketch, 0});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":4"), std::string::npos);
  EXPECT_NE(encoded->find("\"expression\":\"w\""), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  const auto& restored = std::get<ProjectData>(decoded).sketch;
  ASSERT_TRUE(restored.constraint(*dimension));
  EXPECT_EQ(restored.constraint(*dimension)->expression, "w");
}

TEST(ProjectIo, PartDimensionExpressionRoundTripsAtVersionTwelve) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 20, 20));
  EntityId line = 0;
  for (const auto& [id, entity] : sketch.entities())
    if (std::holds_alternative<SketchLine>(entity) && !line) line = id;
  ASSERT_NE(line, 0u);
  const auto width = measure(sketch, ConstraintKind::kLength, line);
  ASSERT_TRUE(width);
  const auto dimension =
      sketch.add_dimension(ConstraintKind::kLength, line, 0, *width);
  ASSERT_TRUE(dimension);
  ASSERT_TRUE(sketch.set_dimension(*dimension, *width, std::string("w")));
  PartDefinition part{{{1, PartSketch{sketch, SketchSupport::plane(SketchPlane::kXy)}},
                       {2, PartExtrusion{1, 20}}},
                      {{"w", "20"}}};
  const auto encoded = encode_project(ProjectData{sketch, 0, 20, part, 3});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":12"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, RejectsStaleDimensionExpressionValue) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 20, 20));
  EntityId line = 0;
  for (const auto& [id, entity] : sketch.entities())
    if (std::holds_alternative<SketchLine>(entity) && !line) line = id;
  ASSERT_NE(line, 0u);
  const auto width = measure(sketch, ConstraintKind::kLength, line);
  ASSERT_TRUE(width);
  const auto dimension =
      sketch.add_dimension(ConstraintKind::kLength, line, 0, *width);
  ASSERT_TRUE(dimension);
  ASSERT_TRUE(sketch.set_dimension(*dimension, *width, std::string("w")));
  PartDefinition part{{{1, PartSketch{sketch, SketchSupport::plane(SketchPlane::kXy)}},
                       {2, PartExtrusion{1, 20}}},
                      {{"w", "20"}}};
  const auto encoded = encode_project(ProjectData{sketch, 0, 20, part, 3});
  ASSERT_TRUE(encoded);
  const auto stale = changed(*encoded, "\"value\":20", "\"value\":10");
  EXPECT_NE(stale, *encoded);
  EXPECT_TRUE(std::holds_alternative<ProjectError>(decode_project(stale)));
}

TEST(ProjectIo, FixedPlaneSupportRoundTripsAtVersionThirteen) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({-10, -10}, 20, 20));
  PartDefinition part{
      {{1, PartSketch{sketch, SketchSupport::fixed_plane(
                                    FixedPlane{{0, 0, 20},
                                               {0, 0, 1},
                                               {1, 0, 0}})}},
       {2, PartExtrusion{1, 10}}}};
  const auto encoded = encode_project(ProjectData{sketch, 0, 36, part, 3});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":13"), std::string::npos);
  EXPECT_NE(encoded->find("\"kind\":\"fixed\""), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, ScriptBodyRoundTripsAtVersionFourteen) {
  const std::string script = "cube([10, 10, 10]); // \"quoted\"\n";
  PartDefinition part{{{4, PartScriptBody{script, 0}}}};
  const auto encoded =
      encode_project(ProjectData{Sketch{}, 0, std::nullopt, part, 5});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":14"), std::string::npos);
  EXPECT_NE(encoded->find("\"kind\":\"script_body\""), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, MultiBodyScriptRoundTripsAtVersionFifteen) {
  const std::string script = "cube([10, 10, 10]);\n";
  PartDefinition part{
      {{1, PartScriptBody{script, 0}}, {2, PartScriptBody{script, 0}}}};
  const auto encoded =
      encode_project(ProjectData{Sketch{}, 0, std::nullopt, part, 3});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":15"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, HelixRoundTripsAtVersionSixteen) {
  PartDefinition part{{{1, PartHelixSweep{10.0, 12.0, 60.0, 8.0, 3.0,
                                         false}}}};
  const auto encoded = encode_project(ProjectData{Sketch{}, 0, 60, part, 2});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":16"), std::string::npos);
  EXPECT_NE(encoded->find("\"kind\":\"helix\""), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, ClearanceRoundTripsAtVersionSeventeen) {
  PartDefinition part{{{1, PartHelixSweep{10.0, 12.0, 60.0, 8.0, 3.0, true}}}};
  part.clearance = 0.35;
  const auto encoded = encode_project(ProjectData{Sketch{}, 0, 60, part, 2});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":17"), std::string::npos);
  EXPECT_NE(encoded->find("\"clearance\":0.35"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, EmbossRoundTripsAtVersionEighteen) {
  Sketch text;
  ASSERT_TRUE(text.create_rectangle({0, 0}, 5, 5));
  PartDefinition part{{{1, PartScriptBody{"cube([20, 20, 10]);", 0}},
                       {2, PartSketch{text, SketchSupport::body(1, BodyFace::kTop)}},
                       {3, PartEmboss{2, 1, 1.0}}}};
  const auto encoded = encode_project(ProjectData{Sketch{}, 0, 10, part, 4});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":18"), std::string::npos);
  EXPECT_NE(encoded->find("\"kind\":\"emboss\""), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, BooleanRoundTripsAtVersionNineteen) {
  PartDefinition part{
      {{1, PartScriptBody{"cube([10, 10, 10]);", 0}},
       {2, PartScriptBody{"translate([5, 0, 0]) cube([10, 10, 10]);", 0}},
       {3, PartBoolean{1, 2, BooleanOperation::kUnion}}}};
  const auto encoded = encode_project(ProjectData{Sketch{}, 0, 10, part, 4});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":19"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, HelixProfileRoundTripsAtVersionTwenty) {
  Sketch profile;
  ASSERT_TRUE(profile.create_rectangle({-1, -1}, 2, 2));
  PartDefinition part{{{1, PartSketch{profile, SketchSupport::plane(SketchPlane::kXy)}},
                       {2, PartHelixSweep{10, 12, 60, 0, 0, true, 1}}}};
  const auto encoded = encode_project(ProjectData{Sketch{}, 0, 60, part, 3});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":20"), std::string::npos);
  EXPECT_NE(encoded->find("\"profile\":\"1\""), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, ParametricSketchPatternRoundTripsAtVersionTwentyOne) {
  Sketch source;
  ASSERT_TRUE(source.create_rectangle({3, -1}, 2, 2));
  std::vector<EntityId> seeds;
  for (const auto& [id, entity] : source.entities())
    if (std::holds_alternative<SketchLine>(entity)) seeds.push_back(id);
  PartDefinition part{
      {{1, PartScriptBody{"cube([20, 20, 10]);", 0}},
       {2, PartSketch{source, SketchSupport::body(1, BodyFace::kTop)}},
       {3, PartSketchPattern{2, seeds, true, 4, 1, 0, 0, 90, {0, 0}}}}};
  const auto encoded = encode_project(ProjectData{Sketch{}, 0, std::nullopt,
                                                  part, 4});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":21"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, ParametricMirrorRoundTripsAtVersionTwentyTwo) {
  Sketch source;
  ASSERT_TRUE(source.create_rectangle({2, -1}, 2, 2));
  std::vector<EntityId> seeds;
  for (const auto& [id, entity] : source.entities())
    if (std::holds_alternative<SketchLine>(entity)) seeds.push_back(id);
  PartDefinition part{{{1, PartScriptBody{"cube([30, 20, 10]);", 0}},
                       {2, PartSketch{source, SketchSupport::body(1, BodyFace::kTop)}},
                       {3, PartSketchMirror{2, seeds, false}}}};
  const auto encoded = encode_project(ProjectData{Sketch{}, 0, 10, part, 4});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":22"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, ParametricTextRoundTripsAtVersionTwentyThree) {
  PartDefinition part{{{1, PartScriptBody{"cube([40, 20, 10]);", 0}},
                       {2, PartSketchText{1, "PASTA", 6}},
                       {3, PartBoundedCut{2, 1, 1.0}}}};
  const auto encoded = encode_project(ProjectData{Sketch{}, 0, 10, part, 4});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":23"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, LayersRoundTripAtVersionTwentyFour) {
  PartDefinition part{{{1, PartScriptBody{"cube([10, 10, 10]);", 0}}}};
  part.features.front().layer = "decor";
  part.layers = {{"main", "#3B82F6FF", true, ""},
                 {"decor", "#F59E0BFF", false, ""}};
  const auto encoded = encode_project(ProjectData{Sketch{}, 0, 10, part, 2});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":24"), std::string::npos);
  EXPECT_NE(encoded->find("\"feature_layers\""), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, SimpleLayeredPartRoundTripsWithoutScript) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 20, 20));
  PartDefinition part{
      {{1, PartSketch{sketch, SketchSupport::plane(SketchPlane::kXy)}},
       {2, PartExtrusion{1, 20}}}};
  part.layers = {{"main", "#3B82F6FF", true, ""}};
  const auto encoded = encode_project(ProjectData{sketch, 0, 20, part, 3});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":24"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, SimpleMirroredSketchRoundTripsWithoutScript) {
  Sketch base;
  ASSERT_TRUE(base.create_rectangle({0, 0}, 20, 20));
  Sketch top;
  ASSERT_TRUE(top.create_rectangle({-5, -5}, 10, 10));
  std::vector<EntityId> seeds;
  for (const auto& [id, entity] : top.entities())
    if (std::holds_alternative<SketchLine>(entity)) seeds.push_back(id);
  PartDefinition part{
      {{1, PartSketch{base, SketchSupport::plane(SketchPlane::kXy)}},
       {2, PartExtrusion{1, 20}},
       {3, PartSketch{top, SketchSupport::body(2, BodyFace::kTop)}},
       {4, PartSketchMirror{3, seeds, false}}}};
  const auto encoded = encode_project(ProjectData{base, 0, 20, part, 5});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":22"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, SimpleTextSketchRoundTripsWithoutScript) {
  Sketch base;
  ASSERT_TRUE(base.create_rectangle({0, 0}, 40, 20));
  PartDefinition part{
      {{1, PartSketch{base, SketchSupport::plane(SketchPlane::kXy)}},
       {2, PartExtrusion{1, 20}},
       {3, PartSketchText{2, "A", 5}}}};
  const auto encoded = encode_project(ProjectData{base, 0, 20, part, 4});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":23"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, GeneratedGearRoundTrips) {
  const auto gear = make_gear_part(GearParameters{});
  ASSERT_TRUE(gear);
  const auto encoded =
      encode_project(ProjectData{Sketch{}, 0, std::nullopt, *gear, 9});
  ASSERT_TRUE(encoded);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, *gear);
}

TEST(ProjectIo, NestedLayersRoundTripAtVersionTwentyFive) {
  PartDefinition part{{{1, PartScriptBody{"cube([10, 10, 10]);", 0}}}};
  part.features.front().layer = "decor";
  part.layers = {{"main", "#3B82F6FF", true, ""},
                 {"group", "#22C55EFF", true, "main"},
                 {"decor", "#F59E0BFF", true, "group"}};
  const auto encoded = encode_project(ProjectData{Sketch{}, 0, 10, part, 2});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":25"), std::string::npos);
  EXPECT_NE(encoded->find("\"parent\":\"group\""), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, AssemblyComponentsRoundTripAtVersionTwentyEight) {
  PartDefinition part{{{1, PartScriptBody{"cube([10, 10, 10]);", 0}}}};
  part.assembly.bodies.push_back({1, {5, -2, 0}, {0, 0, 90}, true});
  part.assembly.meshes.push_back(
      {3, "port", "/tmp/port.stl", 2, {0, 10, 0}, {0, 90, 0}, false});
  part.assembly.next_mesh_id = 4;
  ASSERT_TRUE(valid_part_definition(part));
  const auto encoded = encode_project(ProjectData{Sketch{}, 0, std::nullopt, part, 2});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":28"), std::string::npos);
  EXPECT_NE(encoded->find("\"assembly\""), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, AssemblyConstraintsRoundTripAtVersionTwentyNine) {
  PartDefinition part{{{1, PartScriptBody{"cube([10, 10, 10]);", 0}}}};
  part.assembly.meshes.push_back(
      {3, "port", "/tmp/port.stl", 0, {0, 0, 0}, {0, 0, 0}, true});
  part.assembly.next_mesh_id = 4;
  part.assembly.constraints.push_back(
      {1, AssemblyConstraintKind::kFixed, {false, 1}, {}, PrimitiveAxis::kZ,
       PrimitiveAxis::kZ, 0});
  part.assembly.constraints.push_back(
      {2, AssemblyConstraintKind::kCoaxial, {true, 3}, {false, 1},
       PrimitiveAxis::kZ, PrimitiveAxis::kZ, 0});
  part.assembly.constraints.push_back(
      {3, AssemblyConstraintKind::kDistance, {false, 1}, {true, 3},
       PrimitiveAxis::kZ, PrimitiveAxis::kZ, 15});
  part.assembly.constraints.push_back(
      {4, AssemblyConstraintKind::kAngle, {false, 1}, {true, 3},
       PrimitiveAxis::kX, PrimitiveAxis::kY, 90});
  part.assembly.next_constraint_id = 5;
  ASSERT_TRUE(valid_part_definition(part));
  const auto encoded =
      encode_project(ProjectData{Sketch{}, 0, std::nullopt, part, 2});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":29"), std::string::npos);
  EXPECT_NE(encoded->find("\"constraints\""), std::string::npos);
  EXPECT_NE(encoded->find("\"next_constraint_id\""), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, NewBodyExtrusionRoundTripAtVersionThirtyOne) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 10, 10));
  PartDefinition part{
      {{1, PartScriptBody{"cube([10, 10, 10]);", 0}},
       {2, PartSketch{sketch,
                      SketchSupport::fixed_plane(
                          FixedPlane{{0, 0, 20}, {0, 0, 1}, {1, 0, 0}})}},
       {3, PartExtrusion{2, 5, false, true}}}};
  ASSERT_TRUE(valid_part_definition(part));
  const auto encoded =
      encode_project(ProjectData{Sketch{}, 0, std::nullopt, part, 4});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":31"), std::string::npos);
  EXPECT_NE(encoded->find("\"new_body\":true"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}



TEST(ProjectIo, TaperedExtrusionRoundTripAtVersionThirtyTwo) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({-5, -5}, 10, 10));
  PartDefinition part{{{1, PartSketch{sketch,
                                      SketchSupport::plane(SketchPlane::kXy)}},
                       {2, PartExtrusion{1, 6, false, false, 205.0 / 210.0}}}};
  ASSERT_TRUE(valid_part_definition(part));
  const auto encoded =
      encode_project(ProjectData{Sketch{}, 0, std::nullopt, part, 4});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":32"), std::string::npos);
  EXPECT_NE(encoded->find("\"top_scale\""), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, MultiPartAssemblyRoundTripAtVersionThirtyThree) {
  PartDefinition part;
  AssemblyModel a;
  a.id = 1;
  a.name = "A";
  a.path = "models/a.sketchcad";
  a.translation = {1, 2, 3};
  a.rotation = {0, 90, 0};
  part.assembly.models.push_back(a);
  AssemblyModel b;
  b.id = 2;
  b.name = "B";
  b.path = "models/b.sketchcad";
  part.assembly.models.push_back(b);
  part.assembly.next_model_id = 3;
  AssemblyConstraint link;
  link.id = 1;
  link.kind = AssemblyConstraintKind::kDistance;
  link.first.model = true;
  link.first.id = 1;
  link.second.model = true;
  link.second.id = 2;
  link.value = 10;
  part.assembly.constraints.push_back(link);
  part.assembly.next_constraint_id = 2;
  ASSERT_TRUE(valid_part_definition(part));
  const auto encoded =
      encode_project(ProjectData{Sketch{}, 0, std::nullopt, part, 4});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":33"), std::string::npos);
  EXPECT_NE(encoded->find("\"models\""), std::string::npos);
  EXPECT_NE(encoded->find("model:1"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, MultiPartAssemblyModelValidation) {
  PartDefinition part;
  EXPECT_FALSE(valid_part_definition(part));
  AssemblyModel a;
  a.id = 1;
  a.name = "A";
  a.path = "a.sketchcad";
  part.assembly.models.push_back(a);
  part.assembly.next_model_id = 2;
  EXPECT_TRUE(valid_part_definition(part));

  AssemblyModel duplicate = a;
  part.assembly.models.push_back(duplicate);
  EXPECT_FALSE(valid_part_definition(part));
  part.assembly.models.pop_back();

  AssemblyModel empty_path = a;
  empty_path.id = 2;
  empty_path.path.clear();
  part.assembly.models.push_back(empty_path);
  part.assembly.next_model_id = 3;
  EXPECT_FALSE(valid_part_definition(part));
  part.assembly.models.pop_back();
  part.assembly.next_model_id = 2;

  AssemblyConstraint unknown;
  unknown.id = 1;
  unknown.kind = AssemblyConstraintKind::kFixed;
  unknown.first.model = true;
  unknown.first.id = 99;
  part.assembly.constraints.push_back(unknown);
  part.assembly.next_constraint_id = 2;
  EXPECT_FALSE(valid_part_definition(part));
}

TEST(ProjectIo, AssemblyReferenceConstraintsRoundTripAtVersionThirty) {
  PartDefinition part{{{1, PartScriptBody{"cube([10, 10, 10]);", 0}}}};
  part.assembly.meshes.push_back(
      {3, "port", "/tmp/port.stl", 0, {0, 0, 0}, {0, 0, 0}, true});
  part.assembly.next_mesh_id = 4;
  AssemblyConstraint plane;
  plane.id = 1;
  plane.kind = AssemblyConstraintKind::kCoincident;
  plane.first = {false, 1};
  plane.second = {true, 3};
  plane.first_reference.kind = AssemblyReferenceKind::kPlane;
  plane.first_reference.point = {0, 0, 0};
  plane.first_reference.direction = {0, 0, 1};
  plane.second_reference.kind = AssemblyReferenceKind::kPlane;
  plane.second_reference.point = {0, 0, 5};
  plane.second_reference.direction = {0, 0, -1};
  part.assembly.constraints.push_back(plane);
  AssemblyConstraint axis;
  axis.id = 2;
  axis.kind = AssemblyConstraintKind::kCoaxial;
  axis.first = {false, 1};
  axis.second = {true, 3};
  axis.first_reference.kind = AssemblyReferenceKind::kAxis;
  axis.first_reference.point = {5, 5, 0};
  axis.first_reference.direction = {0, 0, 1};
  axis.second_reference.kind = AssemblyReferenceKind::kAxis;
  axis.second_reference.point = {5, 5, 0};
  axis.second_reference.direction = {0, 0, 1};
  part.assembly.constraints.push_back(axis);
  // Store has an undeclared third type on purpose: validation must reject it.
  part.assembly.constraints.push_back(axis);
  part.assembly.constraints.back().id = 3;
  part.assembly.constraints.back().second_reference.kind =
      AssemblyReferenceKind::kPlane;
  part.assembly.next_constraint_id = 4;
  EXPECT_FALSE(valid_part_definition(part));
  part.assembly.constraints.pop_back();
  part.assembly.next_constraint_id = 3;
  ASSERT_TRUE(valid_part_definition(part));
  const auto encoded =
      encode_project(ProjectData{Sketch{}, 0, std::nullopt, part, 2});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":30"), std::string::npos);
  EXPECT_NE(encoded->find("\"first_reference\""), std::string::npos);
  EXPECT_NE(encoded->find("\"kind\":\"plane\""), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}

TEST(ProjectIo, AssemblyConstraintValidationRejectsBadLinks) {
  PartDefinition part{{{1, PartScriptBody{"cube([10, 10, 10]);", 0}}}};
  part.assembly.meshes.push_back(
      {2, "port", "/tmp/port.stl", 0, {0, 0, 0}, {0, 0, 0}, true});
  part.assembly.next_mesh_id = 3;
  part.assembly.constraints.push_back(
      {1, AssemblyConstraintKind::kFixed, {false, 1}, {}, PrimitiveAxis::kZ,
       PrimitiveAxis::kZ, 0});
  part.assembly.next_constraint_id = 2;
  ASSERT_TRUE(valid_part_definition(part));
  part.assembly.constraints.push_back(
      {2, AssemblyConstraintKind::kDistance, {false, 1}, {true, 2},
       PrimitiveAxis::kZ, PrimitiveAxis::kZ, -1});
  part.assembly.next_constraint_id = 3;
  EXPECT_FALSE(valid_part_definition(part));
  part.assembly.constraints.back().value = 25;
  EXPECT_TRUE(valid_part_definition(part));
  part.assembly.constraints.back().second = {true, 99};
  EXPECT_FALSE(valid_part_definition(part));
  part.assembly.constraints.back().second = {false, 1};
  EXPECT_FALSE(valid_part_definition(part));
  part.assembly.constraints.back().second = {true, 2};
  part.assembly.constraints.back().kind = AssemblyConstraintKind::kAngle;
  part.assembly.constraints.back().value = 181;
  EXPECT_FALSE(valid_part_definition(part));
  part.assembly.constraints.back().value = 90;
  part.assembly.constraints.push_back(
      {2, AssemblyConstraintKind::kCoincident, {false, 1}, {true, 2},
       PrimitiveAxis::kZ, PrimitiveAxis::kZ, 0});
  EXPECT_FALSE(valid_part_definition(part));
  part.assembly.constraints.pop_back();
  part.assembly.next_constraint_id = 2;
  part.assembly.constraints.pop_back();
  part.assembly.constraints.pop_back();
  part.assembly.next_constraint_id = 1;
  EXPECT_TRUE(valid_part_definition(part));
}

TEST(ProjectIo, AssemblyValidationRejectsBadComponents) {
  PartDefinition part{{{1, PartScriptBody{"cube([10, 10, 10]);", 0}}}};
  part.assembly.bodies.push_back({1, {0, 0, 0}, {0, 0, 0}, true});
  EXPECT_TRUE(valid_part_definition(part));
  part.assembly.bodies.front().translation[0] =
      std::numeric_limits<double>::quiet_NaN();
  EXPECT_FALSE(valid_part_definition(part));
  part.assembly.bodies.front().translation[0] = 0;
  part.assembly.bodies.front().body = 99;
  EXPECT_FALSE(valid_part_definition(part));
  part.assembly.bodies.front().body = 1;
  part.assembly.bodies.push_back({1, {0, 0, 0}, {0, 0, 0}, true});
  EXPECT_FALSE(valid_part_definition(part));
  part.assembly.bodies.pop_back();
  part.assembly.meshes.push_back(
      {1, "a", "/tmp/a.stl", 0, {0, 0, 0}, {0, 0, 0}, true});
  part.assembly.meshes.push_back(
      {1, "b", "/tmp/b.stl", 0, {0, 0, 0}, {0, 0, 0}, true});
  EXPECT_FALSE(valid_part_definition(part));
  part.assembly.meshes[1].id = 2;
  part.assembly.next_mesh_id = 2;
  EXPECT_FALSE(valid_part_definition(part));
  part.assembly.next_mesh_id = 3;
  part.assembly.meshes[1].path.clear();
  EXPECT_FALSE(valid_part_definition(part));
}

TEST(ProjectIo, ErasingABodyDropsItsAssemblyPlacement) {
  PartDefinition part{{{1, PartScriptBody{"cube([10, 10, 10]);", 0}}}};
  part.assembly.bodies.push_back({1, {0, 0, 0}, {0, 0, 0}, true});
  ASSERT_TRUE(erase_feature(part, 1));
  EXPECT_TRUE(part.assembly.bodies.empty());
}

TEST(ProjectIo, ReversedExtrusionRoundTripsAtVersionTwentySeven) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 20, 20));
  PartDefinition part{{{1, PartSketch{sketch, SketchSupport::plane(SketchPlane::kXy)}},
                       {2, PartExtrusion{1, 20, true}}}};
  const auto encoded = encode_project(ProjectData{sketch, 0, 20, part, 3});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":27"), std::string::npos);
  EXPECT_NE(encoded->find("\"reversed\":true"), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
  EXPECT_TRUE(std::holds_alternative<ProjectError>(decode_project(
      changed(*encoded, "\"reversed\":true", "\"reversed\":1"))));
}

TEST(ProjectIo, TextFaceRoundTripsAtVersionTwentySix) {
  PartDefinition part{{{1, PartScriptBody{"cube([40, 40, 20]);", 0}},
                       {2, PartSketchText{1, "TEXT", 6, BodyFace::kRight}},
                       {3, PartBoundedCut{2, 1, 1.0}}}};
  const auto encoded = encode_project(ProjectData{Sketch{}, 0, 20, part, 4});
  ASSERT_TRUE(encoded);
  EXPECT_NE(encoded->find("\"version\":26"), std::string::npos);
  EXPECT_NE(encoded->find("\"face\":\"right\""), std::string::npos);
  const auto decoded = decode_project(*encoded);
  ASSERT_TRUE(std::holds_alternative<ProjectData>(decoded));
  ASSERT_TRUE(std::get<ProjectData>(decoded).part);
  EXPECT_EQ(*std::get<ProjectData>(decoded).part, part);
}
