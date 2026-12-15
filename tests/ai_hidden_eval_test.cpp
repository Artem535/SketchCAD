#include "sketchcad/ai_provider.h"
#include "sketchcad/model_builder.h"
#include "sketchcad/sketch_pattern.h"
#include "sketchcad/part_rebuild.h"
#include "sketchcad/script_model.h"
#include "sketchcad/script_rebuild.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace sketchcad {
namespace {

class ScriptedProvider final : public AiProvider {
 public:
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

TEST(HiddenEval, ExposesEveryFidgetTool) {
  std::vector<std::string> names;
  for (const auto& schema : model_tool_schema()) names.push_back(schema.name);
  for (const char* expected :
       {"solid_helix", "sketch_pattern", "sketch_fill", "sketch_honeycomb",
        "sketch_import", "feature_text", "set_clearance", "script_import",
        "script_revise"})
    EXPECT_NE(std::find(names.begin(), names.end(), expected), names.end())
        << expected;
}

TEST(HiddenEval, AgentBuildsABodyAndDebossesText) {
  ProviderResponse build;
  build.done = false;
  build.text = "DESIGN BRIEF: 40x20x10 block with PASTA.";
  build.calls = {
      {"script_import", R"({"script":"cube([40, 20, 10]);","solid":0})"},
      {"feature_text",
       R"({"text":"PASTA","height":6,"depth":1})"},
  };
  ProviderResponse done;
  done.done = true;
  done.text = "DESIGN BRIEF complete.";
  ScriptedProvider provider({build, done});
  ModelSession session;
  const auto validator = [](const PartDefinition& definition) -> GeometryCheck {
    const auto built = rebuild_part(definition);
    if (const auto* value = std::get_if<PartBuild>(&built))
      return GeometryCheck{
          true, {},
          GeometryObservation{value->body.volume, value->body.bounds,
                              static_cast<int>(value->bodies.size())}};
    return GeometryCheck{false, "rebuild failed", std::nullopt};
  };
  AiModelAgent agent(provider, session, validator);
  const auto result = agent.run("block with PASTA text", 3);
  ASSERT_TRUE(result.ok) << result.text;
  EXPECT_EQ(session.definition().features.size(), std::size_t(3));
  const auto built = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(built));
  EXPECT_LT(std::get<PartBuild>(built).body.volume, 40.0 * 20.0 * 10.0);
}

TEST(HiddenEval, AgentImportsRealMultiBodyScript) {
  ProviderResponse layout;
  layout.done = true;
  layout.text = "two-part layout";
  layout.calls = {
      {"script_import",
       R"({"script":"cube([20,10,10]); translate([30,0,0]) cube([10,10,10]);","solid":1})"},
  };
  ScriptedProvider provider({layout});
  ModelSession session;
  const auto validator = [](const PartDefinition& definition) -> GeometryCheck {
    const auto built = rebuild_part(definition);
    if (const auto* value = std::get_if<PartBuild>(&built))
      return GeometryCheck{true, {},
                           GeometryObservation{
                               value->body.volume, value->body.bounds,
                               static_cast<int>(value->bodies.size())}};
    return GeometryCheck{false, "rebuild failed", std::nullopt};
  };
  AiModelAgent agent(provider, session, validator);
  agent.set_script_body_counter([](const std::string& text) {
    const auto parsed = parse_script(text);
    if (const auto* failure = std::get_if<ScriptFailure>(&parsed))
      return ScriptBodyCount{0, failure->message};
    const auto built = build_script_model(std::get<ScriptProgram>(parsed));
    if (const auto* failure = std::get_if<ScriptFailure>(&built))
      return ScriptBodyCount{0, failure->message};
    return ScriptBodyCount{
        static_cast<int>(std::get<ScriptBuild>(built).solids.size()), {}};
  });
  const auto result = agent.run("two-part layout", 2);
  ASSERT_TRUE(result.ok) << result.text;
  ASSERT_EQ(session.definition().features.size(), std::size_t(2));
  const auto built = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(built));
  const auto& value = std::get<PartBuild>(built);
  ASSERT_EQ(value.bodies.size(), std::size_t(2));
  EXPECT_NEAR(value.bodies[0].volume, 20.0 * 10.0 * 10.0, 1e-6);
  EXPECT_NEAR(value.bodies[1].volume, 10.0 * 10.0 * 10.0, 1e-6);
  EXPECT_NEAR(value.bodies[0].bounds[3], 20.0, 1e-4);
  EXPECT_NEAR(value.bodies[1].bounds[0], 30.0, 1e-4);
  ASSERT_TRUE(result.observation.geometry);
  EXPECT_EQ(result.observation.geometry->solids, 2);
}

TEST(HiddenEval, PatternDuplicatesHoleProfiles) {
  ModelSession session;
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  ASSERT_TRUE(session.apply(AddRectangleTool{"S1", 0, 0, 40, 20}).ok);
  ASSERT_TRUE(session.apply(ExtrudeTool{"S1", "", Length(10)}).ok);
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S2", SketchSupportRef::body_face("B1", BodyFace::kTop)}).ok);
  ASSERT_TRUE(session.apply(AddCircleTool{"S2", 0, 0, 2}).ok);
  ASSERT_TRUE(session.apply(SketchPatternTool{"S2", 2, 2, 10, 8}).ok);
  ASSERT_EQ(session.definition().features.size(), std::size_t(4));
  const auto* pattern = std::get_if<PartSketchPattern>(
      &session.definition().features.back().operation);
  ASSERT_TRUE(pattern);
  EXPECT_EQ(pattern->seeds.size(), std::size_t(2));
}

TEST(HiddenEval, ClearanceChangesCutVolume) {
  ModelSession session;
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  ASSERT_TRUE(session.apply(AddRectangleTool{"S1", 0, 0, 40, 20}).ok);
  ASSERT_TRUE(session.apply(ExtrudeTool{"S1", "", Length(10)}).ok);
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S2", SketchSupportRef::body_face("B1", BodyFace::kTop)}).ok);
  ASSERT_TRUE(session.apply(AddCircleTool{"S2", 0, 0, 2}).ok);
  ASSERT_TRUE(session.apply(CutThroughTool{"S2", ""}).ok);
  const auto before = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(before));
  const double volume = std::get<PartBuild>(before).body.volume;
  ASSERT_TRUE(session.apply(SetClearanceTool{0.5}).ok);
  const auto after = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(after));
  EXPECT_LT(std::get<PartBuild>(after).body.volume, volume);
}

}  // namespace
}  // namespace sketchcad

namespace sketchcad {
namespace {

TEST(HiddenEval, AgentBuildsADiamondPerforatedCover) {
  ProviderResponse build;
  build.done = false;
  build.text = "DESIGN BRIEF: 80x60x6 cover with diamond perforation and AIR.";
  build.calls = {
      {"script_import", R"({"script":"cube([80,60,6]);","solid":0})"},
      {"sketch_create_on_body",
       R"({"name":"Boundary","body":"S1","face":"top"})"},
      {"sketch_rectangle",
       R"({"sketch":"Boundary","x":-35,"y":-25,"width":70,"height":50})"},
      {"sketch_fill",
       R"({"sketch":"Boundary","step_x":12,"step_y":12,"width":6,"height":6,"margin":2})"},
      {"feature_cut_through",
       R"({"sketch":"Fill1","name":"VentCut"})"},
      {"feature_text",
       R"({"text":"AIR","height":5,"depth":1,"raised":true})"},
  };
  ProviderResponse done;
  done.done = true;
  done.text = "DESIGN BRIEF complete.";
  ScriptedProvider provider({build, done});
  ModelSession session;
  const auto validator = [](const PartDefinition& definition) -> GeometryCheck {
    const auto built = rebuild_part(definition);
    if (const auto* value = std::get_if<PartBuild>(&built))
      return GeometryCheck{
          true, {},
          GeometryObservation{value->body.volume, value->body.bounds,
                              static_cast<int>(value->bodies.size())}};
    return GeometryCheck{false, "rebuild failed", std::nullopt};
  };
  AiModelAgent agent(provider, session, validator);
  const auto result = agent.run(
      "80x60x6 cover with a diamond perforation inside a 70x50 margin "
      "and AIR raised on the front", 3);
  ASSERT_TRUE(result.ok) << result.text;
  EXPECT_EQ(session.definition().features.size(), std::size_t(6));
  bool diamond_width = false;
  for (const auto& dimension : result.observation.dimensions) {
    if (dimension.kind == "diamond" && dimension.label == "width" &&
        std::abs(dimension.value - 6.0) < 1e-9 &&
        dimension.detail.find("count=15") != std::string::npos)
      diamond_width = true;
  }
  EXPECT_TRUE(diamond_width);
  const auto built = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(built));
  const auto& body = std::get<PartBuild>(built).body;
  EXPECT_LT(body.volume, 28800.0);
  EXPECT_GT(body.volume, 25000.0);
  EXPECT_NEAR(body.bounds[3] - body.bounds[0], 80.0, 1.0);
  EXPECT_NEAR(body.bounds[4] - body.bounds[1], 61.0, 1.0);
}

TEST(HiddenEval, HelixToolBuildsASolid) {
  ModelSession session;
  const auto applied = session.apply(HelixTool{10, 12, 60, 8, 3, true, ""});
  ASSERT_TRUE(applied.ok) << applied.error;
  const auto built = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(built));
  const auto& body = std::get<PartBuild>(built).body;
  EXPECT_GT(body.volume, 7000.0);
  EXPECT_NEAR(body.bounds[5] - body.bounds[2], 68.0, 1.0);
}

TEST(HiddenEval, ImportToolAppendsContoursToASketch) {
  const auto path = std::filesystem::temp_directory_path() / "fidget-eval.dxf";
  std::ofstream file(path);
  file << "0\nSECTION\n2\nENTITIES\n0\nCIRCLE\n10\n10\n20\n0\n40\n5\n"
          "0\nENDSEC\n0\nEOF\n";
  file.close();
  ModelSession session;
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  ASSERT_TRUE(session.apply(AddRectangleTool{"S1", 0, 0, 40, 20}).ok);
  ASSERT_TRUE(session.apply(
      SketchImportTool{"S1", path.string(), "dxf"}).ok);
  const auto* sketch =
      std::get_if<PartSketch>(&session.definition().features.front().operation);
  ASSERT_TRUE(sketch);
  EXPECT_GE(sketch->sketch.entities().size(), std::size_t(6));
}

}  // namespace
}  // namespace sketchcad
