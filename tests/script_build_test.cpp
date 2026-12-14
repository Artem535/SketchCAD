#include "sketchcad/script_rebuild.h"

#include <gtest/gtest.h>

#include <fstream>
#include <iterator>

#include <BRepGProp.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <GProp_GProps.hxx>
#include <BRepBndLib.hxx>
#include <Bnd_Box.hxx>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <string>
#include <variant>
#include <vector>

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


constexpr const char* kEnclosureScript = R"scad(
wall = 12;
outer_w = 210;
sec_h = 150;
inner_w = outer_w - 2*wall;
insert_d = 5.6;
insert_h = 10;

module section2() {
    difference() {
        cube([outer_w, sec_h, outer_w]);
        translate([wall, 0, wall]) cube([inner_w, sec_h - wall, inner_w]);
        translate([wall + 30, sec_h - wall/2, wall + 30])
            rotate([90, 0, 0])
            cylinder(h = wall + 2, d = 37, center = true, $fn = 64);
        translate([outer_w - wall - 30, sec_h - wall/2, outer_w - wall - 30])
            rotate([90, 0, 0])
            cylinder(h = wall + 2, d = 12, center = true, $fn = 32);
        for(x = [25, outer_w - 25]) {
            for(z = [25, outer_w - 25]) {
                translate([x, 0, z])
                    rotate([-90, 0, 0])
                    cylinder(h = insert_h, d = insert_d, $fn = 32);
            }
        }
    }
}

module section1() {
    difference() {
        cube([outer_w, sec_h, outer_w]);
        translate([wall, -1, wall]) cube([inner_w, sec_h + 2, inner_w]);
        for(x = [25, outer_w - 25]) {
            for(z = [25, outer_w - 25]) {
                translate([x, sec_h, z])
                    rotate([-90, 0, 0])
                    cylinder(h = insert_h, d = insert_d, $fn = 32);
            }
        }
        for(x = [15, outer_w - 15]) {
            for(z = [15, outer_w - 15]) {
                translate([x, 0, z])
                    rotate([-90, 0, 0])
                    cylinder(h = insert_h, d = insert_d, $fn = 32);
            }
        }
    }
}

module baffle() {
    difference() {
        cube([outer_w, wall, outer_w]);
        translate([outer_w/2, -1, outer_w/2])
            cylinder(h = wall + 2, d = 147, $fn = 128);
        for(x = [15, outer_w - 15]) {
            for(z = [15, outer_w - 15]) {
                translate([x, -1, z]) cylinder(h = wall + 2, d = 4.5, $fn = 32);
            }
        }
    }
}

section2();
translate([0, 160, 0]) section1();
translate([0, 330, 0]) baffle();
)scad";

TEST(ScriptBuild, EnclosureParametersForLoopsAndCenterCylinders) {
  const auto result = build(kEnclosureScript);
  ASSERT_EQ(result.solids.size(), std::size_t(3));
  const double pi = std::numbers::pi_v<double>;
  const double inner = 186.0;
  // The front is open, so the M4 insert holes on the front face cut empty
  // space; the baffle cylinder is Z-axis in the source, so it cuts a notch.
  const double section2 = 210.0 * 150.0 * 210.0 - inner * 138.0 * inner -
                          pi * (18.5 * 18.5 * 12.0 + 6.0 * 6.0 * 12.0);
  const double section1 = 210.0 * 150.0 * 210.0 - inner * 150.0 * inner;
  const auto volume_of = [](const TopoDS_Shape& solid) {
    GProp_GProps properties;
    BRepGProp::VolumeProperties(solid, properties);
    return properties.Mass();
  };
  EXPECT_NEAR(volume_of(result.solids[0]), section2, 5.0);
  EXPECT_NEAR(volume_of(result.solids[1]), section1, 5.0);
  EXPECT_GT(volume_of(result.solids[2]), 500000.0);
  EXPECT_LT(volume_of(result.solids[2]), 510000.0);
  EXPECT_NEAR(result.volume, section2 + section1 + volume_of(result.solids[2]),
              1e-3);
  EXPECT_NEAR(result.bounds[3] - result.bounds[0], 210.0, 1e-4);
  EXPECT_NEAR(result.bounds[4] - result.bounds[1], 342.0, 1e-4);
  EXPECT_NEAR(result.bounds[5] - result.bounds[2], 210.0, 1e-4);
}

TEST(ScriptBuild, CenterCylinderStraddlesTheOrigin) {
  const auto result = build("cylinder(h = 10, d = 10, center = true);");
  ASSERT_EQ(result.solids.size(), std::size_t(1));
  EXPECT_NEAR(result.bounds[2], -5.0, 1e-4);
  EXPECT_NEAR(result.bounds[5], 5.0, 1e-4);
  EXPECT_NEAR(result.volume, std::numbers::pi_v<double> * 25.0 * 10.0, 1e-1);
}


TEST(ScriptBuild, WritesA3mfArchiveWithAMillimetreMesh) {
  BRepPrimAPI_MakeBox box(10.0, 10.0, 10.0);
  const auto path = std::filesystem::temp_directory_path() /
                    ("sketchcad-cube-" +
                     std::to_string(std::chrono::steady_clock::now()
                                        .time_since_epoch()
                                        .count()) +
                     ".3mf");
  ASSERT_TRUE(write_3mf(box.Shape(), path.string()));
  std::ifstream file(path, std::ios::binary);
  ASSERT_TRUE(file);
  const std::string bytes((std::istreambuf_iterator<char>(file)),
                          std::istreambuf_iterator<char>());
  file.close();
  std::error_code ignored;
  std::filesystem::remove(path, ignored);
  ASSERT_GE(bytes.size(), 4u);
  EXPECT_EQ(bytes.substr(0, 2), "PK");
  EXPECT_NE(bytes.find("3D/3dmodel.model"), std::string::npos);
  EXPECT_NE(bytes.find("unit=\"millimeter\""), std::string::npos);
  std::size_t triangles = 0;
  for (std::size_t at = bytes.find("<triangle ");
       at != std::string::npos;
       at = bytes.find("<triangle ", at + 1))
    ++triangles;
  EXPECT_GE(triangles, 12u);
}

TEST(ScriptBuild, RejectsA3mfExportWithoutTriangles) {
  const TopoDS_Shape empty;
  const auto path = std::filesystem::temp_directory_path() /
                    "sketchcad-empty.3mf";
  EXPECT_FALSE(write_3mf(empty, path.string()));
  EXPECT_FALSE(std::filesystem::exists(path));
}


TEST(ScriptBuild, ColorModifierIsTransparent) {
  const auto result = build(R"(
color("LightBlue") cube([10, 10, 10]);
)");
  ASSERT_EQ(result.solids.size(), std::size_t(1));
  EXPECT_NEAR(result.volume, 1000.0, 1e-6);
}

TEST(ScriptBuild, ColorModifierWorksWithModulesAndVectors) {
  const auto result = build(R"(
module part() { cube([10, 10, 10]); }
color([0.2, 0.4, 0.8]) part();
)");
  ASSERT_EQ(result.solids.size(), std::size_t(1));
  EXPECT_NEAR(result.volume, 1000.0, 1e-6);
}

TEST(ScriptBuild, ColorStringMustBeTerminated) {
  const auto parsed = parse_script("color(\"red) cube([10, 10, 10]);");
  ASSERT_TRUE(std::holds_alternative<ScriptFailure>(parsed));
  EXPECT_NE(std::get<ScriptFailure>(parsed).message.find("unterminated"),
            std::string::npos);
}


TEST(ScriptBuild, WritesOneThreeMfObjectPerBody) {
  BRepPrimAPI_MakeBox first(gp_Pnt(0, 0, 0), 10, 10, 10);
  BRepPrimAPI_MakeBox second(gp_Pnt(20, 0, 0), 10, 10, 10);
  first.Build();
  second.Build();
  ASSERT_TRUE(first.IsDone());
  ASSERT_TRUE(second.IsDone());
  const auto path = std::filesystem::temp_directory_path() / "sketchcad-multi.3mf";
  ASSERT_TRUE(write_3mf({first.Shape(), second.Shape()},
                        {"#3B82F6FF", "#F5E6C8FF"}, path.string()));
  std::ifstream file(path, std::ios::binary);
  ASSERT_TRUE(file);
  const std::string bytes((std::istreambuf_iterator<char>(file)),
                          std::istreambuf_iterator<char>());
  EXPECT_NE(bytes.find("<object id=\"2\""), std::string::npos);
  EXPECT_NE(bytes.find("<item objectid=\"2\"/>"), std::string::npos);
  EXPECT_NE(bytes.find("basematerials"), std::string::npos);
  EXPECT_NE(bytes.find("#3B82F6FF"), std::string::npos);
  EXPECT_NE(bytes.find("pindex=\"1\""), std::string::npos);
}

TEST(ScriptBuild, ThreeMfGroupsEqualMaterialsAndWritesObjectNames) {
  BRepPrimAPI_MakeBox first(gp_Pnt(0, 0, 0), 10, 10, 10);
  BRepPrimAPI_MakeBox second(gp_Pnt(20, 0, 0), 10, 10, 10);
  BRepPrimAPI_MakeBox third(gp_Pnt(40, 0, 0), 10, 10, 10);
  first.Build();
  second.Build();
  third.Build();
  ASSERT_TRUE(first.IsDone());
  ASSERT_TRUE(second.IsDone());
  ASSERT_TRUE(third.IsDone());
  const auto path = std::filesystem::temp_directory_path() / "sketchcad-styles.3mf";
  const std::vector<ThreeMfStyle> styles{
      {"Housing left", "Graphite", "#1B1F24FF"},
      {"L & R", "Graphite", "#1B1F24FF"},
      {"Inlay & stars", "Silver", "#E8E6E3FF"},
  };
  ASSERT_TRUE(write_3mf_styles({first.Shape(), second.Shape(), third.Shape()}, styles,
                        path.string()));
  std::ifstream file(path, std::ios::binary);
  ASSERT_TRUE(file);
  const std::string bytes((std::istreambuf_iterator<char>(file)),
                          std::istreambuf_iterator<char>());
  const auto count = [&](const std::string& needle) {
    std::size_t result = 0;
    for (std::size_t at = bytes.find(needle); at != std::string::npos;
         at = bytes.find(needle, at + 1))
      ++result;
    return result;
  };
  EXPECT_EQ(count("<m:base "), std::size_t(2));
  EXPECT_EQ(count("pindex=\"0\""), std::size_t(2));
  EXPECT_NE(bytes.find("name=\"Housing left\""), std::string::npos);
  EXPECT_NE(bytes.find("name=\"L &amp; R\""), std::string::npos);
  EXPECT_NE(bytes.find("name=\"Inlay &amp; stars\""), std::string::npos);
  EXPECT_NE(bytes.find("name=\"Graphite\" displaycolor=\"#1B1F24FF\""),
            std::string::npos);
  EXPECT_NE(bytes.find("name=\"Silver\" displaycolor=\"#E8E6E3FF\""),
            std::string::npos);
}
}  // namespace
}  // namespace sketchcad
