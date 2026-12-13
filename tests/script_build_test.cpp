#include "sketchcad/script_rebuild.h"

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <string>
#include <variant>

namespace sketchcad {
namespace {

constexpr const char* kSpeakerScript = R"scad(
module section2() {
    difference() {
        cube([215, 150, 215]);
        translate([12, 0, 12]) cube([191, 138, 191]);
    }
}
module section1() {
    difference() {
        cube([215, 150, 215]);
        translate([12, -1, 12]) cube([191, 152, 191]);
    }
}
module baffle() {
    difference() {
        cube([215, 12, 215]);
        translate([107.5, -1, 107.5]) cylinder(h=14, d=147);
    }
}
section2();
translate([0, 160, 0]) section1();
translate([0, 320, 0]) baffle();
)scad";

ScriptBuild build(std::string_view code) {
  const auto parsed = parse_script(code);
  EXPECT_TRUE(std::holds_alternative<ScriptProgram>(parsed));
  const auto result = build_script_model(std::get<ScriptProgram>(parsed));
  EXPECT_TRUE(std::holds_alternative<ScriptBuild>(result))
      << std::get<ScriptFailure>(result).message;
  if (const auto* model = std::get_if<ScriptBuild>(&result)) return *model;
  return {};
}

TEST(ScriptBuild, SpeakerEnclosureProducesThreeSolidsAndTotalVolume) {
  const auto result = build(kSpeakerScript);
  ASSERT_EQ(result.solids.size(), std::size_t(3));
  const double section2 = 215.0 * 150.0 * 215.0 - 191.0 * 138.0 * 191.0;
  const double section1 = 215.0 * 150.0 * 215.0 - 191.0 * 191.0 * 150.0;
  // The pasted baffle script cuts with a Z-axis cylinder, so its hole is a
  // notch in the XZ face rather than a through hole; the build is faithful
  // OpenSCAD geometry. The corrected, rotated baffle is checked separately.
  const double baffle = result.volume - section2 - section1;
  EXPECT_GT(baffle, 525000.0);
  EXPECT_LT(baffle, 535000.0);
  EXPECT_NEAR(result.volume, 3891116.1, 1.0);
  EXPECT_NEAR(result.bounds[3] - result.bounds[0], 215.0, 1e-4);
  EXPECT_NEAR(result.bounds[4] - result.bounds[1], 332.0, 1e-4);
  EXPECT_NEAR(result.bounds[5] - result.bounds[2], 215.0, 1e-4);
}

TEST(ScriptBuild, NestedTranslateMovesOnlyItsChild) {
  const auto result =
      build("translate([10,0,0]) translate([0,20,0]) cube([5,5,5]);");
  ASSERT_EQ(result.solids.size(), std::size_t(1));
  EXPECT_NEAR(result.bounds[0], 10.0, 1e-4);
  EXPECT_NEAR(result.bounds[1], 20.0, 1e-4);
  EXPECT_NEAR(result.volume, 125.0, 1e-6);
}

TEST(ScriptBuild, DifferenceUsesTheFirstChildAsTheBase) {
  const auto result = build(R"(
difference() {
    cube([10, 10, 10]);
    translate([5, 5, 5]) cube([10, 10, 10]);
}
)");
  ASSERT_EQ(result.solids.size(), std::size_t(1));
  EXPECT_NEAR(result.volume, 1000.0 - 125.0, 1e-6);
  EXPECT_NEAR(result.bounds[3], 10.0, 1e-4);
}

TEST(ScriptBuild, EmptyDifferenceFailsWithoutAPartialModel) {
  const auto parsed = parse_script(R"(
difference() {
    cube([10, 10, 10]);
    cube([20, 20, 20]);
}
)");
  ASSERT_TRUE(std::holds_alternative<ScriptProgram>(parsed));
  const auto result = build_script_model(std::get<ScriptProgram>(parsed));
  ASSERT_TRUE(std::holds_alternative<ScriptFailure>(result));
  EXPECT_FALSE(std::get<ScriptFailure>(result).message.empty());
}

TEST(ScriptBuild, RepeatableVolume) {
  const auto first = build(kSpeakerScript);
  const auto second = build(kSpeakerScript);
  EXPECT_DOUBLE_EQ(first.volume, second.volume);
}


TEST(ScriptBuild, EachSectionMatchesItsExactVolume) {
  EXPECT_NEAR(build(R"(
difference() {
    cube([215, 150, 215]);
    translate([12, 0, 12]) cube([191, 138, 191]);
}
)").volume,
              215.0 * 150.0 * 215.0 - 191.0 * 138.0 * 191.0, 1e-3);
  EXPECT_NEAR(build(R"(
difference() {
    cube([215, 150, 215]);
    translate([12, -1, 12]) cube([191, 152, 191]);
}
)").volume,
              215.0 * 150.0 * 215.0 - 191.0 * 191.0 * 150.0, 1e-3);
}

TEST(ScriptBuild, RotatedCylinderCutsAThroughHole) {
  const auto result = build(R"(
difference() {
    cube([215, 12, 215]);
    translate([107.5, -1, 107.5]) rotate([-90, 0, 0]) cylinder(h=14, d=147);
}
)");
  ASSERT_EQ(result.solids.size(), std::size_t(1));
  EXPECT_NEAR(result.volume,
              215.0 * 12.0 * 215.0 -
                  std::numbers::pi_v<double> * 73.5 * 73.5 * 12.0,
              1e-1);
}

TEST(ScriptBuild, RotateFollowsTheCylinderAxis) {
  const auto result = build("rotate([0, 0, 90]) cube([10, 20, 30]);");
  ASSERT_EQ(result.solids.size(), std::size_t(1));
  EXPECT_NEAR(result.bounds[0], -20.0, 1e-4);
  EXPECT_NEAR(result.bounds[3], 0.0, 1e-4);
  EXPECT_NEAR(result.bounds[1], 0.0, 1e-4);
  EXPECT_NEAR(result.bounds[4], 10.0, 1e-4);
  EXPECT_NEAR(result.volume, 6000.0, 1e-3);
}

TEST(ScriptBuild, WritesBinaryStlWithTriangles) {
  const auto result = build(kSpeakerScript);
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto path = std::filesystem::temp_directory_path() /
                    ("sketchcad-script-" + std::to_string(stamp) + ".stl");
  ASSERT_TRUE(write_stl(result.shape, path.string()));
  const auto size = std::filesystem::file_size(path);
  ASSERT_GT(size, 84u);
  std::ifstream file(path, std::ios::binary);
  ASSERT_TRUE(file);
  file.seekg(80);
  std::uint32_t triangles = 0;
  file.read(reinterpret_cast<char*>(&triangles), sizeof(triangles));
  EXPECT_GT(triangles, 0u);
  EXPECT_EQ(size, 84u + std::uintmax_t(triangles) * 50u);
  file.close();
  std::error_code ignored;
  std::filesystem::remove(path, ignored);
}

}  // namespace
}  // namespace sketchcad
