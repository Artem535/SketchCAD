#include <gtest/gtest.h>

#include <filesystem>
#include <variant>

#include "house/house_component_builder.h"
#include "house/house_ai_reference.h"
#include "sketchcad/house_component.h"
#include "sketchcad/house_declarative.h"

namespace sketchcad {
namespace {

TEST(HouseComponentUseTest, BuildsContainerWithRoofComponent) {
  const auto result = compile_house_declaration(R"(
house "component-use"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
component roof.gable_y 1.0.0 as main_roof at 0 0 3000 set width 6000
)");
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.house.component_root.has_value());
  const auto loaded = load_house_component_library(
      std::filesystem::path(SKETCHCAD_SOURCE_DIR) / "house-components");
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  HouseComponentBuilder builder;
  const auto built = builder.build_container(
      *result.house.component_root, std::get<HouseComponentLibrary>(loaded));
  ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(built))
      << std::get<HouseComponentError>(built).message;
  const auto& geometry = std::get<HouseComponentGeometry>(built);
  ASSERT_EQ(geometry.children.size(), 1u);
  EXPECT_FALSE(compose_house_component_shape(geometry).IsNull());
}

TEST(HouseComponentUseTest, BuildsCompositeWithNestedTrim) {
  const auto result = compile_house_declaration(R"(
house "component-nested"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
component roof.gable_trimmed 1.0.0 as main_roof at 0 0 3000
component roof.trim_gable_y 1.0.0 as main_trim in main_roof use trim at 0 0 0
)");
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.house.component_root.has_value());
  const auto loaded = load_house_component_library(
      std::filesystem::path(SKETCHCAD_SOURCE_DIR) / "house-components");
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  HouseComponentBuilder builder;
  const auto built = builder.build_container(
      *result.house.component_root, std::get<HouseComponentLibrary>(loaded));
  ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(built))
      << std::get<HouseComponentError>(built).message;
  const auto& geometry = std::get<HouseComponentGeometry>(built);
  ASSERT_EQ(geometry.children.size(), 1u);
  ASSERT_EQ(geometry.children.front().children.size(), 1u);
  EXPECT_FALSE(compose_house_component_shape(geometry).IsNull());
}

TEST(HouseComponentUseTest, BuildsAnchoredComposite) {
  const auto result = compile_house_declaration(R"(
house "component-anchor"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
component roof.gable_trimmed 1.0.0 as main_roof at 0 0 3000
component roof.trim_gable_y 1.0.0 as main_trim in main_roof use trim anchor trim
)");
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.house.component_root.has_value());
  const auto loaded = load_house_component_library(
      std::filesystem::path(SKETCHCAD_SOURCE_DIR) / "house-components");
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  HouseComponentBuilder builder;
  const auto built = builder.build_container(
      *result.house.component_root, std::get<HouseComponentLibrary>(loaded));
  ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(built))
      << std::get<HouseComponentError>(built).message;
  EXPECT_FALSE(
      compose_house_component_shape(std::get<HouseComponentGeometry>(built))
          .IsNull());
}

TEST(HouseComponentUseTest, ResolvesParentScopeBind) {
  const auto result = compile_house_declaration(R"(
house "component-parent-bind"
units mm
param base = 6000
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
component roof.gable_trimmed 1.0.0 as main_roof set width (base)
component roof.trim_gable_y 1.0.0 as main_trim in main_roof use trim bind width (width - 200)
)");
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.house.component_root.has_value());
  const auto loaded = load_house_component_library(
      std::filesystem::path(SKETCHCAD_SOURCE_DIR) / "house-components");
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  const auto resolved = resolve_house_component_children(
      *result.house.component_root, std::get<HouseComponentLibrary>(loaded),
      result.house.project_parameters);
  ASSERT_TRUE(
      std::holds_alternative<std::vector<ResolvedHouseComponent>>(resolved))
      << std::get<HouseComponentError>(resolved).message;
  const auto& children =
      std::get<std::vector<ResolvedHouseComponent>>(resolved);
  ASSERT_EQ(children.size(), 1u);
  ASSERT_EQ(children[0].children.size(), 1u);
  EXPECT_DOUBLE_EQ(children[0].children[0].parameters.at("width"), 5800.0);
}

TEST(HouseComponentUseTest, ResolvesTopLevelProjectBind) {
  const auto result = compile_house_declaration(R"(
house "component-project-bind"
units mm
param base = 6000
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
component roof.gable_y 1.0.0 as main_roof bind width (project.base - 200) material roof roof_brown
)");
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.house.component_root.has_value());
  const auto loaded = load_house_component_library(
      std::filesystem::path(SKETCHCAD_SOURCE_DIR) / "house-components");
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  const auto resolved = resolve_house_component_children(
      *result.house.component_root, std::get<HouseComponentLibrary>(loaded),
      result.house.project_parameters);
  ASSERT_TRUE(
      std::holds_alternative<std::vector<ResolvedHouseComponent>>(resolved))
      << std::get<HouseComponentError>(resolved).message;
  const auto& children =
      std::get<std::vector<ResolvedHouseComponent>>(resolved);
  ASSERT_EQ(children.size(), 1u);
  EXPECT_DOUBLE_EQ(children[0].parameters.at("width"), 5800.0);
  EXPECT_EQ(children[0].materials.at("roof"), "roof_brown");
}

TEST(HouseComponentUseTest, BuildsContainerWithDetailComponent) {
  const auto result = compile_house_declaration(R"(
house "component-detail"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
component trim.fascia 1.0.0 as fascia at 0 0 3000 set width 6000
)");
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.house.component_root.has_value());
  const auto loaded = load_house_component_library(
      std::filesystem::path(SKETCHCAD_SOURCE_DIR) / "house-components");
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  HouseComponentBuilder builder;
  const auto built = builder.build_container(
      *result.house.component_root, std::get<HouseComponentLibrary>(loaded));
  ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(built))
      << std::get<HouseComponentError>(built).message;
  EXPECT_FALSE(compose_house_component_shape(
                   std::get<HouseComponentGeometry>(built))
                   .IsNull());
}

TEST(HouseComponentUseTest, BuildsNestedWithParametricAnchor) {
  const auto result = compile_house_declaration(R"(
house "component-parametric-anchor"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
component roof.gable_trimmed 1.0.0 as main_roof set width 6000
component roof.trim_gable_y 1.0.0 as main_trim in main_roof use trim anchor ridge
)");
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.house.component_root.has_value());
  const auto loaded = load_house_component_library(
      std::filesystem::path(SKETCHCAD_SOURCE_DIR) / "house-components");
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  const auto resolved = resolve_house_component_children(
      *result.house.component_root, library, result.house.project_parameters);
  ASSERT_TRUE(std::holds_alternative<std::vector<ResolvedHouseComponent>>(resolved))
      << std::get<HouseComponentError>(resolved).message;
  const auto& children = std::get<std::vector<ResolvedHouseComponent>>(resolved);
  ASSERT_EQ(children.size(), 1u);
  ASSERT_EQ(children[0].children.size(), 1u);
  HouseComponentBuilder builder;
  const auto built = builder.build_container(
      *result.house.component_root, library, result.house.project_parameters);
  ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(built))
      << std::get<HouseComponentError>(built).message;
  const auto& geometry = std::get<HouseComponentGeometry>(built);
  ASSERT_EQ(geometry.children.size(), 1u);
  ASSERT_EQ(geometry.children[0].children.size(), 1u);
  EXPECT_DOUBLE_EQ(geometry.children[0].children[0].translation[0], 3000.0);
  EXPECT_FALSE(compose_house_component_shape(geometry).IsNull());
}

TEST(HouseComponentUseTest, BuildsComponentHouseExample) {
  const std::string declaration =
      house_ai::house_decl_reference_text("component_house");
  const auto result = compile_house_declaration(declaration);
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.house.component_root.has_value());
  const auto loaded = load_house_component_library(
      std::filesystem::path(SKETCHCAD_SOURCE_DIR) / "house-components");
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  HouseComponentBuilder builder;
  const auto built = builder.build_container(
      *result.house.component_root, std::get<HouseComponentLibrary>(loaded),
      result.house.project_parameters);
  ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(built))
      << std::get<HouseComponentError>(built).message;
  EXPECT_FALSE(compose_house_component_shape(
                   std::get<HouseComponentGeometry>(built))
                   .IsNull());
}

TEST(HouseComponentUseTest, BuildsRootAnchoredComponent) {
  const auto result = compile_house_declaration(R"(
house "component-root-anchor"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
component roof.gable_y 1.0.0 as main_roof anchor roof_support set width 6000 set depth 8000
)");
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.house.component_root.has_value());
  const auto loaded = load_house_component_library(
      std::filesystem::path(SKETCHCAD_SOURCE_DIR) / "house-components");
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  const auto resolved = resolve_house_component_children(
      *result.house.component_root, library, result.house.project_parameters);
  ASSERT_TRUE(std::holds_alternative<std::vector<ResolvedHouseComponent>>(resolved))
      << std::get<HouseComponentError>(resolved).message;
  HouseComponentBuilder builder;
  const auto built = builder.build_container(
      *result.house.component_root, library, result.house.project_parameters);
  ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(built))
      << std::get<HouseComponentError>(built).message;
  const auto& geometry = std::get<HouseComponentGeometry>(built);
  ASSERT_EQ(geometry.children.size(), 1u);
  EXPECT_EQ(geometry.children[0].translation,
            (std::array<double, 3>{0.0, 0.0, 3000.0}));
  EXPECT_FALSE(compose_house_component_shape(geometry).IsNull());
}

TEST(HouseComponentUseTest, RejectsUnknownRootAnchor) {
  const auto result = compile_house_declaration(R"(
house "component-root-anchor-missing"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
component roof.gable_y 1.0.0 as main_roof anchor missing
)");
  ASSERT_TRUE(result.ok) << result.error;
  const auto loaded = load_house_component_library(
      std::filesystem::path(SKETCHCAD_SOURCE_DIR) / "house-components");
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto resolved = resolve_house_component_children(
      *result.house.component_root, std::get<HouseComponentLibrary>(loaded),
      result.house.project_parameters);
  ASSERT_TRUE(std::holds_alternative<HouseComponentError>(resolved));
}

TEST(HouseComponentUseTest, BuildsContainerWithComplexForm) {
  const auto result = compile_house_declaration(R"(
house "component-complex"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
component window.arch 1.0.0 as arch at 1000 0 1000 set width 1400 set height 1600
)");
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.house.component_root.has_value());
  const auto loaded = load_house_component_library(
      std::filesystem::path(SKETCHCAD_SOURCE_DIR) / "house-components");
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  HouseComponentBuilder builder;
  const auto built = builder.build_container(
      *result.house.component_root, std::get<HouseComponentLibrary>(loaded));
  ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(built))
      << std::get<HouseComponentError>(built).message;
  EXPECT_FALSE(compose_house_component_shape(
                   std::get<HouseComponentGeometry>(built))
                   .IsNull());
}

TEST(HouseComponentUseTest, BuildsComponentOnlyHouse) {
  const auto result = compile_house_declaration(R"(
house "component-only-build"
units mm
component house.shell 1.0.0 as shell set width 6000 set depth 8000 set height 3000 set wall_thickness 250
component roof.gable_y 1.0.0 as roof at 0 0 3000 set width 6000 set depth 8000 set height 1400
)");
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.house.component_root.has_value());
  const auto loaded = load_house_component_library(
      std::filesystem::path(SKETCHCAD_SOURCE_DIR) / "house-components");
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  HouseComponentBuilder builder;
  const auto built = builder.build_container(
      *result.house.component_root, std::get<HouseComponentLibrary>(loaded));
  ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(built))
      << std::get<HouseComponentError>(built).message;
  EXPECT_FALSE(compose_house_component_shape(
                   std::get<HouseComponentGeometry>(built))
                   .IsNull());
}

TEST(HouseComponentUseTest, BuildsComponentOnlyAnchoredHouse) {
  const auto result = compile_house_declaration(R"(
house "component-only-anchored"
units mm
component house.shell 1.0.0 as shell set width 6000 set depth 8000 set height 3000 set wall_thickness 250
component roof.gable_y 1.0.0 as roof anchor roof_support set width 6000 set depth 8000 set height 1400
)");
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.house.component_root.has_value());
  const auto loaded = load_house_component_library(
      std::filesystem::path(SKETCHCAD_SOURCE_DIR) / "house-components");
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  HouseComponentBuilder builder;
  const auto built = builder.build_container(
      *result.house.component_root, std::get<HouseComponentLibrary>(loaded));
  ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(built))
      << std::get<HouseComponentError>(built).message;
  const auto& geometry = std::get<HouseComponentGeometry>(built);
  ASSERT_EQ(geometry.children.size(), 2u);
  EXPECT_EQ(geometry.children[1].translation,
            (std::array<double, 3>{0.0, 0.0, 3000.0}));
  EXPECT_FALSE(compose_house_component_shape(geometry).IsNull());
}

TEST(HouseComponentUseTest, BuildsContainerWithAdditionalForm) {
  const auto result = compile_house_declaration(R"(
house "component-additional"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
component window.vitrine 1.0.0 as vitrine at 1000 0 1000 set width 1600 set height 1600
)");
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.house.component_root.has_value());
  const auto loaded = load_house_component_library(
      std::filesystem::path(SKETCHCAD_SOURCE_DIR) / "house-components");
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  HouseComponentBuilder builder;
  const auto built = builder.build_container(
      *result.house.component_root, std::get<HouseComponentLibrary>(loaded));
  ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(built))
      << std::get<HouseComponentError>(built).message;
  EXPECT_FALSE(compose_house_component_shape(
                   std::get<HouseComponentGeometry>(built))
                   .IsNull());
}

TEST(HouseComponentUseTest, RejectsTooManyInstances) {
  HouseComponentInstance container;
  container.id = "house";
  for (int index = 0; index < 4097; ++index) {
    HouseComponentInstance child;
    child.id = "roof_" + std::to_string(index);
    child.use = child.id;
    child.component_id = "roof.gable_y";
    child.version = "1.0.0";
    container.children.push_back(std::move(child));
  }
  const auto loaded = load_house_component_library(
      std::filesystem::path(SKETCHCAD_SOURCE_DIR) / "house-components");
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  const auto resolved = resolve_house_component_children(
      container, std::get<HouseComponentLibrary>(loaded));
  ASSERT_TRUE(std::holds_alternative<HouseComponentError>(resolved));
  EXPECT_NE(std::get<HouseComponentError>(resolved).message.find("limit"),
            std::string::npos);
}

TEST(HouseComponentUseTest, AllowsHundredInstances) {
  HouseComponentInstance container;
  container.id = "house";
  for (int index = 0; index < 100; ++index) {
    HouseComponentInstance child;
    child.id = "roof_" + std::to_string(index);
    child.use = child.id;
    child.component_id = "roof.gable_y";
    child.version = "1.0.0";
    container.children.push_back(std::move(child));
  }
  const auto loaded = load_house_component_library(
      std::filesystem::path(SKETCHCAD_SOURCE_DIR) / "house-components");
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  const auto resolved = resolve_house_component_children(
      container, std::get<HouseComponentLibrary>(loaded));
  ASSERT_TRUE(std::holds_alternative<std::vector<ResolvedHouseComponent>>(resolved))
      << std::get<HouseComponentError>(resolved).message;
  EXPECT_EQ(std::get<std::vector<ResolvedHouseComponent>>(resolved).size(),
            100u);
}

}  // namespace
}  // namespace sketchcad
