#include "sketchcad/ai_provider.h"
#include "sketchcad/model_builder.h"
#include "sketchcad/part_rebuild.h"

#include <gtest/gtest.h>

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
      : response_(std::move(response)) {}
  ProviderResponse complete(const ProviderRequest&) override { return response_; }

 private:
  ProviderResponse response_;
};

GeometryObservation geometry_of(const PartBuild& build) {
  return {build.body.volume, build.body.bounds, 1};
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

TEST(ModelBuilderGeometry, MockAgentBuildsRoundedCubeForAcceptance) {
  ProviderResponse response;
  response.done = true;
  response.text = "cube complete";
  response.calls = {
      {"sketch.create",
       R"({"name":"S1","support":{"kind":"plane","plane":"xy"}})"},
      {"sketch.rectangle",
       R"({"sketch":"S1","x":0,"y":0,"width":30,"height":30})"},
      {"feature.extrude", R"({"sketch":"S1","height":30,"name":"B1"})"},
      {"feature.fillet_all", R"({"radius":3,"name":"F1"})"},
      {"sketch.create",
       R"({"name":"S2","support":{"kind":"body","body":"F1","face":"right"}})"},
      {"sketch.circle", R"({"sketch":"S2","x":0,"y":0,"radius":6})"},
      {"feature.cut_through", R"({"sketch":"S2","name":"C1"})"},
      {"sketch.create",
       R"({"name":"S3","support":{"kind":"body","body":"C1","face":"top"}})"},
      {"sketch.circle", R"({"sketch":"S3","x":0,"y":0,"radius":4})"},
      {"feature.cut_depth", R"({"sketch":"S3","depth":1,"name":"C2"})"},
  };
  ScriptedProvider provider(std::move(response));
  ModelSession session;
  AiModelAgent agent(provider, session);
  const auto result = agent.run("rounded cube with a side hole and top engraving");
  ASSERT_TRUE(result.ok) << result.text;
  const auto built = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(built));
  const auto& body = std::get<PartBuild>(built).body;
  EXPECT_GT(body.volume, 20000.0);
  EXPECT_LT(body.volume, 27000.0);
  EXPECT_NEAR(body.bounds[3], 30, 1e-6);
  EXPECT_NEAR(body.bounds[4], 30, 1e-6);
  EXPECT_NEAR(body.bounds[5], 30, 1e-6);
}

}  // namespace
}  // namespace sketchcad
