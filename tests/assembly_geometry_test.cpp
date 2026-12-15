#include "sketchcad/assembly_geometry.h"
#include "sketchcad/assembly_interference.h"
#include "sketchcad/part_definition.h"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <utility>
#include <variant>

#include "sketchcad/script_model.h"
#include "sketchcad/script_rebuild.h"

namespace sketchcad {
namespace {
TopoDS_Shape number_block() {
  const auto parsed = parse_script("cube([10, 20, 30]);");
  if (!std::holds_alternative<ScriptProgram>(parsed)) return {};
  const auto result = build_script_model(std::get<ScriptProgram>(parsed));
  if (!std::holds_alternative<ScriptBuild>(result)) return {};
  return std::get<ScriptBuild>(result).shape;
}
}  // namespace

TEST(AssemblyGeometry, RotatesAroundTheComponentCentreAndThenTranslates) {
  const TopoDS_Shape block = number_block();
  ASSERT_FALSE(block.IsNull());
  const auto before = shape_bounds(block);
  ASSERT_TRUE(before);
  const auto placed =
      place_assembly_shape(block, *before, {100, 0, 0}, {0, 0, 90});
  ASSERT_TRUE(placed);
  const auto after = shape_bounds(*placed);
  ASSERT_TRUE(after);
  EXPECT_NEAR((*after)[0], 95.0, 1e-4);
  EXPECT_NEAR((*after)[3], 115.0, 1e-4);
  EXPECT_NEAR((*after)[1], 5.0, 1e-4);
  EXPECT_NEAR((*after)[4], 15.0, 1e-4);
  EXPECT_NEAR((*after)[2], 0.0, 1e-4);
  EXPECT_NEAR((*after)[5], 30.0, 1e-4);
}

TEST(AssemblyGeometry, RejectsNonFinitePlacements) {
  const TopoDS_Shape block = number_block();
  ASSERT_FALSE(block.IsNull());
  const auto before = shape_bounds(block);
  ASSERT_TRUE(before);
  const double nan = std::numeric_limits<double>::quiet_NaN();
  EXPECT_FALSE(place_assembly_shape(block, *before, {nan, 0, 0}, {0, 0, 0}));
  EXPECT_FALSE(place_assembly_shape(block, *before, {0, 0, 0}, {nan, 0, 0}));
}

TEST(AssemblyGeometry, SplitsAnStlIntoConnectedShells) {
  const auto parsed = parse_script(
      "cube([10, 10, 10]); translate([20, 0, 0]) cube([10, 10, 10]);");
  ASSERT_TRUE(std::holds_alternative<ScriptProgram>(parsed));
  const auto built = build_script_model(std::get<ScriptProgram>(parsed));
  ASSERT_TRUE(std::holds_alternative<ScriptBuild>(built));
  const auto& shape = std::get<ScriptBuild>(built).shape;
  const auto path = std::filesystem::temp_directory_path() /
                    "sketchcad-assembly-two-cubes.stl";
  ASSERT_TRUE(write_stl(shape, path.string()));
  const auto imported = read_stl_shells(path.string());
  ASSERT_TRUE(imported.error.empty()) << imported.error;
  ASSERT_EQ(imported.shells.size(), 2u);
  auto first = imported.shells[0].bounds;
  auto second = imported.shells[1].bounds;
  if (first[0] > second[0]) std::swap(first, second);
  EXPECT_NEAR(first[0], 0.0, 1e-4);
  EXPECT_NEAR(first[3], 10.0, 1e-4);
  EXPECT_NEAR(second[0], 20.0, 1e-4);
  EXPECT_NEAR(second[3], 30.0, 1e-4);
  EXPECT_FALSE(imported.shells[0].shape.IsNull());
  EXPECT_FALSE(imported.shells[1].shape.IsNull());
  std::error_code ignored;
  std::filesystem::remove(path, ignored);
}

TEST(AssemblyGeometry, MatchesSelectableReferenceGeometry) {
  const TopoDS_Shape block = number_block();
  AssemblyReference point;
  point.kind = AssemblyReferenceKind::kPoint;
  point.point = {0, 0, 0};
  EXPECT_TRUE(assembly_reference_matches_shape(block, point));
  point.point = {1, 1, 1};
  EXPECT_FALSE(assembly_reference_matches_shape(block, point));

  AssemblyReference plane;
  plane.kind = AssemblyReferenceKind::kPlane;
  plane.point = {0, 0, 0};
  plane.direction = {1, 0, 0};
  EXPECT_TRUE(assembly_reference_matches_shape(block, plane));
  plane.point = {5, 10, 15};
  EXPECT_FALSE(assembly_reference_matches_shape(block, plane));

  AssemblyReference axis;
  axis.kind = AssemblyReferenceKind::kAxis;
  axis.point = {0, 0, 0};
  axis.direction = {1, 0, 0};
  EXPECT_TRUE(assembly_reference_matches_shape(block, axis));
  axis.point = {5, 5, 0};
  EXPECT_FALSE(assembly_reference_matches_shape(block, axis));

  const auto parsed = parse_script("cylinder(h=10, d=10);");
  ASSERT_TRUE(std::holds_alternative<ScriptProgram>(parsed));
  const auto built = build_script_model(std::get<ScriptProgram>(parsed));
  ASSERT_TRUE(std::holds_alternative<ScriptBuild>(built));
  ASSERT_FALSE(std::get<ScriptBuild>(built).solids.empty());
  AssemblyReference cylinder_axis;
  cylinder_axis.kind = AssemblyReferenceKind::kAxis;
  cylinder_axis.point = {0, 0, 5};
  cylinder_axis.direction = {0, 0, 1};
  EXPECT_TRUE(assembly_reference_matches_shape(
      std::get<ScriptBuild>(built).solids.front(), cylinder_axis));
  cylinder_axis.point = {1, 0, 5};
  EXPECT_FALSE(assembly_reference_matches_shape(
      std::get<ScriptBuild>(built).solids.front(), cylinder_axis));
}

TEST(AssemblyGeometry, ExactInterferenceReportsCommonVolume) {
  const TopoDS_Shape block = number_block();
  const auto bounds = shape_bounds(block);
  ASSERT_TRUE(bounds);
  const auto moved =
      place_assembly_shape(block, *bounds, {5, 0, 0}, {0, 0, 0});
  ASSERT_TRUE(moved);
  const std::vector<AssemblyCheckShape> shapes{{block, true}, {*moved, true}};
  const auto overlaps = find_assembly_interference(shapes);
  ASSERT_EQ(overlaps.size(), std::size_t(1));
  EXPECT_TRUE(overlaps.front().exact);
  EXPECT_NEAR(overlaps.front().volume, 3000.0, 1e-3);
  const auto disjoint = place_assembly_shape(block, *bounds, {20, 0, 0}, {0, 0, 0});
  ASSERT_TRUE(disjoint);
  EXPECT_TRUE(find_assembly_interference(
                  std::vector<AssemblyCheckShape>{{block, true}, {*disjoint, true}})
                  .empty());
  const auto touching = place_assembly_shape(block, *bounds, {10, 0, 0}, {0, 0, 0});
  ASSERT_TRUE(touching);
  EXPECT_TRUE(find_assembly_interference(
                  std::vector<AssemblyCheckShape>{{block, true}, {*touching, true}})
                  .empty());
}

TEST(AssemblyGeometry, ExactInterferenceIgnoresAabbFalsePositive) {
  const auto parsed_tube = parse_script(
      "difference() { cube([20,20,20]); translate([5,5,-5]) "
      "cube([10,10,30]); }");
  ASSERT_TRUE(std::holds_alternative<ScriptProgram>(parsed_tube));
  const auto tube = build_script_model(std::get<ScriptProgram>(parsed_tube));
  ASSERT_TRUE(std::holds_alternative<ScriptBuild>(tube));
  ASSERT_FALSE(std::get<ScriptBuild>(tube).solids.empty());
  const TopoDS_Shape tube_shape = std::get<ScriptBuild>(tube).solids.front();
  const auto parsed_cube = parse_script("translate([6,6,0]) cube([8,8,20]);");
  ASSERT_TRUE(std::holds_alternative<ScriptProgram>(parsed_cube));
  const auto cube = build_script_model(std::get<ScriptProgram>(parsed_cube));
  ASSERT_TRUE(std::holds_alternative<ScriptBuild>(cube));
  ASSERT_FALSE(std::get<ScriptBuild>(cube).solids.empty());
  const TopoDS_Shape cube_shape = std::get<ScriptBuild>(cube).solids.front();
  const auto bounds = shape_bounds(cube_shape);
  ASSERT_TRUE(bounds);
  const std::vector<AssemblyCheckShape> inside{{tube_shape, true},
                                                {cube_shape, true}};
  EXPECT_TRUE(find_assembly_interference(inside).empty());
  const auto moved = place_assembly_shape(cube_shape, *bounds, {2, 0, 0},
                                          {0, 0, 0});
  ASSERT_TRUE(moved);
  const auto overlaps =
      find_assembly_interference(std::vector<AssemblyCheckShape>{
          {tube_shape, true}, {*moved, true}});
  ASSERT_EQ(overlaps.size(), std::size_t(1));
  EXPECT_TRUE(overlaps.front().exact);
  EXPECT_GT(overlaps.front().volume, 0.0);
}

TEST(AssemblyGeometry, MarksStlPairAsApproximateAabb) {
  const TopoDS_Shape block = number_block();
  const auto bounds = shape_bounds(block);
  ASSERT_TRUE(bounds);
  const auto moved =
      place_assembly_shape(block, *bounds, {5, 0, 0}, {0, 0, 0});
  ASSERT_TRUE(moved);
  const auto overlaps = find_assembly_interference(
      std::vector<AssemblyCheckShape>{{block, true}, {*moved, false}});
  ASSERT_EQ(overlaps.size(), std::size_t(1));
  EXPECT_FALSE(overlaps.front().exact);
}

TEST(AssemblyGeometry, ReportsMissingAndInvalidStl) {
  const auto missing =
      read_stl_shells("/tmp/sketchcad-no-such-assembly-file.stl");
  EXPECT_FALSE(missing.error.empty());
  EXPECT_TRUE(missing.shells.empty());
  const auto path = std::filesystem::temp_directory_path() /
                    "sketchcad-assembly-empty.stl";
  {
    std::ofstream file(path, std::ios::binary);
    file.write("not an stl", 10);
  }
  const auto invalid = read_stl_shells(path.string());
  EXPECT_FALSE(invalid.error.empty());
  EXPECT_TRUE(invalid.shells.empty());
  std::error_code ignored;
  std::filesystem::remove(path, ignored);
}
}  // namespace sketchcad
