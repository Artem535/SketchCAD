#include "house/house_component_builder.h"

#include <gtest/gtest.h>

#include <BRepBndLib.hxx>
#include <Bnd_Box.hxx>
#include <array>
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

std::string box_model_bytes() {
  PartDefinition part{{{1, PartBoxPrimitive{0, {0, 0, 0}, {10, 5, 2}}}},
                      {{"width", "10"}}};
  PartParameterSpec width;
  width.name = "width";
  width.label = "Width";
  width.unit = "mm";
  width.type = PartParameterType::kLength;
  width.role = PartParameterRole::kInput;
  part.parameter_specs = {width};
  part.parameter_bindings.push_back({"width", "feature.1.box.half_x"});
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
              ("sketchcad_component_builder_test_" +
               std::to_string(++counter_))) {
    std::filesystem::create_directories(root_);
  }
  ~TempLibrary() {
    std::error_code error;
    std::filesystem::remove_all(root_, error);
  }
  const std::filesystem::path& root() const { return root_; }

  void add(const std::string& directory, const std::string& manifest,
           const std::string& source = box_model_bytes()) {
    const auto dir = root_ / directory;
    write_text(dir / "component.json", manifest);
    write_text(dir / "model.sketchcad", source);
  }
  void copy_source(const std::string& directory, const std::string& manifest,
                   const std::filesystem::path& source) {
    const auto dir = root_ / directory;
    write_text(dir / "component.json", manifest);
    std::filesystem::create_directories(dir);
    std::filesystem::copy_file(source, dir / "model.sketchcad");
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

std::string uses(const std::string& alias, const std::string& component) {
  return R"("uses":[{"id":")" + alias + R"(","component":")" + component +
         R"(","version":"1.0.0"})" + "]";
}

HouseComponentInstance root_instance(const std::string& component) {
  HouseComponentInstance instance;
  instance.id = "root";
  instance.component_id = component;
  instance.version = "1.0.0";
  return instance;
}

HouseComponentInstance child_instance(const std::string& id,
                                      const std::string& use,
                                      const std::string& component) {
  HouseComponentInstance instance;
  instance.id = id;
  instance.use = use;
  instance.component_id = component;
  instance.version = "1.0.0";
  return instance;
}

HouseComponentGeometry build_geometry(HouseComponentBuilder& builder,
                                      const ResolvedHouseComponent& resolved,
                                      const HouseComponentLibrary& library) {
  const auto result = builder.build(resolved, library);
  if (const auto* error = std::get_if<HouseComponentError>(&result)) {
    ADD_FAILURE() << error->message;
    return {};
  }
  return std::get<HouseComponentGeometry>(result);
}

struct Bounds {
  double x0 = 0;
  double x1 = 0;
  double y0 = 0;
  double y1 = 0;
  double z0 = 0;
  double z1 = 0;
};

Bounds bounds_of(const TopoDS_Shape& shape) {
  Bnd_Box box;
  BRepBndLib::Add(shape, box);
  Bounds bounds;
  box.Get(bounds.x0, bounds.y0, bounds.z0, bounds.x1, bounds.y1, bounds.z1);
  return bounds;
}

TEST(HouseComponentBuilderTest, BuildsParameterizedComponentShape) {
  TempLibrary library;
  library.add("box", manifest("box"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& components = std::get<HouseComponentLibrary>(loaded);

  HouseComponentInstance default_instance = root_instance("box");
  HouseComponentInstance wide_instance = root_instance("box");
  wide_instance.parameters["width"] = "20";
  const auto default_resolved =
      resolve_house_component_instance(default_instance, components, {});
  const auto wide_resolved =
      resolve_house_component_instance(wide_instance, components, {});
  ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(default_resolved));
  ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(wide_resolved));

  HouseComponentBuilder builder;
  const auto default_geometry = build_geometry(
      builder, std::get<ResolvedHouseComponent>(default_resolved), components);
  const auto wide_geometry = build_geometry(
      builder, std::get<ResolvedHouseComponent>(wide_resolved), components);
  const Bounds default_bounds =
      bounds_of(compose_house_component_shape(default_geometry));
  const Bounds wide_bounds =
      bounds_of(compose_house_component_shape(wide_geometry));
  EXPECT_NEAR(default_bounds.x1 - default_bounds.x0, 20.0, 1e-6);
  EXPECT_NEAR(wide_bounds.x1 - wide_bounds.x0, 40.0, 1e-6);
}

TEST(HouseComponentBuilderTest, BuildsExistingRoofComponent) {
  const std::filesystem::path source =
      std::filesystem::path(SKETCHCAD_SOURCE_DIR) /
      "examples/house-objects/roof_gable_y.sketchcad";
  ASSERT_TRUE(std::filesystem::exists(source));
  TempLibrary library;
  library.copy_source("roof", manifest("roof.gable"), source);
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& components = std::get<HouseComponentLibrary>(loaded);
  HouseComponentInstance default_instance = root_instance("roof.gable");
  HouseComponentInstance wide_instance = root_instance("roof.gable");
  wide_instance.parameters["width"] = "12000";
  const auto default_resolved =
      resolve_house_component_instance(default_instance, components, {});
  const auto wide_resolved =
      resolve_house_component_instance(wide_instance, components, {});
  ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(default_resolved));
  ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(wide_resolved));
  HouseComponentBuilder builder;
  const auto default_geometry = build_geometry(
      builder, std::get<ResolvedHouseComponent>(default_resolved), components);
  const auto wide_geometry = build_geometry(
      builder, std::get<ResolvedHouseComponent>(wide_resolved), components);
  const Bounds default_bounds =
      bounds_of(compose_house_component_shape(default_geometry));
  const Bounds wide_bounds =
      bounds_of(compose_house_component_shape(wide_geometry));
  EXPECT_GT(wide_bounds.x1 - wide_bounds.x0,
            default_bounds.x1 - default_bounds.x0 + 100.0);
}

TEST(HouseComponentBuilderTest, BuildsNestedComponentWithTransform) {
  TempLibrary library;
  library.add("parent",
              manifest("component.parent", uses("inner", "component.child")));
  library.add("child", manifest("component.child"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& components = std::get<HouseComponentLibrary>(loaded);
  HouseComponentInstance instance = root_instance("component.parent");
  HouseComponentInstance inner =
      child_instance("child-instance", "inner", "component.child");
  inner.translation = {100.0, 0.0, 0.0};
  instance.children.push_back(inner);
  const auto resolved =
      resolve_house_component_instance(instance, components, {});
  ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(resolved));
  HouseComponentBuilder builder;
  const auto geometry = build_geometry(
      builder, std::get<ResolvedHouseComponent>(resolved), components);
  ASSERT_EQ(geometry.children.size(), 1u);
  EXPECT_EQ(geometry.children[0].translation,
            (std::array<double, 3>{100.0, 0.0, 0.0}));
  const Bounds bounds = bounds_of(compose_house_component_shape(geometry));
  EXPECT_GT(bounds.x1, 50.0);
}

TEST(HouseComponentBuilderTest, AppliesRotation) {
  TempLibrary library;
  library.add("parent",
              manifest("component.parent", uses("inner", "component.child")));
  library.add("child", manifest("component.child"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& components = std::get<HouseComponentLibrary>(loaded);
  HouseComponentInstance instance = root_instance("component.parent");
  HouseComponentInstance inner =
      child_instance("child-instance", "inner", "component.child");
  inner.translation = {100.0, 0.0, 0.0};
  inner.rotation = {0.0, 0.0, 90.0};
  instance.children.push_back(inner);
  const auto resolved =
      resolve_house_component_instance(instance, components, {});
  ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(resolved));
  HouseComponentBuilder builder;
  const auto geometry = build_geometry(
      builder, std::get<ResolvedHouseComponent>(resolved), components);
  const Bounds bounds = bounds_of(compose_house_component_shape(geometry));
  EXPECT_GT(bounds.y1 - bounds.y0, 15.0);
}

TEST(HouseComponentBuilderTest, CachesResolvedShapes) {
  TempLibrary library;
  library.add("box", manifest("box"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& components = std::get<HouseComponentLibrary>(loaded);
  HouseComponentInstance default_instance = root_instance("box");
  HouseComponentInstance wide_instance = root_instance("box");
  wide_instance.parameters["width"] = "20";
  const auto default_resolved =
      resolve_house_component_instance(default_instance, components, {});
  const auto wide_resolved =
      resolve_house_component_instance(wide_instance, components, {});
  HouseComponentBuilder builder;
  build_geometry(builder, std::get<ResolvedHouseComponent>(default_resolved),
                 components);
  const std::size_t first = builder.cache_size();
  ASSERT_GT(first, 0u);
  build_geometry(builder, std::get<ResolvedHouseComponent>(default_resolved),
                 components);
  EXPECT_EQ(builder.cache_size(), first);
  build_geometry(builder, std::get<ResolvedHouseComponent>(wide_resolved),
                 components);
  EXPECT_GT(builder.cache_size(), first);
  builder.clear_cache();
  EXPECT_EQ(builder.cache_size(), 0u);
}

TEST(HouseComponentBuilderTest, KeepsMaterialOverrides) {
  TempLibrary library;
  library.add("box", manifest("box", R"("material_slots":["roof"])"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& components = std::get<HouseComponentLibrary>(loaded);
  HouseComponentInstance instance = root_instance("box");
  instance.materials["roof"] = "roof_brown";
  const auto resolved =
      resolve_house_component_instance(instance, components, {});
  ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(resolved));
  HouseComponentBuilder builder;
  const auto geometry = build_geometry(
      builder, std::get<ResolvedHouseComponent>(resolved), components);
  EXPECT_EQ(geometry.materials.at("roof"), "roof_brown");
}

TEST(HouseComponentBuilderTest, RejectsMissingSource) {
  TempLibrary library;
  library.add("box", manifest("box"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& components = std::get<HouseComponentLibrary>(loaded);
  const auto resolved =
      resolve_house_component_instance(root_instance("box"), components, {});
  ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(resolved));
  std::filesystem::remove(library.root() / "box" / "model.sketchcad");
  HouseComponentBuilder builder;
  const auto built =
      builder.build(std::get<ResolvedHouseComponent>(resolved), components);
  ASSERT_TRUE(std::holds_alternative<HouseComponentError>(built));
  EXPECT_NE(std::get<HouseComponentError>(built).message.find("source"),
            std::string::npos);
}

TEST(HouseComponentBuilderTest, ChildAnchorPlacesGeometry) {
  TempLibrary library;
  const std::string anchors =
      R"("anchors":[{"id":"support","origin":[100,0,0],)"
      R"("x":[1,0,0],"y":[0,1,0],"z":[0,0,1]}])";
  library.add("roof",
              manifest("roof.gable", uses("inner", "roof.b") + "," + anchors));
  library.add("b", manifest("roof.b"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  const auto& components = std::get<HouseComponentLibrary>(loaded);
  HouseComponentInstance instance = root_instance("roof.gable");
  HouseComponentInstance inner =
      child_instance("inner-instance", "inner", "roof.b");
  inner.anchor = "support";
  instance.children.push_back(inner);
  const auto resolved =
      resolve_house_component_instance(instance, components, {});
  ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(resolved))
      << std::get<HouseComponentError>(resolved).message;
  HouseComponentBuilder builder;
  const HouseComponentGeometry geometry = build_geometry(
      builder, std::get<ResolvedHouseComponent>(resolved), components);
  ASSERT_EQ(geometry.children.size(), 1u);
  EXPECT_EQ(geometry.children[0].translation,
            (std::array<double, 3>{100.0, 0.0, 0.0}));
  const Bounds bounds = bounds_of(compose_house_component_shape(geometry));
  EXPECT_NEAR(bounds.x1, 110.0, 1e-6);
}

TEST(HouseComponentBuilderTest, FlattensAnchoredTree) {
  TempLibrary library;
  const std::string anchors =
      R"("anchors":[{"id":"support","origin":[100,0,0],)"
      R"("x":[1,0,0],"y":[0,1,0],"z":[0,0,1]}])";
  library.add("roof",
              manifest("roof.gable", uses("inner", "roof.b") + "," + anchors));
  library.add("b", manifest("roof.b"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  const auto& components = std::get<HouseComponentLibrary>(loaded);
  HouseComponentInstance instance = root_instance("roof.gable");
  HouseComponentInstance inner =
      child_instance("inner-instance", "inner", "roof.b");
  inner.anchor = "support";
  instance.children.push_back(inner);
  const auto resolved =
      resolve_house_component_instance(instance, components, {});
  ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(resolved));
  HouseComponentBuilder builder;
  const HouseComponentGeometry geometry = build_geometry(
      builder, std::get<ResolvedHouseComponent>(resolved), components);
  const std::vector<HouseComponentGeometry> flat =
      flatten_house_component_geometry(geometry);
  bool found = false;
  for (const HouseComponentGeometry& node : flat) {
    if (node.component_id != "roof.b") continue;
    found = true;
    EXPECT_EQ(node.translation, (std::array<double, 3>{100.0, 0.0, 0.0}));
    EXPECT_TRUE(node.children.empty());
  }
  EXPECT_TRUE(found);
}

TEST(HouseComponentBuilderTest, ParametricAnchorPlacesChild) {
  TempLibrary library;
  const std::string anchors =
      R"("anchors":[{"id":"ridge",)"
      R"("origin_expr":["width / 2","0","0"],)"
      R"("x":[1,0,0],"y":[0,1,0],"z":[0,0,1]}])";
  library.add("roof", manifest("roof.gable",
                               uses("inner", "roof.b") + "," + anchors));
  library.add("b", manifest("roof.b"));
  const auto loaded = load_house_component_library(library.root());
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  const auto& components = std::get<HouseComponentLibrary>(loaded);
  HouseComponentInstance instance = root_instance("roof.gable");
  instance.parameters["width"] = "200";
  HouseComponentInstance inner =
      child_instance("inner-instance", "inner", "roof.b");
  inner.anchor = "ridge";
  instance.children.push_back(inner);
  const auto resolved =
      resolve_house_component_instance(instance, components, {});
  ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(resolved));
  HouseComponentBuilder builder;
  const HouseComponentGeometry geometry =
      build_geometry(builder, std::get<ResolvedHouseComponent>(resolved),
                     components);
  ASSERT_EQ(geometry.children.size(), 1u);
  EXPECT_EQ(geometry.children[0].translation,
            (std::array<double, 3>{100.0, 0.0, 0.0}));
}

}  // namespace
}  // namespace sketchcad
