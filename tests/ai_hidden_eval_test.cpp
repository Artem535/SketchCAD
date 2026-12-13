#include "sketchcad/ai_provider.h"
#include "sketchcad/part_rebuild.h"

#include <gtest/gtest.h>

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

}  // namespace
}  // namespace sketchcad
