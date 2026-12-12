#include "sketchcad/ai_provider.h"
#include "sketchcad/model_builder.h"
#include "sketchcad/part_rebuild.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace sketchcad {
namespace {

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

class ScriptedProvider final : public AiProvider {
 public:
  explicit ScriptedProvider(ProviderResponse response)
      : responses_{std::move(response)} {}
  explicit ScriptedProvider(std::vector<ProviderResponse> responses)
      : responses_(std::move(responses)) {}
  ProviderResponse complete(const ProviderRequest&) override {
    if (responses_.empty()) return {};
    auto response = std::move(responses_.front());
    responses_.erase(responses_.begin());
    return response;
  }

 private:
  std::vector<ProviderResponse> responses_;
};

GeometryObservation geometry_of(const PartBuild& build) {
  return {build.body.volume, build.body.bounds, 1};
}

GeometryCheck geometry_check(const PartDefinition& definition) {
  const bool has_solid = std::any_of(
      definition.features.begin(), definition.features.end(),
      [](const PartFeature& feature) {
        return !std::holds_alternative<PartSketch>(feature.operation);
      });
  if (!has_solid) return {true, {}, std::nullopt};
  const auto built = rebuild_part(definition);
  if (const auto* build = std::get_if<PartBuild>(&built))
    return {true, {}, std::optional<GeometryObservation>(geometry_of(*build))};
  const auto& failure = std::get<PartFailure>(built);
  return {false,
          "rebuild failed at feature " + std::to_string(failure.feature),
          std::nullopt};
}

TEST(ModelBuilderGeometry, PlateWithHoleBuildsExactVolumeAndCommitsOnce) {
  const auto session = make_plate_with_hole();
  const auto built = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(built));
  const auto& body = std::get<PartBuild>(built).body;
  const double expected = 60.0 * 40.0 * 16.0 -
                          36.0 * std::numbers::pi_v<double> * 16.0;
  EXPECT_NEAR(body.volume, expected, 1e-3);
  const auto observation = session.observe(geometry_of(std::get<PartBuild>(built)));
  AcceptanceCriteria criteria;
  criteria.bounds = std::array<double, 6>{0, 0, 0, 60, 40, 16};
  criteria.volume = expected;
  criteria.solids = 1;
  criteria.feature_counts = {{"sketch", 2}, {"extrusion", 1}, {"cut_through", 1}};
  const auto acceptance = evaluate_acceptance(observation, criteria);
  EXPECT_TRUE(acceptance.ok) << (acceptance.failures.empty()
                                     ? std::string{}
                                     : acceptance.failures.front());

  Document document;
  ASSERT_TRUE(session.commit(document, "AI plate"));
  const auto revision = document.revision();
  ASSERT_TRUE(session.commit(document, "AI plate again"));
  EXPECT_EQ(document.revision(), revision);
  ASSERT_TRUE(document.undo());
  EXPECT_FALSE(document.part_definition());
}


TEST(ModelBuilderGeometry, ParametricPlateFollowsItsParameter) {
  ModelSession session;
  ASSERT_TRUE(session.apply(SetParameterTool{"h", "8"}).ok);
  ASSERT_TRUE(
      session
          .apply(CreateSketchTool{"S1", SketchSupportRef::plane(SketchPlane::kXy)})
          .ok);
  ASSERT_TRUE(session.apply(AddRectangleTool{"S1", -30, -20, 60, 40}).ok);
  ASSERT_TRUE(session
                  .apply(ExtrudeTool{"S1", "B1",
                                     Length(std::string("h*2"))})
                  .ok);
  const auto first = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(first));
  EXPECT_NEAR(std::get<PartBuild>(first).body.volume, 60 * 40 * 16, 1e-4);

  ASSERT_TRUE(session.apply(SetParameterTool{"h", "10"}).ok);
  const auto second = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(second));
  EXPECT_NEAR(std::get<PartBuild>(second).body.volume, 60 * 40 * 20, 1e-4);

  const auto before = session.definition();
  EXPECT_FALSE(session.apply(SetParameterTool{"h", "missing+1"}).ok);
  EXPECT_EQ(session.definition(), before);
}

TEST(ModelBuilderGeometry, FormulaHeightNeedsTheParameterFirst) {
  ModelSession session;
  ASSERT_TRUE(
      session
          .apply(CreateSketchTool{"S1", SketchSupportRef::plane(SketchPlane::kXy)})
          .ok);
  ASSERT_TRUE(session.apply(AddRectangleTool{"S1", -30, -20, 60, 40}).ok);
  const auto before = session.definition();
  EXPECT_FALSE(session
                   .apply(ExtrudeTool{"S1", "B1",
                                      Length(std::string("h*2"))})
                   .ok);
  EXPECT_EQ(session.definition(), before);
  ASSERT_TRUE(session.apply(SetParameterTool{"h", "8"}).ok);
  EXPECT_TRUE(session
                  .apply(ExtrudeTool{"S1", "B1",
                                     Length(std::string("h*2"))})
                  .ok);
}

TEST(ModelBuilderGeometry, RoundedCubeWithSideHoleBuildsOneBody) {
  const auto session = make_cube_with_side_hole_and_engraving();
  const auto built = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(built));
  const auto& body = std::get<PartBuild>(built).body;
  EXPECT_GT(body.volume, 0);
  EXPECT_LT(body.volume, 27000.0);
  EXPECT_GT(body.volume, 20000.0);
  EXPECT_NEAR(body.bounds[0], 0, 1e-6);
  EXPECT_NEAR(body.bounds[1], 0, 1e-6);
  EXPECT_NEAR(body.bounds[2], 0, 1e-6);
  EXPECT_NEAR(body.bounds[3], 30, 1e-6);
  EXPECT_NEAR(body.bounds[4], 30, 1e-6);
  EXPECT_NEAR(body.bounds[5], 30, 1e-6);
  const auto observation = session.observe(geometry_of(std::get<PartBuild>(built)));
  AcceptanceCriteria criteria;
  criteria.bounds = std::array<double, 6>{0, 0, 0, 30, 30, 30};
  criteria.solids = 1;
  criteria.feature_counts = {{"sketch", 3},
                             {"extrusion", 1},
                             {"fillet_all", 1},
                             {"cut_through", 1},
                             {"cut_depth", 1}};
  const auto acceptance = evaluate_acceptance(observation, criteria);
  EXPECT_TRUE(acceptance.ok) << (acceptance.failures.empty()
                                     ? std::string{}
                                     : acceptance.failures.front());

  Document document;
  ASSERT_TRUE(session.commit(document, "AI cube"));
  ASSERT_TRUE(document.undo());
  EXPECT_FALSE(document.part_definition());
}

TEST(ModelBuilderGeometry, PlateWithPolylineChevronCutBuildsOneBody) {
  ModelSession session;
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  ASSERT_TRUE(session.apply(AddRectangleTool{"S1", 0, 0, 60, 40}).ok);
  ASSERT_TRUE(session.apply(ExtrudeTool{"S1", "B1", 16}).ok);
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S2", SketchSupportRef::body_face("B1", BodyFace::kTop)}).ok);
  ASSERT_TRUE(session.apply(
      AddPolylineTool{"S2",
                      {{-10, -10}, {5, 0}, {-10, 10}, {-5, 10}, {10, 0}, {-5, -10}},
                      true})
                  .ok);
  ASSERT_TRUE(session.apply(CutDepthTool{"S2", "C1", 2}).ok);

  const auto built = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(built));
  const auto& body = std::get<PartBuild>(built).body;
  EXPECT_NEAR(body.volume, 60.0 * 40.0 * 16.0 - 100.0 * 2.0, 1.0);
  EXPECT_NEAR(body.bounds[0], 0, 1e-6);
  EXPECT_NEAR(body.bounds[1], 0, 1e-6);
  EXPECT_NEAR(body.bounds[2], 0, 1e-6);
  EXPECT_NEAR(body.bounds[3], 60, 1e-6);
  EXPECT_NEAR(body.bounds[4], 40, 1e-6);
  EXPECT_NEAR(body.bounds[5], 16, 1e-6);

  const auto observation = session.observe(geometry_of(std::get<PartBuild>(built)));
  AcceptanceCriteria criteria;
  criteria.bounds = std::array<double, 6>{0, 0, 0, 60, 40, 16};
  criteria.volume = 60.0 * 40.0 * 16.0 - 100.0 * 2.0;
  criteria.solids = 1;
  criteria.feature_counts = {{"sketch", 2}, {"extrusion", 1}, {"cut_depth", 1}};
  const auto acceptance = evaluate_acceptance(observation, criteria);
  EXPECT_TRUE(acceptance.ok) << (acceptance.failures.empty()
                                     ? std::string{}
                                     : acceptance.failures.front());
}

TEST(ModelBuilderGeometry, MockAgentBuildsRoundedCubeForAcceptance) {
  ProviderResponse response;
  response.done = true;
  response.text = "cube complete";
  response.calls = {
      {"sketch_create", R"({"name":"S1","plane":"xy"})"},
      {"sketch_rectangle",
       R"({"sketch":"S1","x":0,"y":0,"width":30,"height":30})"},
      {"feature_extrude", R"({"sketch":"S1","height":30,"name":"B1"})"},
      {"feature_fillet_all", R"({"radius":3,"name":"F1"})"},
      {"sketch_create_on_body",
       R"({"name":"S2","body":"F1","face":"right"})"},
      {"sketch_circle", R"({"sketch":"S2","x":0,"y":0,"radius":6})"},
      {"feature_cut_through", R"({"sketch":"S2","name":"C1"})"},
      {"sketch_create_on_body",
       R"({"name":"S3","body":"C1","face":"top"})"},
      {"sketch_circle", R"({"sketch":"S3","x":0,"y":0,"radius":4})"},
      {"feature_cut_depth", R"({"sketch":"S3","depth":1,"name":"C2"})"},
  };
  ScriptedProvider provider(std::move(response));
  ModelSession session;
  AiModelAgent agent(provider, session, geometry_check);
  const auto result = agent.run("rounded cube with a side hole and top engraving");
  ASSERT_TRUE(result.ok) << result.text;
  ASSERT_TRUE(result.observation.geometry);
  EXPECT_GT(result.observation.geometry->volume, 20000.0);
  const auto built = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(built));
  const auto& body = std::get<PartBuild>(built).body;
  EXPECT_GT(body.volume, 20000.0);
  EXPECT_LT(body.volume, 27000.0);
  EXPECT_NEAR(body.bounds[3], 30, 1e-6);
  EXPECT_NEAR(body.bounds[4], 30, 1e-6);
  EXPECT_NEAR(body.bounds[5], 30, 1e-6);
}

TEST(ModelBuilderGeometry, AgentRollsBackImpossibleFilletWithRealGeometry) {
  ProviderResponse bad;
  bad.calls = {
      {"sketch_create", R"({"name":"S1","plane":"xy"})"},
      {"sketch_rectangle",
       R"({"sketch":"S1","x":0,"y":0,"width":30,"height":30})"},
      {"feature_extrude", R"({"sketch":"S1","height":30,"name":"B1"})"},
      {"feature_fillet_all", R"({"radius":100,"name":"F1"})"}};
  ProviderResponse good;
  good.done = true;
  good.calls = {{"feature_fillet_all", R"({"radius":3,"name":"F1"})"}};
  ScriptedProvider provider(
      std::vector<ProviderResponse>{std::move(bad), std::move(good)});
  ModelSession session;
  AiModelAgent agent(provider, session, geometry_check);
  const auto result = agent.run("rounded cube", 3);
  ASSERT_TRUE(result.ok) << result.text;
  EXPECT_EQ(result.steps, 2);
  EXPECT_EQ(result.errors.size(), 1u);
  EXPECT_EQ(session.definition().features.size(), 3u);
  ASSERT_TRUE(result.observation.geometry);
  EXPECT_GT(result.observation.geometry->volume, 20000.0);
  EXPECT_LT(result.observation.geometry->volume, 27000.0);
}

}  // namespace
}  // namespace sketchcad
