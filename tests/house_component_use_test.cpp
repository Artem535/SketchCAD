#include <gtest/gtest.h>

#include <BRepBndLib.hxx>
#include <Bnd_Box.hxx>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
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

TEST(HouseComponentUseTest, SitePavingOriginIsCentered) {
  const auto result = compile_house_declaration(R"(
house "paving-origin"
units mm
component site.paving 1.0.0 as pad at 1000 2000 0 set width 4200 set depth 9000 set height 80
)");
  ASSERT_TRUE(result.ok) << result.error;
  const auto loaded = load_house_component_library(
      std::filesystem::path(SKETCHCAD_SOURCE_DIR) / "house-components");
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  HouseComponentBuilder builder;
  const auto built = builder.build_container(
      *result.house.component_root, std::get<HouseComponentLibrary>(loaded));
  ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(built));
  const auto& geometry = std::get<HouseComponentGeometry>(built);
  ASSERT_FALSE(geometry.children.empty());
  Bnd_Box box;
  BRepBndLib::Add(compose_house_component_shape(geometry.children.front()),
                  box);
  double x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
  box.Get(x0, y0, z0, x1, y1, z1);
  EXPECT_NEAR((x0 + x1) / 2.0, 1000.0, 2.0);
  EXPECT_NEAR((y0 + y1) / 2.0, 2000.0, 2.0);
  EXPECT_NEAR(z0, 0.0, 2.0);
}

TEST(HouseComponentUseTest, GutterHorizontalOriginIsCentered) {
  const auto result = compile_house_declaration(R"(
house "gutter-origin"
units mm
component gutter.horizontal 1.0.0 as gutter at 5000 1000 0 set width 4000 set depth 100 set height 100
)");
  ASSERT_TRUE(result.ok) << result.error;
  const auto loaded = load_house_component_library(
      std::filesystem::path(SKETCHCAD_SOURCE_DIR) / "house-components");
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  HouseComponentBuilder builder;
  const auto built = builder.build_container(
      *result.house.component_root, std::get<HouseComponentLibrary>(loaded));
  ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(built));
  const auto& geometry = std::get<HouseComponentGeometry>(built);
  ASSERT_FALSE(geometry.children.empty());
  Bnd_Box box;
  BRepBndLib::Add(compose_house_component_shape(geometry.children.front()), box);
  double x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
  box.Get(x0, y0, z0, x1, y1, z1);
  EXPECT_NEAR((x0 + x1) / 2.0, 5000.0, 2.0);
  EXPECT_NEAR((y0 + y1) / 2.0, 1000.0, 2.0);
  EXPECT_NEAR(z0, 0.0, 2.0);
}

TEST(HouseComponentUseTest, ComponentCarportReferenceGeometryIsSeated) {
  const std::string declaration =
      house_ai::house_decl_reference_text("component_carport");
  const auto result = compile_house_declaration(declaration);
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
  std::map<std::string, std::array<double, 6>> bounds;
  for (const HouseComponentGeometry& node :
       flatten_house_component_geometry(
           std::get<HouseComponentGeometry>(built))) {
    if (node.shape.IsNull()) continue;
    const TopoDS_Shape shape = compose_house_component_shape(node);
    Bnd_Box box;
    BRepBndLib::Add(shape, box);
    double x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
    box.Get(x0, y0, z0, x1, y1, z1);
    bounds[node.instance_id] = {x0, y0, z0, x1, y1, z1};
  }
  ASSERT_TRUE(bounds.contains("shell"));
  ASSERT_TRUE(bounds.contains("main_roof"));
  ASSERT_TRUE(bounds.contains("front_gable"));
  ASSERT_TRUE(bounds.contains("front_post"));
  ASSERT_TRUE(bounds.contains("door_0"));
  ASSERT_TRUE(bounds.contains("plinth"));
  ASSERT_TRUE(bounds.contains("chimney"));
  ASSERT_TRUE(bounds.contains("carport_driveway"));
  const auto& shell = bounds.at("shell");
  const auto& roof = bounds.at("main_roof");
  const auto& gable = bounds.at("front_gable");
  const auto& post = bounds.at("front_post");
  const auto& door = bounds.at("door_0");
  const auto& plinth = bounds.at("plinth");
  const auto& chimney = bounds.at("chimney");
  const auto& driveway = bounds.at("carport_driveway");
  EXPECT_NEAR(shell[0], 0.0, 1.0);
  EXPECT_NEAR(shell[3], 5640.0, 1.0);
  EXPECT_NEAR(shell[2], 0.0, 1.0);
  EXPECT_NEAR(shell[5], 3500.0, 1.0);
  EXPECT_LT(roof[0], shell[0]);
  EXPECT_GT(roof[3], shell[3]);
  EXPECT_LT(roof[1], shell[1]);
  EXPECT_GT(roof[4], shell[4]);
  EXPECT_GT(roof[2], 1.0);
  EXPECT_GT(roof[5], shell[5]);
  EXPECT_NEAR(gable[0], 0.0, 2.0);
  EXPECT_NEAR(gable[3], 5640.0, 2.0);
  EXPECT_NEAR(gable[2], 3500.0, 2.0);
  EXPECT_NEAR(gable[5], 5000.0, 2.0);
  EXPECT_LT(gable[3] - gable[0], 5640.0 + 1.0);
  EXPECT_GE(gable[3] - gable[0], 5639.0);
  EXPECT_NEAR(post[5], roof[2], 5.0);
  EXPECT_NEAR(door[2], 0.0, 2.0);
  EXPECT_NEAR(door[5], 2100.0, 2.0);
  EXPECT_NEAR((post[0] + post[3]) / 2.0, -3725.0, 2.0);
  EXPECT_NEAR((post[1] + post[4]) / 2.0, 500.0, 2.0);
  EXPECT_NEAR(plinth[0], -50.0, 2.0);
  EXPECT_NEAR(plinth[3], 5690.0, 2.0);
  EXPECT_NEAR(plinth[1], -50.0, 2.0);
  EXPECT_NEAR(plinth[4], 10050.0, 2.0);
  EXPECT_NEAR((chimney[0] + chimney[3]) / 2.0, 2100.0, 2.0);
  EXPECT_NEAR((chimney[1] + chimney[4]) / 2.0, 5600.0, 2.0);
  EXPECT_NEAR((driveway[0] + driveway[3]) / 2.0, -1800.0, 2.0);
  EXPECT_NEAR((driveway[1] + driveway[4]) / 2.0, 5000.0, 2.0);
  EXPECT_NEAR(driveway[3], 0.0, 2.0);
  EXPECT_NEAR(driveway[2], 0.0, 2.0);
}

}  // namespace
}  // namespace sketchcad
