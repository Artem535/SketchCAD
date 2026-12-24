#include "sketchcad/house_component.h"

#include <gtest/gtest.h>

#include <array>
#include <filesystem>
#include <fstream>
#include <string>
#include <variant>
#include <vector>

#include "sketchcad/part_definition.h"
#include "sketchcad/project_io.h"

namespace sketchcad {
namespace {

std::string model_bytes() {
  PartDefinition part;
  part.features.push_back({1, PartBoxPrimitive{0, {0, 0, 0}, {10, 10, 10}}});
  part.parameters = {{"width", "100"}, {"depth", "200"}};
  PartParameterSpec width;
  width.name = "width";
  width.label = "Width";
  width.unit = "mm";
  width.type = PartParameterType::kLength;
  width.role = PartParameterRole::kInput;
  PartParameterSpec depth = width;
  depth.name = "depth";
  depth.label = "Depth";
  part.parameter_specs = {width, depth};
  ProjectData project;
  project.part = std::move(part);
  const auto encoded = encode_project(project);
  return encoded ? *encoded : std::string();
}

void write_text(const std::filesystem::path& path, const std::string& text) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream file(path, std::ios::binary);
  file.write(text.data(), static_cast<std::streamsize>(text.size()));
}

class TempLibrary {
 public:
  TempLibrary()
      : root_(std::filesystem::temp_directory_path() /
              ("sketchcad_component_test_" + std::to_string(++counter_))) {
    std::filesystem::create_directories(root_);
  }
  ~TempLibrary() {
    std::error_code error;
    std::filesystem::remove_all(root_, error);
  }
  const std::filesystem::path& root() const { return root_; }

  void add(const std::string& directory, const std::string& manifest,
           bool with_source = true) {
    const auto dir = root_ / directory;
    write_text(dir / "component.json", manifest);
    if (with_source) write_text(dir / "model.sketchcad", model_bytes());
  }

 private:
  static inline int counter_ = 0;
  std::filesystem::path root_;
};

std::string manifest(const std::string& id, const std::string& version,
                     const std::string& extra = "") {
  return R"({"id":")" + id + R"(","version":")" + version +
         R"(","title":"Test component","category":"test","source":"model.sketchcad")" +
         (extra.empty() ? "" : "," + extra) + "}";
}

std::string uses(const std::vector<std::pair<std::string, std::string>>& items,
                 const std::vector<std::string>& dependency_ids = {}) {
  std::string result = R"("uses":[)";
  for (std::size_t i = 0; i < items.size(); ++i) {
    if (i) result += ",";
    const std::string& component =
        i < dependency_ids.size() ? dependency_ids[i] : items[i].second;
    result += R"({"id":")" + items[i].first + R"(","component":")" + component +
              R"(","version":"1.0.0"})";
  }
  result += "]";
  return result;
}

const HouseComponentError& error_of(
    const std::variant<HouseComponentLibrary, HouseComponentError>& result) {
  return std::get<HouseComponentError>(result);
}

TEST(HouseComponentTest, LoadsParametersFromModelSource) {
  TempLibrary library;
  library.add("roof/gable",
              manifest("roof.gable", "1.0.0",
                       R"("anchors":[{"id":"support","origin":[0,0,0],)"
                       R"("x":[1,0,0],"y":[0,1,0],"z":[0,0,1]}],)"
                       R"("material_slots":["roof","fascia"])"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << error_of(loaded).message;
  const auto& components = std::get<HouseComponentLibrary>(loaded).components();
  ASSERT_EQ(components.size(), 1u);
  const HouseComponentDefinition& definition = components.front();
  EXPECT_EQ(definition.id, "roof.gable");
  EXPECT_EQ(definition.version, "1.0.0");
  ASSERT_EQ(definition.parameters.size(), 2u);
  EXPECT_EQ(definition.parameters[0].name, "width");
  EXPECT_EQ(definition.parameters[0].type, PartParameterType::kLength);
  EXPECT_EQ(definition.parameters[1].name, "depth");
  EXPECT_DOUBLE_EQ(definition.parameter_defaults.at("width"), 100.0);
  EXPECT_DOUBLE_EQ(definition.parameter_defaults.at("depth"), 200.0);
  ASSERT_EQ(definition.anchors.size(), 1u);
  EXPECT_EQ(definition.anchors[0].id, "support");
  EXPECT_EQ(definition.material_slots,
            (std::vector<std::string>{"roof", "fascia"}));
}

TEST(HouseComponentTest, AllowsMultipleVersionsAndFindsExact) {
  TempLibrary library;
  library.add("roof/v1", manifest("roof.gable", "1.0.0"));
  library.add("roof/v2", manifest("roof.gable", "1.1.0"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << error_of(loaded).message;
  const auto& components = std::get<HouseComponentLibrary>(loaded);
  ASSERT_EQ(components.components().size(), 2u);
  ASSERT_NE(components.find("roof.gable", "1.1.0"), nullptr);
  EXPECT_EQ(components.find("roof.gable", "1.1.0")->version, "1.1.0");
  EXPECT_EQ(components.find("roof.gable", "9.9.9"), nullptr);
}

TEST(HouseComponentTest, RejectsDuplicateIdVersion) {
  TempLibrary library;
  library.add("roof/a", manifest("roof.gable", "1.0.0"));
  library.add("roof/b", manifest("roof.gable", "1.0.0"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentError>(loaded));
  EXPECT_NE(error_of(loaded).message.find("duplicate"), std::string::npos);
}

TEST(HouseComponentTest, RejectsMissingSource) {
  TempLibrary library;
  library.add("roof/gable", manifest("roof.gable", "1.0.0"), false);
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentError>(loaded));
  EXPECT_NE(error_of(loaded).message.find("cannot read"), std::string::npos);
}

TEST(HouseComponentTest, RejectsSourceEscapingRoot) {
  TempLibrary library;
  library.add("roof/gable",
              R"({"id":"roof.gable","version":"1.0.0","title":"Bad",)"
              R"("category":"test","source":"../model.sketchcad"})",
              false);
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentError>(loaded));
  EXPECT_NE(error_of(loaded).message.find("source"), std::string::npos);
}

TEST(HouseComponentTest, RejectsInvalidManifest) {
  TempLibrary library;
  library.add("roof/gable",
              R"({"id":"roof.gable","version":"1.0.0","title":"Bad",)"
              R"("category":"test","source":"model.sketchcad","unknown":1})");
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentError>(loaded));
  EXPECT_NE(error_of(loaded).message.find("manifest"), std::string::npos);
}

TEST(HouseComponentTest, RejectsInvalidAnchor) {
  TempLibrary library;
  library.add("roof/gable",
              manifest("roof.gable", "1.0.0",
                       R"("anchors":[{"id":"support","origin":[0,0,0],)"
                       R"("x":[2,0,0],"y":[0,1,0],"z":[0,0,1]}])"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentError>(loaded));
  EXPECT_NE(error_of(loaded).message.find("anchor"), std::string::npos);
}

TEST(HouseComponentTest, RejectsUnknownDependency) {
  TempLibrary library;
  library.add("roof/gable", manifest("roof.gable", "1.0.0",
                                     uses({{"fascia", "trim.missing"}})));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentError>(loaded));
  EXPECT_NE(error_of(loaded).message.find("dependency"), std::string::npos);
}

TEST(HouseComponentTest, RejectsDependencyCycle) {
  TempLibrary library;
  library.add("a", manifest("roof.a", "1.0.0", uses({{"b", "roof.b"}})));
  library.add("b", manifest("roof.b", "1.0.0", uses({{"a", "roof.a"}})));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentError>(loaded));
  EXPECT_NE(error_of(loaded).message.find("cycle"), std::string::npos);
}

TEST(HouseComponentTest, RejectsDuplicateAlias) {
  TempLibrary library;
  library.add("trim/fascia", manifest("trim.fascia", "1.0.0"));
  library.add(
      "roof/gable",
      manifest("roof.gable", "1.0.0",
               uses({{"fascia", "trim.fascia"}, {"fascia", "trim.fascia"}})));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentError>(loaded));
  EXPECT_NE(error_of(loaded).message.find("alias"), std::string::npos);
}

TEST(HouseComponentTest, LoadsExistingHouseObject) {
  const std::filesystem::path source =
      std::filesystem::path(SKETCHCAD_SOURCE_DIR) /
      "examples/house-objects/roof_gable_y.sketchcad";
  ASSERT_TRUE(std::filesystem::exists(source));
  TempLibrary library;
  std::filesystem::create_directories(library.root() / "roof");
  std::filesystem::copy_file(source,
                             library.root() / "roof" / "model.sketchcad");
  write_text(library.root() / "roof" / "component.json",
             manifest("roof.gable", "1.0.0"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << error_of(loaded).message;
  const auto* definition =
      std::get<HouseComponentLibrary>(loaded).find("roof.gable", "1.0.0");
  ASSERT_NE(definition, nullptr);
  EXPECT_FALSE(definition->parameters.empty());
}

TEST(HouseComponentTest, LoadsParametricAnchor) {
  TempLibrary library;
  library.add("roof/gable",
              manifest("roof.gable", "1.0.0",
                       R"("anchors":[{"id":"ridge",)"
                       R"("origin_expr":["width / 2","0","0"],)"
                       R"("x":[1,0,0],"y":[0,1,0],"z":[0,0,1]}])"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << error_of(loaded).message;
  const HouseComponentDefinition& definition =
      std::get<HouseComponentLibrary>(loaded).components().front();
  ASSERT_EQ(definition.anchors.size(), 1u);
  EXPECT_EQ(definition.anchors.front().id, "ridge");
  ASSERT_TRUE(definition.anchors.front().origin_expressions.has_value());
  EXPECT_EQ((*definition.anchors.front().origin_expressions)[0], "width / 2");
  EXPECT_DOUBLE_EQ(definition.anchors.front().origin[0], 50.0);
}

TEST(HouseComponentTest, RejectsParametricAnchorErrors) {
  TempLibrary library;
  library.add("broken",
              manifest("roof.broken", "1.0.0",
                       R"("anchors":[{"id":"ridge",)"
                       R"("origin_expr":["bogus","0","0"],)"
                       R"("x":[1,0,0],"y":[0,1,0],"z":[0,0,1]}])"));
  const auto bad_expression = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentError>(bad_expression));
  EXPECT_NE(error_of(bad_expression).message.find("anchor"), std::string::npos);

  TempLibrary duplicate;
  duplicate.add("duplicate",
                manifest("roof.duplicate", "1.0.0",
                         R"("anchors":[{"id":"ridge","origin":[0,0,0],)"
                         R"("origin_expr":["width / 2","0","0"],)"
                         R"("x":[1,0,0],"y":[0,1,0],"z":[0,0,1]}])"));
  const auto both = load_house_component_library(duplicate.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentError>(both));
  EXPECT_NE(error_of(both).message.find("anchor"), std::string::npos);
}

TEST(HouseComponentTest, RejectsDuplicateLegacyObjectMapping) {
  TempLibrary library;
  library.add("a", manifest("a.component", "1.0.0",
                            R"("legacy_object_id":"window")"));
  library.add("b", manifest("b.component", "1.0.0",
                            R"("legacy_object_id":"window")"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentError>(loaded));
  EXPECT_NE(error_of(loaded).message.find("legacy_object_id"),
            std::string::npos);
}

}  // namespace
}  // namespace sketchcad
