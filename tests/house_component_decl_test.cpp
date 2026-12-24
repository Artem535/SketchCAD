#include <gtest/gtest.h>

#include <array>
#include <string>

#include "sketchcad/house_component.h"
#include "sketchcad/house_declarative.h"

namespace sketchcad {
namespace {

HouseDeclarationResult compile_with_component(const std::string& component) {
  return compile_house_declaration(R"(
house "component-decl"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
)" + component + "\n");
}

TEST(HouseComponentDeclTest, ParsesComponentChildren) {
  const auto result = compile_with_component(
      "component roof.gable_y 1.0.0 as main_roof at 1200 3400 3500 "
      "rot 0 0 15 set width 6400 set overhang 500");
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.house.component_root.has_value());
  const HouseComponentInstance& root = *result.house.component_root;
  EXPECT_EQ(root.id, "house");
  EXPECT_TRUE(root.component_id.empty());
  EXPECT_TRUE(root.version.empty());
  EXPECT_TRUE(root.use.empty());
  ASSERT_EQ(root.children.size(), 1u);
  const HouseComponentInstance& child = root.children.front();
  EXPECT_EQ(child.id, "main_roof");
  EXPECT_EQ(child.use, "main_roof");
  EXPECT_EQ(child.component_id, "roof.gable_y");
  EXPECT_EQ(child.version, "1.0.0");
  EXPECT_EQ(child.translation, (std::array<double, 3>{1200.0, 3400.0, 3500.0}));
  EXPECT_EQ(child.rotation, (std::array<double, 3>{0.0, 0.0, 15.0}));
  EXPECT_EQ(child.parameters.at("width"), "6400");
  EXPECT_EQ(child.parameters.at("overhang"), "500");
}

TEST(HouseComponentDeclTest, ComponentSetUsesHouseParam) {
  const auto result = compile_with_component(
      "component roof.gable_y 1.0.0 as main_roof set width 6400");
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.house.component_root.has_value());
  ASSERT_EQ(result.house.component_root->children.size(), 1u);
  EXPECT_EQ(
      result.house.component_root->children.front().parameters.at("width"),
      "6400");
}

TEST(HouseComponentDeclTest, ComponentSetEvaluatesHouseParam) {
  const auto result = compile_house_declaration(R"(
house "component-param"
units mm
param base = 6000
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
component roof.gable_y 1.0.0 as main_roof set width (base - 200)
)");
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.house.component_root.has_value());
  ASSERT_EQ(result.house.component_root->children.size(), 1u);
  EXPECT_EQ(
      result.house.component_root->children.front().parameters.at("width"),
      "5800");
  EXPECT_DOUBLE_EQ(result.house.project_parameters.at("base"), 6000.0);
}

TEST(HouseComponentDeclTest, ParsesNestedComponentChildren) {
  const auto result = compile_with_component(
      "component roof.gable_trimmed 1.0.0 as main_roof at 0 0 3000\n"
      "component roof.trim_gable_y 1.0.0 as main_trim in main_roof use trim "
      "at 0 0 0 set width 6400");
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.house.component_root.has_value());
  const HouseComponentInstance& root = *result.house.component_root;
  ASSERT_EQ(root.children.size(), 1u);
  const HouseComponentInstance& roof = root.children.front();
  EXPECT_EQ(roof.id, "main_roof");
  EXPECT_EQ(roof.use, "main_roof");
  ASSERT_EQ(roof.children.size(), 1u);
  const HouseComponentInstance& trim = roof.children.front();
  EXPECT_EQ(trim.id, "main_trim");
  EXPECT_EQ(trim.use, "trim");
  EXPECT_EQ(trim.component_id, "roof.trim_gable_y");
  EXPECT_EQ(trim.parameters.at("width"), "6400");
}

TEST(HouseComponentDeclTest, NestedParentMayFollowChild) {
  const auto result = compile_with_component(
      "component roof.trim_gable_y 1.0.0 as main_trim in main_roof use trim\n"
      "component roof.gable_trimmed 1.0.0 as main_roof");
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.house.component_root.has_value());
  ASSERT_EQ(result.house.component_root->children.size(), 1u);
  EXPECT_EQ(result.house.component_root->children.front().children.size(), 1u);
  EXPECT_EQ(result.house.component_root->children.front().children.front().use,
            "trim");
}

TEST(HouseComponentDeclTest, ParsesBindAndMaterial) {
  const auto result = compile_house_declaration(R"(
house "component-bind"
units mm
param base = 6000
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
component roof.gable_y 1.0.0 as main_roof bind width (project.base - 200) material roof roof_brown
)");
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.house.component_root.has_value());
  ASSERT_EQ(result.house.component_root->children.size(), 1u);
  const HouseComponentInstance& child =
      result.house.component_root->children.front();
  EXPECT_EQ(child.parameters.at("width"), "(project.base - 200)");
  EXPECT_EQ(child.materials.at("roof"), "roof_brown");
}

TEST(HouseComponentDeclTest, RejectsBindAndSetDuplicates) {
  EXPECT_FALSE(compile_with_component(
                   "component roof.gable_y 1.0.0 as main set width 100 "
                   "bind width 200")
                   .ok);
  EXPECT_FALSE(compile_with_component("component roof.gable_y 1.0.0 as main "
                                      "material roof a material roof b")
                   .ok);
  EXPECT_FALSE(
      compile_with_component("component roof.gable_y 1.0.0 as main bind width")
          .ok);
  EXPECT_FALSE(compile_with_component(
                   "component roof.gable_y 1.0.0 as main material roof")
                   .ok);
}

TEST(HouseComponentDeclTest, ParsesAnchor) {
  const auto result = compile_with_component(
      "component roof.gable_trimmed 1.0.0 as main_roof\n"
      "component roof.trim_gable_y 1.0.0 as main_trim in main_roof use trim "
      "anchor trim at 10 20 30");
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.house.component_root.has_value());
  ASSERT_EQ(result.house.component_root->children.size(), 1u);
  ASSERT_EQ(result.house.component_root->children.front().children.size(), 1u);
  const HouseComponentInstance& trim =
      result.house.component_root->children.front().children.front();
  EXPECT_EQ(trim.anchor, "trim");
  EXPECT_EQ(trim.translation, (std::array<double, 3>{10.0, 20.0, 30.0}));
}

TEST(HouseComponentDeclTest, TopLevelAnchorUsesRootAnchors) {
  const auto result = compile_with_component(
      "component roof.gable_y 1.0.0 as main_roof anchor roof_support");
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.house.component_root.has_value());
  const HouseComponentInstance& root = *result.house.component_root;
  ASSERT_EQ(root.children.size(), 1u);
  EXPECT_EQ(root.children.front().anchor, "roof_support");
  ASSERT_EQ(root.anchors.size(), 12u);
  bool support = false;
  bool center = false;
  bool eave_front = false;
  bool wall_left = false;
  bool floor = false;
  for (const HouseComponentAnchor& anchor : root.anchors) {
    if (anchor.id == "ground") {
      EXPECT_EQ(anchor.origin, (std::array<double, 3>{0, 0, 0}));
    } else if (anchor.id == "roof_support") {
      support = true;
      EXPECT_EQ(anchor.origin, (std::array<double, 3>{0, 0, 3000}));
    } else if (anchor.id == "roof_center") {
      center = true;
      EXPECT_EQ(anchor.origin, (std::array<double, 3>{3000, 4000, 3000}));
    } else if (anchor.id == "eave_front") {
      eave_front = true;
      EXPECT_EQ(anchor.origin, (std::array<double, 3>{3000, 0, 3000}));
    } else if (anchor.id == "wall_left") {
      wall_left = true;
      EXPECT_EQ(anchor.origin, (std::array<double, 3>{0, 4000, 0}));
    } else if (anchor.id == "floor") {
      floor = true;
      EXPECT_EQ(anchor.origin, (std::array<double, 3>{3000, 4000, 0}));
    }
  }
  EXPECT_TRUE(support);
  EXPECT_TRUE(center);
  EXPECT_TRUE(eave_front);
  EXPECT_TRUE(wall_left);
  EXPECT_TRUE(floor);
}

TEST(HouseComponentDeclTest, RejectsInvalidNesting) {
  EXPECT_FALSE(compile_with_component(
                   "component roof.trim_gable_y 1.0.0 as trim in missing "
                   "use trim")
                   .ok);
  EXPECT_FALSE(compile_with_component(
                   "component roof.gable_trimmed 1.0.0 as a in b use trim\n"
                   "component roof.gable_trimmed 1.0.0 as b in a use trim")
                   .ok);
  EXPECT_FALSE(
      compile_with_component(
          "component roof.gable_trimmed 1.0.0 as roof\n"
          "component roof.trim_gable_y 1.0.0 as trim in roof use trim\n"
          "component roof.trim_gable_y 1.0.0 as trim2 in roof use trim")
          .ok);
  EXPECT_FALSE(compile_with_component(
                   "component roof.trim_gable_y 1.0.0 as trim use trim")
                   .ok);
  EXPECT_FALSE(compile_with_component(
                   "component roof.trim_gable_y 1.0.0 as trim in roof")
                   .ok);
}

TEST(HouseComponentDeclTest, ComponentOnlyDeclaration) {
  const auto result = compile_house_declaration(R"(
house "component-only"
units mm
component house.shell 1.0.0 as shell set width 6000 set depth 8000 set height 3000 set wall_thickness 250
component roof.gable_y 1.0.0 as roof at 0 0 3000 set width 6000 set depth 8000 set height 1400
)");
  ASSERT_TRUE(result.ok) << result.error;
  EXPECT_TRUE(result.house.levels.empty());
  ASSERT_TRUE(result.house.component_root.has_value());
  ASSERT_EQ(result.house.component_root->children.size(), 2u);
  EXPECT_EQ(result.house.component_root->children[0].component_id,
            "house.shell");
  EXPECT_EQ(result.house.component_root->children[1].component_id,
            "roof.gable_y");
  EXPECT_EQ(result.house.component_root->children[1].translation,
            (std::array<double, 3>{0, 0, 3000}));
}

TEST(HouseComponentDeclTest, ComponentOnlyRootAnchors) {
  const auto result = compile_house_declaration(R"(
house "component-only-anchors"
units mm
component house.shell 1.0.0 as shell set width 6000 set depth 8000 set height 3000 set wall_thickness 250
component roof.gable_y 1.0.0 as roof anchor roof_support set width 6000 set depth 8000 set height 1400
)");
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_TRUE(result.house.component_root.has_value());
  ASSERT_EQ(result.house.component_root->anchors.size(), 12u);
  bool support = false;
  for (const HouseComponentAnchor& anchor : result.house.component_root->anchors) {
    if (anchor.id == "roof_support") {
      support = true;
      EXPECT_EQ(anchor.origin, (std::array<double, 3>{0, 0, 3000}));
    }
  }
  EXPECT_TRUE(support);
  EXPECT_EQ(result.house.component_root->children[1].anchor, "roof_support");
}

TEST(HouseComponentDeclTest, RejectsMalformedComponentLine) {
  EXPECT_FALSE(
      compile_with_component("component roof.gable_y 1.0.0 main_roof").ok);
  EXPECT_FALSE(
      compile_with_component("component roof.gable_y 1.0.0 as main bogus").ok);
  EXPECT_FALSE(
      compile_with_component("component roof.gable_y 1.0.0 as main at 0 0").ok);
  EXPECT_FALSE(
      compile_with_component("component roof.gable_y 1.0.0 as main at 0 0 nope")
          .ok);
  EXPECT_FALSE(
      compile_with_component("component roof.gable_y 1.0.0 as main set width")
          .ok);
  EXPECT_FALSE(compile_with_component("component roof.gable_y 1.0.0 as main "
                                      "set width 100 set width 200")
                   .ok);
  EXPECT_FALSE(compile_with_component("component roof.gable_y 1.0.0 as same\n"
                                      "component roof.gable_y 1.0.0 as same")
                   .ok);
}

TEST(HouseComponentDeclTest, LegacyDeclarationKeepsNoComponentRoot) {
  const auto result = compile_house_declaration(R"(
house "legacy"
units mm
footprint 5000 6000
walls height 3000 thickness 250 finish plaster
)");
  ASSERT_TRUE(result.ok) << result.error;
  EXPECT_FALSE(result.house.component_root.has_value());
}

}  // namespace
}  // namespace sketchcad
