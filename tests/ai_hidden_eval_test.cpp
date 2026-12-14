#include "sketchcad/ai_provider.h"
#include "sketchcad/model_builder.h"
#include "sketchcad/sketch_pattern.h"
#include "sketchcad/part_rebuild.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#ifndef SKETCHCAD_SOURCE_DIR
#error "SKETCHCAD_SOURCE_DIR is required"
#endif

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

std::string escape_json(const std::string& text) {
  std::string result;
  result.reserve(text.size() + 32);
  for (const char value : text) {
    switch (value) {
      case '\\': result += "\\\\"; break;
      case '"': result += "\\\""; break;
      case '\n': result += "\\n"; break;
      case '\r': result += "\\r"; break;
      case '\t': result += "\\t"; break;
      default: result += value; break;
    }
  }
  return result;
}

TEST(HiddenEval, SpeakerEnclosureGeometry) {
  std::ifstream input(std::string(SKETCHCAD_SOURCE_DIR) +
                      "/tests/fixtures/enclosure-v3.scad");
  ASSERT_TRUE(input);
  const std::string script((std::istreambuf_iterator<char>(input)),
                           std::istreambuf_iterator<char>());
  ASSERT_FALSE(script.empty());

  ProviderResponse response;
  response.done = true;
  response.text =
      "DESIGN BRIEF\n1. Requirements: 210x300x210 column, two sections.\n"
      "2. Parts: two sections, baffle, three ports.\n"
      "3. Interfaces: 147 cutout, terminal, port, inserts.\n"
      "4. Print: open top, 220 mm bed.\n5. Verify: six solids, bed fit.";
  response.calls = {{"script_import",
                     "{\"script\":\"" + escape_json(script) +
                         "\",\"all\":true,\"count\":6}"}};
  ScriptedProvider provider({response});
  ModelSession session;
  const auto validator = [](const PartDefinition& definition) -> GeometryCheck {
    const auto built = rebuild_part(definition);
    if (const auto* build = std::get_if<PartBuild>(&built)) {
      return GeometryCheck{
          true, {},
          GeometryObservation{build->body.volume, build->body.bounds,
                              static_cast<int>(build->bodies.size())}};
    }
    return GeometryCheck{false, "rebuild failed", std::nullopt};
  };
  AiModelAgent agent(provider, session, validator);
  const auto result = agent.run(
      "printed speaker enclosure 210x300x210, two 150 mm sections", 2);
  ASSERT_TRUE(result.ok) << result.text;
  EXPECT_NE(result.text.find("DESIGN BRIEF"), std::string::npos);
  const auto built = rebuild_part(session.definition());
  ASSERT_TRUE(std::holds_alternative<PartBuild>(built));
  const auto& build = std::get<PartBuild>(built);
  ASSERT_EQ(build.bodies.size(), std::size_t(6));
  EXPECT_NEAR(build.body.volume, 4078424.0, 5000.0);
  for (const auto& body : build.bodies) {
    EXPECT_LE(body.bounds[3] - body.bounds[0], 220.5);
    EXPECT_LE(body.bounds[4] - body.bounds[1], 220.5);
    EXPECT_LE(body.bounds[5] - body.bounds[2], 220.5);
  }
  EXPECT_NEAR(build.bodies.front().bounds[3] - build.bodies.front().bounds[0],
              210.0, 0.5);
  EXPECT_NEAR(build.bodies.front().bounds[4] - build.bodies.front().bounds[1],
              210.0, 0.5);
}


TEST(HiddenEval, ExposesEveryFidgetTool) {
  std::vector<std::string> names;
  for (const auto& schema : model_tool_schema()) names.push_back(schema.name);
  for (const char* expected :
       {"solid_helix", "sketch_pattern", "sketch_fill", "sketch_import",
        "feature_text", "set_clearance", "script_import", "script_revise"})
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
