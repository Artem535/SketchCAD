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
