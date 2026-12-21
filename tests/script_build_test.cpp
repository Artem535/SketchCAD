#include "sketchcad/script_rebuild.h"

#include <gtest/gtest.h>

#include <fstream>
#include <iterator>

#include <BRepClass3d_SolidClassifier.hxx>
#include <BRepGProp.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <GProp_GProps.hxx>
#include <TopAbs_State.hxx>
#include <gp_Pnt.hxx>
#include <BRepBndLib.hxx>
#include <Bnd_Box.hxx>

#include <array>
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

constexpr const char* kLayoutScript = R"scad(
module cut_block() {
    difference() {
        cube([20, 10, 10]);
        translate([5, 0, 5]) cube([10, 10, 5]);
    }
}
cut_block();
translate([0, 20, 0]) cut_block();
translate([0, 40, 0]) cube([20, 10, 10]);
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

TEST(ScriptBuild, ProducesThreeSolidsAndTotalVolume) {
  const auto result = build(kLayoutScript);
  ASSERT_EQ(result.solids.size(), std::size_t(3));
  const double cut_block = 20.0 * 10.0 * 10.0 - 10.0 * 10.0 * 5.0;
  const double solid_block = 20.0 * 10.0 * 10.0;
  EXPECT_NEAR(result.volume, 2.0 * cut_block + solid_block, 1e-6);
  EXPECT_NEAR(result.bounds[3] - result.bounds[0], 20.0, 1e-4);
  EXPECT_NEAR(result.bounds[4] - result.bounds[1], 50.0, 1e-4);
  EXPECT_NEAR(result.bounds[5] - result.bounds[2], 10.0, 1e-4);
}

TEST(ScriptBuild, EachLayoutSolidKeepsItsOwnVolumeAndBounds) {
  const auto result = build(kLayoutScript);
  ASSERT_EQ(result.solids.size(), std::size_t(3));
  const double expected[3] = {
      20.0 * 10.0 * 10.0 - 10.0 * 10.0 * 5.0,
      20.0 * 10.0 * 10.0 - 10.0 * 10.0 * 5.0,
      20.0 * 10.0 * 10.0,
  };
  const double y_min[3] = {0.0, 20.0, 40.0};
  const double y_max[3] = {10.0, 30.0, 50.0};
  for (std::size_t index = 0; index < result.solids.size(); ++index) {
    GProp_GProps properties;
    BRepGProp::VolumeProperties(result.solids[index], properties);
    EXPECT_NEAR(properties.Mass(), expected[index], 1e-6);
    Bnd_Box box;
    BRepBndLib::Add(result.solids[index], box);
    double x_min = 0, y_low = 0, z_min = 0, x_max = 0, y_high = 0, z_max = 0;
    box.Get(x_min, y_low, z_min, x_max, y_high, z_max);
    EXPECT_NEAR(x_min, 0.0, 1e-4);
    EXPECT_NEAR(x_max, 20.0, 1e-4);
    EXPECT_NEAR(y_low, y_min[index], 1e-4);
    EXPECT_NEAR(y_high, y_max[index], 1e-4);
    EXPECT_NEAR(z_min, 0.0, 1e-4);
    EXPECT_NEAR(z_max, 10.0, 1e-4);
  }
}

TEST(ScriptBuild, ThroughHoleIsAtTheRequestedPosition) {
  const auto result = build(R"(
difference() {
    cube([60, 20, 40]);
    translate([45, -1, 25]) rotate([-90, 0, 0]) cylinder(h = 22, d = 8);
}
)");
  ASSERT_EQ(result.solids.size(), std::size_t(1));
  EXPECT_NEAR(result.volume,
              60.0 * 20.0 * 40.0 -
                  std::numbers::pi_v<double> * 4.0 * 4.0 * 20.0,
              1e-1);
  BRepClass3d_SolidClassifier at_hole(result.shape, gp_Pnt(45, 10, 25), 1e-7);
  BRepClass3d_SolidClassifier in_body(result.shape, gp_Pnt(10, 10, 10), 1e-7);
  EXPECT_EQ(at_hole.State(), TopAbs_OUT);
  EXPECT_EQ(in_body.State(), TopAbs_IN);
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
  const auto first = build(kLayoutScript);
  const auto second = build(kLayoutScript);
  EXPECT_DOUBLE_EQ(first.volume, second.volume);
}


TEST(ScriptBuild, RotatedCylinderCutsAThroughHole) {
  const auto result = build(R"(
difference() {
    cube([40, 10, 40]);
    translate([20, -1, 20]) rotate([-90, 0, 0]) cylinder(h = 12, d = 10);
}
)");
  ASSERT_EQ(result.solids.size(), std::size_t(1));
  EXPECT_NEAR(result.volume,
              40.0 * 10.0 * 40.0 -
                  std::numbers::pi_v<double> * 5.0 * 5.0 * 10.0,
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
  const auto result = build(kLayoutScript);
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


constexpr const char* kParametricScript = R"scad(
wall = 4;
outer_w = 30;
step = outer_w + 2*wall;

for (i = [0, 1, 2]) {
    translate([i * step, 0, 0]) cube([outer_w, outer_w, outer_w]);
}
translate([0, 0, outer_w + wall])
    cylinder(h = 6, d = 8, center = true, $fn = 16);
)scad";

TEST(ScriptBuild, ParametricForLoopsAndCenterCylinders) {
  const auto result = build(kParametricScript);
  ASSERT_EQ(result.solids.size(), std::size_t(4));
  const double cubes = 3.0 * 30.0 * 30.0 * 30.0;
  const double cylinder = std::numbers::pi_v<double> * 4.0 * 4.0 * 6.0;
  EXPECT_NEAR(result.volume, cubes + cylinder, 1e-3);
  EXPECT_NEAR(result.bounds[3] - result.bounds[0], 110.0, 1e-4);
  EXPECT_NEAR(result.bounds[4] - result.bounds[1], 34.0, 1e-4);
  EXPECT_NEAR(result.bounds[5] - result.bounds[2], 37.0, 1e-4);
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
  EXPECT_EQ(bytes.find("<m:basematerials"), std::string::npos);
  EXPECT_NE(bytes.find("<m:colorgroup id=\"3\""), std::string::npos);
  EXPECT_NE(bytes.find("<m:colorgroup id=\"4\""), std::string::npos);
  EXPECT_NE(bytes.find("<m:color color=\"#3B82F6FF\"/>"), std::string::npos);
  EXPECT_NE(bytes.find("<m:color color=\"#F5E6C8FF\"/>"), std::string::npos);
  EXPECT_NE(bytes.find("pindex=\"0\""), std::string::npos);
  EXPECT_NE(bytes.find("p1=\"0\""), std::string::npos);
}

TEST(ScriptBuild, ThreeMfGroupsEqualColorsAndWritesObjectNames) {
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
  EXPECT_EQ(count("<m:colorgroup id=\""), std::size_t(2));
  EXPECT_EQ(count("<m:color color=\"#1B1F24FF\"/>"), std::size_t(1));
  EXPECT_EQ(count("<m:color color=\"#E8E6E3FF\"/>"), std::size_t(1));
  EXPECT_EQ(count("<m:basematerials"), std::size_t(0));
  EXPECT_NE(bytes.find("<m:colorgroup id=\"4\""), std::string::npos);
  EXPECT_NE(bytes.find("<m:colorgroup id=\"5\""), std::string::npos);
  EXPECT_EQ(count("pid=\"4\""), std::size_t(2));
  EXPECT_NE(bytes.find("pid=\"5\""), std::string::npos);
  EXPECT_EQ(count("pindex=\"0\""), std::size_t(3));
  EXPECT_EQ(count("p1=\"0\""), std::size_t(36));
  EXPECT_NE(bytes.find("name=\"Housing left\""), std::string::npos);
  EXPECT_NE(bytes.find("name=\"L &amp; R\""), std::string::npos);
  EXPECT_NE(bytes.find("name=\"Inlay &amp; stars\""), std::string::npos);
}

TEST(ScriptBuild, WeldsCoincidentVerticesInThreeMfMeshes) {
  BRepPrimAPI_MakeBox box(10.0, 10.0, 10.0);
  box.Build();
  ASSERT_TRUE(box.IsDone());
  const auto path = std::filesystem::temp_directory_path() /
                    "sketchcad-welded.3mf";
  ASSERT_TRUE(write_3mf(box.Shape(), path.string()));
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
  EXPECT_EQ(count("<vertex "), std::size_t(8));
  EXPECT_EQ(count("<triangle "), std::size_t(12));
}

TEST(ScriptBuild, WritesPrintProjectWithPlatesPartsAndExtruders) {
  BRepPrimAPI_MakeBox body(gp_Pnt(0, 0, 0), 10, 10, 10);
  BRepPrimAPI_MakeBox inlay(gp_Pnt(0, 0, 0), 5, 5, 5);
  body.Build();
  inlay.Build();
  ASSERT_TRUE(body.IsDone());
  ASSERT_TRUE(inlay.IsDone());
  const std::vector<ThreeMfPrintPlate> plates{
      {"Section",
       1,
       {{0, {50, 50, 0}, {0, 0, 0}, "Body", 1},
        {1, {100, 50, 0}, {0, 0, 0}, "Inlay", 2}}},
      {"Baffle", 1, {{0, {100, 100, 0}, {0, 0, 0}, "Baffle", 1}}},
  };
  const auto path = std::filesystem::temp_directory_path() /
                    "sketchcad-print.3mf";
  ASSERT_TRUE(write_3mf_print_project(
      {body.Shape(), inlay.Shape()}, plates, 2, 256.0, 256.0, 250.0,
      R"({"printable_area":["0x0","256x0","256x256","0x256"]})",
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
  EXPECT_EQ(bytes.substr(0, 2), "PK");
  EXPECT_NE(bytes.find("requiredextensions=\"p\""), std::string::npos);
  EXPECT_NE(bytes.find("p:path=\"/3D/Objects/object_1.model\""),
            std::string::npos);
  EXPECT_NE(bytes.find("p:path=\"/3D/Objects/object_2.model\""),
            std::string::npos);
  EXPECT_NE(bytes.find("p:path=\"/3D/Objects/object_3.model\""),
            std::string::npos);
  EXPECT_NE(bytes.find("Metadata/model_settings.config"),
            std::string::npos);
  EXPECT_NE(bytes.find("Metadata/project_settings.config"),
            std::string::npos);
  EXPECT_EQ(count("<plate>"), std::size_t(2));
  EXPECT_NE(bytes.find("<metadata key=\"plater_id\" value=\"1\"/>"),
            std::string::npos);
  EXPECT_NE(bytes.find("<metadata key=\"plater_id\" value=\"2\"/>"),
            std::string::npos);
  EXPECT_NE(bytes.find("<metadata key=\"plater_name\" value=\"\"/>"),
            std::string::npos);
  EXPECT_NE(bytes.find("<metadata key=\"extruder\" value=\"2\"/>"),
            std::string::npos);
  EXPECT_NE(bytes.find("<object id=\"2\""), std::string::npos);
  EXPECT_NE(bytes.find("<object id=\"4\""), std::string::npos);
  EXPECT_NE(bytes.find("<item objectid=\"2\""), std::string::npos);
  EXPECT_NE(bytes.find("<item objectid=\"4\""), std::string::npos);
  EXPECT_NE(bytes.find("transform=\"1 0 0 0 1 0 0 0 1 307.2 0 0\""),
            std::string::npos);
}

bool rejected(std::string_view code) {
  const auto parsed = parse_script(code);
  if (!std::holds_alternative<ScriptProgram>(parsed)) return true;
  return std::holds_alternative<ScriptFailure>(
      build_script_model(std::get<ScriptProgram>(parsed)));
}

TEST(ScriptBuild, ExtrudesSquarePolygonAndCircleProfiles) {
  const auto square = build("linear_extrude(height=5) square([10,10]);");
  ASSERT_EQ(square.solids.size(), std::size_t(1));
  EXPECT_NEAR(square.volume, 500.0, 1e-6);
  const auto circle = build("linear_extrude(height=5) circle(d=10);");
  EXPECT_NEAR(circle.volume, std::numbers::pi_v<double> * 25.0 * 5.0, 1e-2);
  const auto polygon = build(R"(
linear_extrude(height=5) polygon([[0,0],[10,0],[10,10],[0,10]]);
)");
  EXPECT_NEAR(polygon.volume, 500.0, 1e-6);
}

TEST(ScriptBuild, LinearExtrudeScaleTapers) {
  const auto result =
      build("linear_extrude(height=10, scale=0.5) square([10,10]);");
  ASSERT_EQ(result.solids.size(), std::size_t(1));
  const double expected = 10.0 / 3.0 * (100.0 + 25.0 +
                                        std::sqrt(100.0 * 25.0));
  EXPECT_NEAR(result.volume, expected, 1e-3);
  EXPECT_NEAR(result.bounds[2], 0.0, 1e-6);
  EXPECT_NEAR(result.bounds[5], 10.0, 1e-6);
  EXPECT_TRUE(rejected("linear_extrude(height=5, scale=0) square([10,10]);"));
}

TEST(ScriptBuild, ExtrudesProfileWithHoleAndCenter) {
  const auto with_hole = build(R"(
linear_extrude(height=5) difference() {
  square([20,20]);
  translate([10,10]) circle(d=10);
}
)");
  ASSERT_EQ(with_hole.solids.size(), std::size_t(1));
  EXPECT_NEAR(with_hole.volume,
              (20.0 * 20.0 - std::numbers::pi_v<double> * 25.0) * 5.0, 1e-1);
  const auto centered =
      build("linear_extrude(height=5, center=true) square([10,10]);");
  EXPECT_NEAR(centered.bounds[2], -2.5, 1e-6);
  EXPECT_NEAR(centered.bounds[5], 2.5, 1e-6);
}

TEST(ScriptBuild, ExtrudesTransformedAndUnionedProfiles) {
  const auto moved =
      build("linear_extrude(height=5) translate([10,0]) square([10,10]);");
  EXPECT_NEAR(moved.bounds[0], 10.0, 1e-6);
  EXPECT_NEAR(moved.bounds[3], 20.0, 1e-6);
  const auto rotated =
      build("linear_extrude(height=5) rotate([0,0,90]) square([10,20]);");
  EXPECT_NEAR(rotated.bounds[0], -20.0, 1e-6);
  EXPECT_NEAR(rotated.bounds[3], 0.0, 1e-6);
  const auto disjoint = build(R"(
linear_extrude(height=5) union() {
  square([10,10]);
  translate([20,0,0]) square([10,10]);
}
)");
  EXPECT_EQ(disjoint.solids.size(), std::size_t(2));
}

TEST(ScriptBuild, RejectsUsing2DOutsideExtrudeAndBad2DTransforms) {
  EXPECT_TRUE(rejected("square([10,10]);"));
  EXPECT_TRUE(rejected("linear_extrude(height=5) cube([10,10,10]);"));
  EXPECT_TRUE(rejected(
      "linear_extrude(height=5) translate([0,0,1]) square([10,10]);"));
  EXPECT_TRUE(rejected(
      "linear_extrude(height=5) rotate([0,90,0]) square([10,10]);"));
  EXPECT_TRUE(rejected(
      "difference() { cube([10,10,10]); square([5,5]); }"));
}

TEST(ScriptBuild, RevolvesProfilesFullHalfAndTouchingAxis) {
  const auto full = build(R"(
rotate_extrude(angle=360) translate([10,0]) square([10,20]);
)");
  EXPECT_NEAR(full.volume,
              std::numbers::pi_v<double> * (20.0 * 20.0 - 10.0 * 10.0) * 20.0,
              1e-1);
  const auto half = build(R"(
rotate_extrude(angle=180) translate([10,0]) square([10,20]);
)");
  EXPECT_NEAR(half.volume,
              std::numbers::pi_v<double> * (20.0 * 20.0 - 10.0 * 10.0) * 20.0 /
                  2.0,
              1e-1);
  const auto cylinder = build("rotate_extrude() square([10,20]);");
  EXPECT_NEAR(cylinder.volume,
              std::numbers::pi_v<double> * 10.0 * 10.0 * 20.0, 1e-1);
}

TEST(ScriptBuild, RevolvesProfileWithHoleAnd2DTransform) {
  const auto hollow = build(R"(
rotate_extrude() difference() {
  translate([10,0]) square([20,20]);
  translate([15,5]) square([10,10]);
}
)");
  EXPECT_NEAR(hollow.volume,
              std::numbers::pi_v<double> *
                  ((30.0 * 30.0 - 10.0 * 10.0) * 20.0 -
                   (25.0 * 25.0 - 15.0 * 15.0) * 10.0),
              1e-1);
  const auto rotated = build(R"(
rotate_extrude() rotate([0,0,-90]) translate([10,0]) square([5,10]);
)");
  EXPECT_NEAR(rotated.volume, std::numbers::pi_v<double> * 10.0 * 10.0 * 5.0,
              1e-1);
}

TEST(ScriptBuild, RejectsInvalidRotateExtrudeGeometry) {
  EXPECT_TRUE(rejected("rotate_extrude() cube([10,10,10]);"));
  EXPECT_TRUE(rejected(
      "rotate_extrude() translate([-5,0]) square([10,10]);"));
  EXPECT_TRUE(rejected(
      "rotate_extrude() translate([0,0,1]) square([10,10]);"));
  EXPECT_TRUE(rejected(
      "rotate_extrude() rotate([90,0,0]) square([10,10]);"));
}

TEST(ScriptBuild, ChamfersAndFilletsAllEdges) {
  const auto chamfer = build("chamfer(2) cube([20,20,20]);");
  EXPECT_LT(chamfer.volume, 8000);
  EXPECT_GT(chamfer.volume, 7000);
  EXPECT_NEAR(chamfer.bounds[0], 0.0, 1e-6);
  EXPECT_NEAR(chamfer.bounds[3], 20.0, 1e-6);
  const auto fillet = build("fillet(2) cube([20,20,20]);");
  EXPECT_LT(fillet.volume, 8000);
  EXPECT_GT(fillet.volume, 7000);
  const auto smaller_chamfer = build("chamfer(1) cube([20,20,20]);");
  EXPECT_GT(smaller_chamfer.volume, chamfer.volume);
  const auto smaller_fillet = build("fillet(1) cube([20,20,20]);");
  EXPECT_GT(smaller_fillet.volume, fillet.volume);
}

TEST(ScriptBuild, RejectsBadEdgeToolChildren) {
  EXPECT_TRUE(rejected("chamfer(2) square([10,10]);"));
  EXPECT_TRUE(rejected("fillet(2) square([10,10]);"));
  EXPECT_TRUE(rejected("chamfer(100) cube([20,20,20]);"));
  EXPECT_TRUE(rejected("fillet(100) cube([20,20,20]);"));
}

TEST(ScriptBuild, MirrorsCubesAndComposesWithTransforms) {
  const auto mirrored = build(R"(
mirror([1,0,0]) translate([20,0,0]) cube([10,10,10]);
)");
  EXPECT_NEAR(mirrored.volume, 1000.0, 1e-6);
  EXPECT_NEAR(mirrored.bounds[0], -30.0, 1e-6);
  EXPECT_NEAR(mirrored.bounds[3], -20.0, 1e-6);
  const auto two_d = build(R"(
mirror([1,0]) translate([20,0,0]) cube([10,10,10]);
)");
  EXPECT_NEAR(two_d.bounds[0], -30.0, 1e-6);
  const auto grouped = build(R"(
mirror([1,0,0]) {
  cube([10,10,10]);
  translate([20,0,0]) cube([10,10,10]);
}
)");
  EXPECT_NEAR(grouped.volume, 2000.0, 1e-6);
  EXPECT_NEAR(grouped.bounds[0], -30.0, 1e-6);
  EXPECT_NEAR(grouped.bounds[3], 0.0, 1e-6);
  const auto composed = build(R"(
translate([100,0,0]) mirror([1,0,0]) translate([20,0,0]) cube([10,10,10]);
)");
  EXPECT_NEAR(composed.bounds[0], 70.0, 1e-6);
  EXPECT_NEAR(composed.bounds[3], 80.0, 1e-6);
}

TEST(ScriptBuild, RejectsInvalidMirrorGeometry) {
  EXPECT_TRUE(rejected("mirror([0,0,0]) cube([10,10,10]);"));
  EXPECT_TRUE(rejected("mirror([1,0,0]) square([10,10]);"));
}


TEST(ScriptBuild, ShellHollowsCubesAndOpensSelectedSide) {
  const auto top = build("shell(2) cube([20,20,20]);");
  EXPECT_NEAR(top.volume, 3392.0, 1e-2);
  EXPECT_NEAR(top.bounds[0], 0.0, 1e-6);
  EXPECT_NEAR(top.bounds[3], 20.0, 1e-6);
  EXPECT_NEAR(top.bounds[5], 20.0, 1e-6);
  const auto bottom = build(
      "shell(thickness=2, opening=\"bottom\") cube([20,20,20]);");
  EXPECT_NEAR(bottom.volume, 3392.0, 1e-2);
  const auto front = build(
      "shell(2, \"front\") cube([20,20,20]);");
  EXPECT_NEAR(front.volume, 3392.0, 1e-2);
}

TEST(ScriptBuild, RejectsBadShellChildrenAndSizes) {
  EXPECT_TRUE(rejected("shell(2) square([10,10]);"));
  EXPECT_TRUE(rejected("shell(100) cube([20,20,20]);"));
}


TEST(ScriptBuild, Mirrors2DProfilesInExtrudeAndRevolve) {
  const auto extruded = build(R"(
linear_extrude(height=5) mirror([1,0,0]) translate([10,0]) square([10,20]);
)");
  EXPECT_NEAR(extruded.volume, 1000.0, 1e-6);
  EXPECT_NEAR(extruded.bounds[0], -20.0, 1e-6);
  EXPECT_NEAR(extruded.bounds[3], -10.0, 1e-6);
  const auto revolved = build(R"(
rotate_extrude(angle=360) mirror([0,1,0]) translate([10,0]) square([10,20]);
)");
  EXPECT_NEAR(revolved.volume,
              std::numbers::pi_v<double> * (20.0 * 20.0 - 10.0 * 10.0) * 20.0,
              1e-1);
  EXPECT_NEAR(revolved.bounds[2], -20.0, 1e-6);
  EXPECT_NEAR(revolved.bounds[5], 0.0, 1e-6);
}

TEST(ScriptBuild, RejectsOutOfPlane2DMirror) {
  EXPECT_TRUE(rejected(
      "linear_extrude(height=5) mirror([0,0,1]) square([10,10]);"));
  EXPECT_TRUE(rejected(
      "rotate_extrude(angle=360) mirror([1,0,1]) square([10,10]);"));
}

TEST(ScriptBuild, RejectsPrintProjectPartsOutsideTheBed) {
  BRepPrimAPI_MakeBox box(10.0, 10.0, 10.0);
  box.Build();
  ASSERT_TRUE(box.IsDone());
  const std::vector<ThreeMfPrintPlate> plates{
      {"Outside", 1, {{0, {300, 0, 0}, {0, 0, 0}, "Body", 1}}}};
  const auto path = std::filesystem::temp_directory_path() /
                    "sketchcad-print-outside.3mf";
  EXPECT_FALSE(write_3mf_print_project({box.Shape()}, plates, 1, 256.0, 256.0,
                                       250.0, "{}", path.string()));
  EXPECT_FALSE(std::filesystem::exists(path));
}

}  // namespace
}  // namespace sketchcad
