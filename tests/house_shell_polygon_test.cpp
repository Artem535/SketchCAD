#include <gtest/gtest.h>

#include <array>
#include <string>
#include <vector>

#include "sketchcad/house_declarative.h"
#include "sketchcad/house_shell_polygon.h"
#include "sketchcad/sketch.h"

namespace sketchcad {
namespace {

TEST(HouseShellPolygon, GeneratesLShapedComponentLine) {
  const std::vector<Position> contour{{4500, 0},    {12000, 0},
                                      {12000, 8000}, {0, 8000},
                                      {0, 2500},     {4500, 2500}};
  HouseShellPolygonOptions options;
  options.wall_height = 3000.0;
  options.wall_thickness = 200.0;
  const auto line = house_shell_polygon_component_line(contour, options);
  ASSERT_TRUE(line.has_value());
  EXPECT_NE(line->find("component house.shell_polygon 1.0.0 as shell"),
            std::string::npos);
  EXPECT_NE(line->find("set n 6"), std::string::npos);
  EXPECT_NE(line->find("set width 12000"), std::string::npos);
  EXPECT_NE(line->find("set depth 8000"), std::string::npos);
  const auto compiled = compile_house_declaration(
      "house \"sketch-l\"\nunits mm\n" + *line + "\n");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  EXPECT_TRUE(compiled.house.levels.empty());
  ASSERT_TRUE(compiled.house.component_root.has_value());
  ASSERT_EQ(compiled.house.component_root->children.size(), 1u);
  EXPECT_EQ(compiled.house.component_root->children.front().component_id,
            "house.shell_polygon");
}

TEST(HouseShellPolygon, DropsRepeatedClosingVertex) {
  const std::vector<Position> contour{{0, 0}, {4000, 0}, {4000, 3000},
                                      {0, 3000}, {0, 0}};
  const auto line = house_shell_polygon_component_line(contour);
  ASSERT_TRUE(line.has_value());
  EXPECT_NE(line->find("set n 4"), std::string::npos);
}

TEST(HouseShellPolygon, RejectsInvalidContours) {
  EXPECT_FALSE(house_shell_polygon_component_line({{0, 0}, {1, 0}}).has_value());
  EXPECT_FALSE(house_shell_polygon_component_line(
                   {{0, 0}, {1, 0}, {2, 0}}).has_value());
  std::vector<Position> many;
  for (int i = 0; i < 17; ++i) many.push_back({double(i), double(i * i)});
  EXPECT_FALSE(house_shell_polygon_component_line(many).has_value());
}

TEST(HouseShellPolygon, ExtractsClosedSketchContour) {
  Sketch sketch;
  const auto polyline = sketch.create_polyline(
      {{{4500, 0}, {12000, 0}, {12000, 8000}, {0, 8000}, {0, 2500},
        {4500, 2500}}},
      true);
  ASSERT_TRUE(polyline.has_value());
  const auto contour = closed_sketch_contour(sketch);
  ASSERT_TRUE(contour.has_value());
  ASSERT_EQ(contour->size(), 6u);
  EXPECT_NEAR((*contour)[0].x, 4500.0, 1e-6);
}

TEST(HouseShellPolygon, RejectsOpenOrCurvedSketches) {
  Sketch open;
  ASSERT_TRUE(open.create_polyline(
      {{{0, 0}, {4000, 0}, {4000, 3000}}}, false).has_value());
  EXPECT_FALSE(closed_sketch_contour(open).has_value());
  Sketch curved;
  const auto center = curved.create_point({0, 0});
  ASSERT_TRUE(center.has_value());
  ASSERT_TRUE(curved.create_circle(center.value(), 1000).has_value());
  EXPECT_FALSE(closed_sketch_contour(curved).has_value());
}

}  // namespace
}  // namespace sketchcad
