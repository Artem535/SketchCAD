#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <variant>
#include <vector>

#include "sketchcad/house_component.h"
#include "sketchcad/part_definition.h"
#include "sketchcad/project_io.h"

namespace sketchcad {
namespace {

std::string model_bytes() {
  PartDefinition part;
  part.features.push_back({1, PartBoxPrimitive{0, {0, 0, 0}, {10, 10, 10}}});
  part.parameters = {
      {"width", "100"}, {"depth", "width * 2"}, {"helper", "width + 10"}};
  PartParameterSpec width;
  width.name = "width";
  width.label = "Width";
  width.unit = "mm";
  width.type = PartParameterType::kLength;
  width.role = PartParameterRole::kInput;
  width.minimum = 50.0;
  width.maximum = 1000.0;
  PartParameterSpec depth = width;
  depth.name = "depth";
  depth.label = "Depth";
  depth.role = PartParameterRole::kDerived;
  depth.minimum.reset();
  depth.maximum.reset();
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
              ("sketchcad_component_eval_test_" + std::to_string(++counter_))) {
    std::filesystem::create_directories(root_);
  }
  ~TempLibrary() {
    std::error_code error;
    std::filesystem::remove_all(root_, error);
  }
  const std::filesystem::path& root() const { return root_; }

  void add(const std::string& directory, const std::string& manifest) {
    const auto dir = root_ / directory;
    write_text(dir / "component.json", manifest);
    write_text(dir / "model.sketchcad", model_bytes());
  }

 private:
  static inline int counter_ = 0;
  std::filesystem::path root_;
};

std::string manifest(const std::string& id, const std::string& extra = "") {
  return R"({"id":")" + id +
         R"(","version":"1.0.0","title":"Test component","category":"test",)"
         R"("source":"model.sketchcad")" +
         (extra.empty() ? "" : "," + extra) + "}";
}

std::string uses(
    const std::vector<std::pair<std::string, std::string>>& items) {
  std::string result = R"("uses":[)";
  for (std::size_t i = 0; i < items.size(); ++i) {
    if (i) result += ",";
    result += R"({"id":")" + items[i].first + R"(","component":")" +
              items[i].second + R"(","version":"1.0.0"})";
  }
  result += "]";
  return result;
}

HouseComponentInstance root_instance() {
  HouseComponentInstance instance;
  instance.id = "root";
  instance.component_id = "roof.gable";
  instance.version = "1.0.0";
  return instance;
}

HouseComponentInstance child(const std::string& id, const std::string& use,
                             const std::string& component_id) {
  HouseComponentInstance instance;
  instance.id = id;
  instance.use = use;
  instance.component_id = component_id;
  instance.version = "1.0.0";
  return instance;
}

const HouseComponentError& error_of(
    const std::variant<ResolvedHouseComponent, HouseComponentError>& result) {
  return std::get<HouseComponentError>(result);
}

TEST(HouseComponentEvalTest, ResolvesDefaultsAndDerived) {
  TempLibrary library;
  library.add("roof", manifest("roof.gable"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  const auto resolved = resolve_house_component_instance(
      root_instance(), std::get<HouseComponentLibrary>(loaded), {});
  ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(resolved))
      << error_of(resolved).message;
  const auto& component = std::get<ResolvedHouseComponent>(resolved);
  EXPECT_DOUBLE_EQ(component.parameters.at("width"), 100.0);
  EXPECT_DOUBLE_EQ(component.parameters.at("depth"), 200.0);
  EXPECT_DOUBLE_EQ(component.parameters.at("helper"), 110.0);
}

TEST(HouseComponentEvalTest, ProjectScopeIsExplicit) {
  TempLibrary library;
  library.add("roof", manifest("roof.gable"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& components = std::get<HouseComponentLibrary>(loaded);

  HouseComponentInstance instance = root_instance();
  instance.parameters["width"] = "project.base_width";
  const auto resolved = resolve_house_component_instance(
      instance, components, {{"base_width", 300.0}});
  ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(resolved))
      << error_of(resolved).message;
  EXPECT_DOUBLE_EQ(
      std::get<ResolvedHouseComponent>(resolved).parameters.at("width"), 300.0);
  EXPECT_DOUBLE_EQ(
      std::get<ResolvedHouseComponent>(resolved).parameters.at("depth"), 600.0);

  instance.parameters["width"] = "base_width";
  const auto implicit = resolve_house_component_instance(
      instance, components, {{"base_width", 300.0}});
  ASSERT_TRUE(std::holds_alternative<HouseComponentError>(implicit));
  EXPECT_NE(error_of(implicit).message.find("unknown"), std::string::npos);
}

TEST(HouseComponentEvalTest, ParentScopePassesToChild) {
  TempLibrary library;
  library.add("roof", manifest("roof.gable", uses({{"inner", "roof.b"}})));
  library.add("b", manifest("roof.b"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  HouseComponentInstance instance = root_instance();
  HouseComponentInstance inner = child("inner-instance", "inner", "roof.b");
  inner.parameters["width"] = "width + 50";
  instance.children.push_back(inner);
  const auto resolved = resolve_house_component_instance(
      instance, std::get<HouseComponentLibrary>(loaded), {});
  ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(resolved))
      << error_of(resolved).message;
  const auto& root = std::get<ResolvedHouseComponent>(resolved);
  ASSERT_EQ(root.children.size(), 1u);
  EXPECT_DOUBLE_EQ(root.parameters.at("width"), 100.0);
  EXPECT_DOUBLE_EQ(root.children[0].parameters.at("width"), 150.0);
  EXPECT_DOUBLE_EQ(root.children[0].parameters.at("depth"), 300.0);
}

TEST(HouseComponentEvalTest, AnchorMustExistOnParent) {
  TempLibrary library;
  const std::string anchors = R"("anchors":[{"id":"support","origin":[0,0,0],)"
                              R"("x":[1,0,0],"y":[0,1,0],"z":[0,0,1]}])";
  library.add("roof", manifest("roof.gable",
                               uses({{"inner", "roof.b"}}) + "," + anchors));
  library.add("b", manifest("roof.b"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  HouseComponentInstance instance = root_instance();
  HouseComponentInstance inner = child("inner-instance", "inner", "roof.b");
  inner.anchor = "support";
  instance.children.push_back(inner);
  const auto resolved = resolve_house_component_instance(
      instance, std::get<HouseComponentLibrary>(loaded), {});
  ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(resolved))
      << std::get<HouseComponentError>(resolved).message;
  EXPECT_EQ(std::get<ResolvedHouseComponent>(resolved).children[0].anchor,
            "support");

  instance.children[0].anchor = "missing";
  const auto missing = resolve_house_component_instance(
      instance, std::get<HouseComponentLibrary>(loaded), {});
  ASSERT_TRUE(std::holds_alternative<HouseComponentError>(missing));
  EXPECT_NE(std::get<HouseComponentError>(missing).message.find("anchor"),
            std::string::npos);
}

TEST(HouseComponentEvalTest, ResolvesParametricAnchor) {
  TempLibrary library;
  library.add("roof",
              manifest("roof.gable",
                       R"("anchors":[{"id":"ridge",)"
                       R"("origin_expr":["width / 2","0","0"],)"
                       R"("x":[1,0,0],"y":[0,1,0],"z":[0,0,1]}])"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  const auto& components = std::get<HouseComponentLibrary>(loaded);
  HouseComponentInstance instance = root_instance();
  instance.parameters["width"] = "200";
  const auto resolved =
      resolve_house_component_instance(instance, components, {});
  ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(resolved))
      << std::get<HouseComponentError>(resolved).message;
  const auto& root = std::get<ResolvedHouseComponent>(resolved);
  ASSERT_EQ(root.anchors.size(), 1u);
  EXPECT_EQ(root.anchors.front().id, "ridge");
  EXPECT_DOUBLE_EQ(root.anchors.front().origin[0], 100.0);
}

TEST(HouseComponentEvalTest, RejectsParentInternalParameterReference) {
  TempLibrary library;
  library.add("roof", manifest("roof.gable", uses({{"inner", "roof.b"}})));
  library.add("b", manifest("roof.b"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  HouseComponentInstance instance = root_instance();
  HouseComponentInstance inner = child("inner-instance", "inner", "roof.b");
  inner.parameters["width"] = "helper + 1";
  instance.children.push_back(inner);
  const auto resolved = resolve_house_component_instance(
      instance, std::get<HouseComponentLibrary>(loaded), {});
  ASSERT_TRUE(std::holds_alternative<HouseComponentError>(resolved));
  EXPECT_NE(error_of(resolved).message.find("unknown"), std::string::npos);
}

TEST(HouseComponentEvalTest, RejectsUnknownOverride) {
  TempLibrary library;
  library.add("roof", manifest("roof.gable"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  HouseComponentInstance instance = root_instance();
  instance.parameters["missing"] = "1";
  const auto resolved = resolve_house_component_instance(
      instance, std::get<HouseComponentLibrary>(loaded), {});
  ASSERT_TRUE(std::holds_alternative<HouseComponentError>(resolved));
  EXPECT_NE(error_of(resolved).message.find("unknown parameter"),
            std::string::npos);
}

TEST(HouseComponentEvalTest, RejectsDerivedOverride) {
  TempLibrary library;
  library.add("roof", manifest("roof.gable"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  HouseComponentInstance instance = root_instance();
  instance.parameters["depth"] = "10";
  const auto resolved = resolve_house_component_instance(
      instance, std::get<HouseComponentLibrary>(loaded), {});
  ASSERT_TRUE(std::holds_alternative<HouseComponentError>(resolved));
  EXPECT_NE(error_of(resolved).message.find("derived"), std::string::npos);
}

TEST(HouseComponentEvalTest, RejectsInvalidRange) {
  TempLibrary library;
  library.add("roof", manifest("roof.gable"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  HouseComponentInstance instance = root_instance();
  instance.parameters["width"] = "10";
  const auto resolved = resolve_house_component_instance(
      instance, std::get<HouseComponentLibrary>(loaded), {});
  ASSERT_TRUE(std::holds_alternative<HouseComponentError>(resolved));
  EXPECT_NE(error_of(resolved).message.find("range"), std::string::npos);
}

TEST(HouseComponentEvalTest, MaterialOverrideIsResolved) {
  TempLibrary library;
  library.add("roof",
              manifest("roof.gable", R"("material_slots":["roof","fascia"])"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  HouseComponentInstance instance = root_instance();
  instance.materials["roof"] = "roof_brown";
  const auto resolved = resolve_house_component_instance(
      instance, std::get<HouseComponentLibrary>(loaded), {});
  ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(resolved))
      << error_of(resolved).message;
  EXPECT_EQ(std::get<ResolvedHouseComponent>(resolved).materials.at("roof"),
            "roof_brown");
}

TEST(HouseComponentEvalTest, RejectsUnknownMaterialSlot) {
  TempLibrary library;
  library.add("roof", manifest("roof.gable", R"("material_slots":["roof"])"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  HouseComponentInstance instance = root_instance();
  instance.materials["wall"] = "brick_red";
  const auto resolved = resolve_house_component_instance(
      instance, std::get<HouseComponentLibrary>(loaded), {});
  ASSERT_TRUE(std::holds_alternative<HouseComponentError>(resolved));
  EXPECT_NE(error_of(resolved).message.find("material"), std::string::npos);
}

TEST(HouseComponentEvalTest, RejectsUnknownChildUse) {
  TempLibrary library;
  library.add("roof", manifest("roof.gable", uses({{"inner", "roof.b"}})));
  library.add("b", manifest("roof.b"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  HouseComponentInstance instance = root_instance();
  instance.children.push_back(child("c", "missing", "roof.b"));
  const auto resolved = resolve_house_component_instance(
      instance, std::get<HouseComponentLibrary>(loaded), {});
  ASSERT_TRUE(std::holds_alternative<HouseComponentError>(resolved));
  EXPECT_NE(error_of(resolved).message.find("use"), std::string::npos);
}

TEST(HouseComponentEvalTest, RejectsDuplicateChildUse) {
  TempLibrary library;
  library.add("roof", manifest("roof.gable", uses({{"inner", "roof.b"}})));
  library.add("b", manifest("roof.b"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  HouseComponentInstance instance = root_instance();
  instance.children.push_back(child("a", "inner", "roof.b"));
  instance.children.push_back(child("b", "inner", "roof.b"));
  const auto resolved = resolve_house_component_instance(
      instance, std::get<HouseComponentLibrary>(loaded), {});
  ASSERT_TRUE(std::holds_alternative<HouseComponentError>(resolved));
  EXPECT_NE(error_of(resolved).message.find("use"), std::string::npos);
}

TEST(HouseComponentEvalTest, RejectsMismatchedChild) {
  TempLibrary library;
  library.add("roof", manifest("roof.gable", uses({{"inner", "roof.b"}})));
  library.add("b", manifest("roof.b"));
  library.add("c", manifest("roof.c"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  HouseComponentInstance instance = root_instance();
  instance.children.push_back(child("c", "inner", "roof.c"));
  const auto resolved = resolve_house_component_instance(
      instance, std::get<HouseComponentLibrary>(loaded), {});
  ASSERT_TRUE(std::holds_alternative<HouseComponentError>(resolved));
  EXPECT_NE(error_of(resolved).message.find("component"), std::string::npos);
}

TEST(HouseComponentEvalTest, RejectsDuplicateChildId) {
  TempLibrary library;
  library.add("roof",
              manifest("roof.gable", uses({{"a", "roof.b"}, {"b", "roof.b"}})));
  library.add("b", manifest("roof.b"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  HouseComponentInstance instance = root_instance();
  instance.children.push_back(child("same", "a", "roof.b"));
  instance.children.push_back(child("same", "b", "roof.b"));
  const auto resolved = resolve_house_component_instance(
      instance, std::get<HouseComponentLibrary>(loaded), {});
  ASSERT_TRUE(std::holds_alternative<HouseComponentError>(resolved));
  EXPECT_NE(error_of(resolved).message.find("duplicate"), std::string::npos);
}

TEST(HouseComponentEvalTest, RejectsUnknownComponent) {
  TempLibrary library;
  library.add("roof", manifest("roof.gable"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  HouseComponentInstance instance = root_instance();
  instance.component_id = "roof.missing";
  const auto resolved = resolve_house_component_instance(
      instance, std::get<HouseComponentLibrary>(loaded), {});
  ASSERT_TRUE(std::holds_alternative<HouseComponentError>(resolved));
  EXPECT_NE(error_of(resolved).message.find("component"), std::string::npos);
}

}  // namespace
}  // namespace sketchcad
