#include "sketchcad/model_builder.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <set>

namespace sketchcad {
namespace {

TEST(ModelBuilder, ExtrudeToolCanBuildInward) {
  ModelSession session;
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  ASSERT_TRUE(session.apply(AddRectangleTool{"S1", 0, 0, 20, 10}).ok);
  ASSERT_TRUE(session.apply(ExtrudeTool{"S1", "B1", 5, true}).ok);
  const auto* extrusion = std::get_if<PartExtrusion>(
      &session.definition().features.back().operation);
  ASSERT_TRUE(extrusion);
  EXPECT_TRUE(extrusion->reversed);
}

ModelSession make_plate_with_hole() {
  ModelSession session;
  EXPECT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  EXPECT_TRUE(session.apply(AddRectangleTool{"S1", 0, 0, 60, 40}).ok);
  EXPECT_TRUE(session.apply(ExtrudeTool{"S1", "B1", 16}).ok);
  EXPECT_TRUE(session.apply(CreateSketchTool{
      "S2", SketchSupportRef::body_face("B1", BodyFace::kTop)}).ok);
  EXPECT_TRUE(session.apply(AddCircleTool{"S2", 0, 0, 6}).ok);
  EXPECT_TRUE(session.apply(CutThroughTool{"S2", "C1"}).ok);
  return session;
}

ModelSession make_cube_with_side_hole_and_engraving() {
  ModelSession session;
  EXPECT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  EXPECT_TRUE(session.apply(AddRectangleTool{"S1", 0, 0, 30, 30}).ok);
  EXPECT_TRUE(session.apply(ExtrudeTool{"S1", "B1", 30}).ok);
  EXPECT_TRUE(session.apply(FilletAllTool{"F1", 3}).ok);
  EXPECT_TRUE(session.apply(CreateSketchTool{
      "S2", SketchSupportRef::body_face("F1", BodyFace::kRight)}).ok);
  EXPECT_TRUE(session.apply(AddCircleTool{"S2", 0, 0, 6}).ok);
  EXPECT_TRUE(session.apply(CutThroughTool{"S2", "C1"}).ok);
  EXPECT_TRUE(session.apply(CreateSketchTool{
      "S3", SketchSupportRef::body_face("C1", BodyFace::kTop)}).ok);
  EXPECT_TRUE(session.apply(AddCircleTool{"S3", 0, 0, 4}).ok);
  EXPECT_TRUE(session.apply(CutDepthTool{"S3", "C2", 1}).ok);
  return session;
}

TEST(ModelBuilder, SchemaCoversCurrentOperations) {
  const auto schema = model_tool_schema();
  std::set<std::string> names;
  for (const auto& tool : schema) names.insert(tool.name);
  for (const auto* name : {"sketch_create", "sketch_rectangle", "sketch_circle",
                           "sketch_line", "sketch_polyline", "sketch_arc",
                           "feature_extrude", "feature_cut_through",
                           "feature_cut_depth", "feature_fillet_all",
                           "feature_fillet_edges", "sketch_honeycomb"})
    EXPECT_TRUE(names.count(name)) << name;
  for (const auto& tool : schema) EXPECT_FALSE(tool.required_arguments.empty())
      << tool.name;
  const auto cut = std::find_if(schema.begin(), schema.end(), [](const auto& tool) {
    return tool.name == "feature_cut_depth";
  });
  ASSERT_NE(cut, schema.end());
  EXPECT_NE(std::find(cut->required_arguments.begin(),
                      cut->required_arguments.end(), "sketch"),
            cut->required_arguments.end());
  EXPECT_NE(std::find(cut->required_arguments.begin(),
                      cut->required_arguments.end(), "depth"),
            cut->required_arguments.end());
}

TEST(ModelBuilder, LinePolylineAndArcToolsExtendASketch) {
  ModelSession session;
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  ASSERT_TRUE(session.apply(AddLineTool{"S1", 0, 0, 10, 0}).ok);
  ASSERT_TRUE(session.apply(AddArcTool{"S1", 0, 0, 5, 0, 90}).ok);
  ASSERT_TRUE(session.apply(
      AddPolylineTool{"S1", {{0, 0}, {10, 0}, {10, 10}}, true}).ok);

  const auto& feature = session.definition().features.front();
  const auto& sketch = std::get<PartSketch>(feature.operation).sketch;
  int points = 0;
  int lines = 0;
  int arcs = 0;
  for (const auto& [id, entity] : sketch.entities()) {
    (void)id;
    if (std::holds_alternative<SketchPoint>(entity)) ++points;
    if (std::holds_alternative<SketchLine>(entity)) ++lines;
    if (std::holds_alternative<SketchArc>(entity)) ++arcs;
  }
  EXPECT_EQ(points, 6);
  EXPECT_EQ(lines, 4);
  EXPECT_EQ(arcs, 1);
  EXPECT_EQ(session.definition().features.size(), 1);
}

TEST(ModelBuilder, ScriptedPlateBuildsAndObservesTree) {
  const auto session = make_plate_with_hole();
  const auto observation = session.observe();
  ASSERT_TRUE(observation.structurally_valid);
  EXPECT_EQ(observation.features.size(), 4);
  EXPECT_EQ(observation.sketches.size(), 2);
  ASSERT_TRUE(observation.tip);
  EXPECT_EQ(*observation.tip, session.definition().features.back().id);
  EXPECT_FALSE(observation.geometry);
  ASSERT_TRUE(session.find("S1"));
  ASSERT_TRUE(session.find("S2"));
  ASSERT_TRUE(session.find("B1"));
  ASSERT_TRUE(session.find("C1"));
  for (const auto& sketch : observation.sketches) {
    EXPECT_TRUE(sketch.solved) << sketch.name;
    EXPECT_TRUE(sketch.profile_ready) << sketch.name;
    EXPECT_GT(sketch.entities, 0u) << sketch.name;
    EXPECT_GE(sketch.dof, 0) << sketch.name;
  }
  std::map<std::string, int> counts;
  for (const auto& feature : observation.features) ++counts[feature.kind];
  EXPECT_EQ(counts["sketch"], 2);
  EXPECT_EQ(counts["extrusion"], 1);
  EXPECT_EQ(counts["cut_through"], 1);
}

TEST(ModelBuilder, ScriptedCubeUsesFilletCutsAndDepth) {
  const auto session = make_cube_with_side_hole_and_engraving();
  const auto observation = session.observe();
  ASSERT_TRUE(observation.structurally_valid);
  EXPECT_EQ(observation.features.size(), 7);
  EXPECT_EQ(observation.sketches.size(), 3);
  std::map<std::string, int> counts;
  for (const auto& feature : observation.features) ++counts[feature.kind];
  EXPECT_EQ(counts["sketch"], 3);
  EXPECT_EQ(counts["extrusion"], 1);
  EXPECT_EQ(counts["fillet_all"], 1);
  EXPECT_EQ(counts["cut_through"], 1);
  EXPECT_EQ(counts["cut_depth"], 1);
  EXPECT_EQ(*observation.tip, session.find("C2"));
}

TEST(ModelBuilder, ObservationCoversPatternTextAndEmboss) {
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
  ASSERT_TRUE(
      session.apply(CutThroughTool{pattern.name, "VentCut"}).ok);
  const auto text =
      session.apply(TextTool{"AIR", 6, 1, false, BodyFace::kFront, ""});
  ASSERT_TRUE(text.ok) << text.error;
  const auto observation = session.observe();
  ASSERT_TRUE(observation.structurally_valid);
  ASSERT_EQ(observation.features.size(), std::size_t(7));
  std::map<std::string, int> counts;
  for (const auto& feature : observation.features) ++counts[feature.kind];
  EXPECT_EQ(counts["sketch"], 2);
  EXPECT_EQ(counts["extrusion"], 1);
  EXPECT_EQ(counts["sketch_pattern"], 1);
  EXPECT_EQ(counts["cut_through"], 1);
  EXPECT_EQ(counts["text"], 1);
  EXPECT_EQ(counts["cut_depth"], 1);
  EXPECT_EQ(observation.tip, session.find(text.name));
  EXPECT_FALSE(observation.features.back().name.empty());
  EXPECT_NEAR(observation.features.back().parameters.at("depth"), 1.0, 1e-9);
}

TEST(ModelBuilder, SelectedEdgeToolAddsFeature) {
  ModelSession session;
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  ASSERT_TRUE(session.apply(AddRectangleTool{"S1", 0, 0, 30, 30}).ok);
  ASSERT_TRUE(session.apply(ExtrudeTool{"S1", "B1", 30}).ok);
  ASSERT_TRUE(session.apply(FilletEdgesTool{
      "F1", 2, {{0, 0, 0, 0, 0, 1}}}).ok);
  EXPECT_EQ(session.definition().features.size(), 3);
  ASSERT_TRUE(session.find("F1"));
  EXPECT_TRUE(std::holds_alternative<PartFilletEdges>(
      session.definition().features.back().operation));
}


TEST(ModelBuilder, ObservationReportsTheParameterTable) {
  ModelSession session;
  ASSERT_TRUE(session.apply(SetParameterTool{"w", "60"}).ok);
  ASSERT_TRUE(
      session
          .apply(CreateSketchTool{"S1", SketchSupportRef::plane(SketchPlane::kXy)})
          .ok);
  ASSERT_TRUE(session.apply(AddRectangleTool{"S1", -30, -20, 60, 40}).ok);
  ASSERT_TRUE(
      session
          .apply(ExtrudeTool{"S1", "B1", Length(std::string("w/2"))})
          .ok);
  const auto observation = session.observe();
  ASSERT_EQ(observation.parameters.size(), std::size_t(1));
  EXPECT_EQ(observation.parameters.at("w"), "60");
  ASSERT_FALSE(observation.features.empty());
  const auto& extrusion = observation.features.back();
  EXPECT_NEAR(extrusion.parameters.at("height"), 30, 1e-9);
}

TEST(ModelBuilder, ObservationReportsExactDimensions) {
  const auto session = make_plate_with_hole();
  const GeometryObservation geometry{
      60.0 * 40.0 * 16.0 - 36.0 * std::numbers::pi_v<double> * 16.0,
      {0, 0, 0, 60, 40, 16}, 1};
  const auto observation = session.observe(geometry);
  const auto find = [&](std::string_view kind, std::string_view label) {
    for (const auto& dimension : observation.dimensions)
      if (dimension.kind == kind && dimension.label == label)
        return dimension.value;
    return -1.0;
  };
  EXPECT_NEAR(find("overall_x", "X"), 60.0, 1e-9);
  EXPECT_NEAR(find("overall_y", "Y"), 40.0, 1e-9);
  EXPECT_NEAR(find("overall_z", "Z"), 16.0, 1e-9);
  EXPECT_NEAR(find("extrusion", "height"), 16.0, 1e-9);
  EXPECT_NEAR(find("circle", "diameter"), 12.0, 1e-9);
  EXPECT_GE(observation.dimensions.size(), std::size_t(5));
}

TEST(ModelBuilder, AcceptanceChecksGeometryAndFeatures) {
  const auto session = make_plate_with_hole();
  const GeometryObservation geometry{
      60.0 * 40.0 * 16.0 - 36.0 * std::numbers::pi_v<double> * 16.0,
      {0, 0, 0, 60, 40, 16}, 1};
  const auto observation = session.observe(geometry);
  AcceptanceCriteria criteria;
  criteria.bounds = std::array<double, 6>{0, 0, 0, 60, 40, 16};
  criteria.volume = geometry.volume;
  criteria.solids = 1;
  criteria.feature_counts = {{"sketch", 2}, {"extrusion", 1}, {"cut_through", 1}};
  EXPECT_TRUE(evaluate_acceptance(observation, criteria).ok);
  EXPECT_TRUE(observation.geometry);

  criteria.volume = 1;
  EXPECT_FALSE(evaluate_acceptance(observation, criteria).ok);
  criteria.volume = geometry.volume;
  criteria.bounds = std::array<double, 6>{0, 0, 0, 61, 40, 16};
  EXPECT_FALSE(evaluate_acceptance(observation, criteria).ok);
  criteria.bounds = std::array<double, 6>{0, 0, 0, 60, 40, 16};
  criteria.solids = 2;
  EXPECT_FALSE(evaluate_acceptance(observation, criteria).ok);
  criteria.solids = 1;
  criteria.feature_counts = {{"cut_through", 2}};
  EXPECT_FALSE(evaluate_acceptance(observation, criteria).ok);

  criteria.feature_counts = {{"cut_through", 1}};
  const auto without_geometry = session.observe();
  const auto missing = evaluate_acceptance(without_geometry, criteria);
  EXPECT_FALSE(missing.ok);
  EXPECT_FALSE(missing.failures.empty());
}

TEST(ModelBuilder, InvalidToolsRestoreTheSession) {
  ModelSession session;
  EXPECT_FALSE(session.apply(AddRectangleTool{"S1", 0, 0, 10, 10}).ok);
  EXPECT_TRUE(session.definition().features.empty());
  EXPECT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  EXPECT_FALSE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  EXPECT_FALSE(session.apply(AddRectangleTool{"S1", 0, 0, -1, 10}).ok);
  EXPECT_FALSE(session.apply(AddCircleTool{"missing", 0, 0, 1}).ok);
  EXPECT_FALSE(session.apply(AddLineTool{"S1", 0, 0, 0, 0}).ok);
  EXPECT_FALSE(session.apply(AddLineTool{"missing", 0, 0, 1, 1}).ok);
  EXPECT_FALSE(session.apply(AddArcTool{"S1", 0, 0, 0, 0, 90}).ok);
  EXPECT_FALSE(session.apply(AddArcTool{"S1", 0, 0, 5, 0, 0}).ok);
  EXPECT_FALSE(session.apply(AddPolylineTool{"S1", {{0, 0}, {1, 1}}, true}).ok);
  EXPECT_FALSE(session.apply(AddPolylineTool{"missing", {{0, 0}, {1, 1}}}).ok);
  EXPECT_FALSE(session.apply(ExtrudeTool{"S1", "B1", 0}).ok);
  EXPECT_FALSE(session.apply(CutThroughTool{"S1", "C1"}).ok);
  EXPECT_FALSE(session.apply(CreateSketchTool{
      "S2", SketchSupportRef::body_face("B1", BodyFace::kTop)}).ok);
  EXPECT_FALSE(session.apply(CutDepthTool{"S1", "C2", 1}).ok);
  EXPECT_EQ(session.definition().features.size(), 1);
  EXPECT_TRUE(std::holds_alternative<PartSketch>(
      session.definition().features.front().operation));
  EXPECT_EQ(session.names().size(), 1);
  EXPECT_TRUE(std::get<PartSketch>(
                  session.definition().features.front().operation)
                  .sketch.entities()
                  .empty());
}

TEST(ModelBuilder, CommitIsOneUndoAndIdempotent) {
  const auto session = make_plate_with_hole();
  Document document;
  ASSERT_TRUE(session.commit(document, "AI plate"));
  ASSERT_TRUE(document.part_definition());
  const auto revision = document.revision();
  ASSERT_TRUE(session.commit(document, "AI plate again"));
  EXPECT_EQ(document.revision(), revision);
  ASSERT_TRUE(document.undo());
  EXPECT_FALSE(document.part_definition());
  ASSERT_TRUE(document.redo());
  ASSERT_TRUE(document.part_definition());
  ModelSession empty;
  Document other;
  EXPECT_FALSE(empty.commit(other, "empty"));
}


TEST(ModelBuilder, ScriptImportStartsThePart) {
  ModelSession session;
  const auto result = session.apply(ScriptImportTool{"cube([10, 10, 10]);", 0});
  ASSERT_TRUE(result.ok) << result.error;
  EXPECT_EQ(result.name, "S1");
  const auto& definition = session.definition();
  ASSERT_EQ(definition.features.size(), std::size_t(1));
  const auto* script =
      std::get_if<PartScriptBody>(&definition.features.front().operation);
  ASSERT_TRUE(script);
  EXPECT_EQ(script->script, "cube([10, 10, 10]);");
  EXPECT_EQ(script->solid, 0);
  const auto observation = session.observe();
  ASSERT_EQ(observation.features.size(), std::size_t(1));
  EXPECT_EQ(observation.features.front().kind, "script");
  EXPECT_EQ(observation.features.front().name, "S1");
  EXPECT_EQ(observation.features.front().parameters.at("solid"), 0.0);
}

TEST(ModelBuilder, ScriptImportMustBeTheFirstTool) {
  ModelSession session;
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  const auto rejected =
      session.apply(ScriptImportTool{"cube([10, 10, 10]);", 0});
  EXPECT_FALSE(rejected.ok);
  EXPECT_EQ(session.definition().features.size(), std::size_t(1));
}

TEST(ModelBuilder, ScriptImportRejectsInvalidScript) {
  ModelSession session;
  const auto rejected =
      session.apply(ScriptImportTool{"cube([1, 2, 3);", 0});
  EXPECT_FALSE(rejected.ok);
  EXPECT_TRUE(session.definition().features.empty());
}


TEST(ModelBuilder, ScriptImportAllCreatesANamedLayout) {
  ModelSession session;
  const auto result = session.apply(ScriptImportTool{
      "cube([10,10,10]);\ntranslate([20,0,0]) cube([5,5,5]);", 0, true, 2});
  ASSERT_TRUE(result.ok) << result.error;
  EXPECT_EQ(result.name, "S2");
  const auto& definition = session.definition();
  ASSERT_EQ(definition.features.size(), std::size_t(2));
  const auto* first =
      std::get_if<PartScriptBody>(&definition.features[0].operation);
  const auto* second =
      std::get_if<PartScriptBody>(&definition.features[1].operation);
  ASSERT_TRUE(first);
  ASSERT_TRUE(second);
  EXPECT_EQ(first->solid, 0);
  EXPECT_EQ(second->solid, 1);
  const auto observation = session.observe();
  ASSERT_EQ(observation.features.size(), std::size_t(2));
  EXPECT_EQ(observation.features[0].name, "S1");
  EXPECT_EQ(observation.features[1].name, "S2");
  EXPECT_EQ(observation.features[1].kind, "script");
}


TEST(ModelBuilder, SeedAndReviseReplacesThePart) {
  ModelSession first;
  ASSERT_TRUE(first.apply(ScriptImportTool{"cube([10,10,10]);", 0}).ok);
  ModelSession chat;
  chat.seed(first.definition());
  const auto revised = chat.apply(ScriptReviseTool{"cube([20,20,20]);", 0});
  ASSERT_TRUE(revised.ok) << revised.error;
  const auto& definition = chat.definition();
  ASSERT_EQ(definition.features.size(), std::size_t(1));
  const auto* script =
      std::get_if<PartScriptBody>(&definition.features.front().operation);
  ASSERT_TRUE(script);
  EXPECT_EQ(script->script, "cube([20,20,20]);");
  EXPECT_EQ(chat.observe().features.front().kind, "script");
}

TEST(ModelBuilder, ReviseNeedsAnExistingPart) {
  ModelSession session;
  const auto rejected = session.apply(ScriptReviseTool{"cube([20,20,20]);", 0});
  EXPECT_FALSE(rejected.ok);
  EXPECT_TRUE(session.definition().features.empty());
}


TEST(ModelBuilder, ScriptImportReplacesASeededPart) {
  ModelSession first;
  ASSERT_TRUE(first.apply(ScriptImportTool{"cube([10,10,10]);", 0}).ok);
  ModelSession chat;
  chat.seed(first.definition());
  const auto replaced =
      chat.apply(ScriptImportTool{"cube([20,20,20]);", 0});
  ASSERT_TRUE(replaced.ok) << replaced.error;
  ASSERT_EQ(chat.definition().features.size(), std::size_t(1));
  const auto* script =
      std::get_if<PartScriptBody>(&chat.definition().features.front().operation);
  ASSERT_TRUE(script);
  EXPECT_EQ(script->script, "cube([20,20,20]);");
}

}  // namespace
}  // namespace sketchcad
