#include "sketchcad/script_model.h"

#include <gtest/gtest.h>

#include <string>
#include <variant>

namespace sketchcad {
namespace {

constexpr const char* kSpeakerScript = R"scad(
// --- СЕКЦИЯ 2 (Задняя: открыта спереди) ---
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

ScriptFailure failure_of(std::string_view code) {
  const auto parsed = parse_script(code);
  EXPECT_TRUE(std::holds_alternative<ScriptFailure>(parsed)) << code;
  if (const auto* failure = std::get_if<ScriptFailure>(&parsed)) return *failure;
  return {};
}

TEST(ScriptModel, ParsesTheSpeakerEnclosure) {
  const auto parsed = parse_script(kSpeakerScript);
  ASSERT_TRUE(std::holds_alternative<ScriptProgram>(parsed));
  if (const auto* failure = std::get_if<ScriptFailure>(&parsed))
    FAIL() << failure->line << ": " << failure->message;
  const auto& program = std::get<ScriptProgram>(parsed);
  ASSERT_EQ(program.roots.size(), std::size_t(3));

  const auto& first = program.roots[0];
  ASSERT_EQ(first.kind, ScriptNode::Kind::kDifference);
  ASSERT_EQ(first.children.size(), std::size_t(2));
  EXPECT_EQ(first.children[0].kind, ScriptNode::Kind::kBox);
  EXPECT_EQ(first.children[0].size, (ScriptVector{215, 150, 215}));
  EXPECT_EQ(first.children[1].kind, ScriptNode::Kind::kTranslate);
  EXPECT_EQ(first.children[1].offset, (ScriptVector{12, 0, 12}));
  ASSERT_EQ(first.children[1].children.size(), std::size_t(1));
  EXPECT_EQ(first.children[1].children[0].size, (ScriptVector{191, 138, 191}));

  const auto& third = program.roots[2];
  ASSERT_EQ(third.kind, ScriptNode::Kind::kTranslate);
  EXPECT_EQ(third.offset, (ScriptVector{0, 320, 0}));
  ASSERT_EQ(third.children.size(), std::size_t(1));
  ASSERT_EQ(third.children[0].kind, ScriptNode::Kind::kDifference);
  ASSERT_EQ(third.children[0].children.size(), std::size_t(2));
  const auto& hole = third.children[0].children[1];
  ASSERT_EQ(hole.kind, ScriptNode::Kind::kTranslate);
  EXPECT_EQ(hole.offset, (ScriptVector{107.5, -1, 107.5}));
  ASSERT_EQ(hole.children.size(), std::size_t(1));
  const auto& cylinder = hole.children[0];
  EXPECT_EQ(cylinder.kind, ScriptNode::Kind::kCylinder);
  EXPECT_DOUBLE_EQ(cylinder.height, 14);
  EXPECT_DOUBLE_EQ(cylinder.radius, 73.5);
}

TEST(ScriptModel, EvaluatesVariablesAndArithmetic) {
  const auto parsed = parse_script(R"(
wall = 12;
half = wall / 2;
cube([wall * 2, 10 + 5, half * 10]);
)");
  ASSERT_TRUE(std::holds_alternative<ScriptProgram>(parsed));
  const auto& program = std::get<ScriptProgram>(parsed);
  ASSERT_EQ(program.roots.size(), std::size_t(1));
  EXPECT_EQ(program.roots[0].kind, ScriptNode::Kind::kBox);
  EXPECT_EQ(program.roots[0].size, (ScriptVector{24, 15, 60}));
}

TEST(ScriptModel, ModuleAssignmentsStayInsideTheCall) {
  const auto parsed = parse_script(R"(
size = 4;
module m() {
    size = 9;
    cube([size, 1, 1]);
}
m();
cube([size, 1, 1]);
)");
  ASSERT_TRUE(std::holds_alternative<ScriptProgram>(parsed));
  const auto& program = std::get<ScriptProgram>(parsed);
  ASSERT_EQ(program.roots.size(), std::size_t(2));
  EXPECT_EQ(program.roots[0].size, (ScriptVector{9, 1, 1}));
  EXPECT_EQ(program.roots[1].size, (ScriptVector{4, 1, 1}));
}

TEST(ScriptModel, SupportsUnionAndNestedTranslate) {
  const auto parsed = parse_script(R"(
union() {
    cube([2, 2, 2]);
    translate([5, 0, 0]) translate([0, 3, 0]) cube([1, 1, 1]);
}
)");
  ASSERT_TRUE(std::holds_alternative<ScriptProgram>(parsed));
  const auto& program = std::get<ScriptProgram>(parsed);
  ASSERT_EQ(program.roots.size(), std::size_t(1));
  const auto& root = program.roots[0];
  ASSERT_EQ(root.kind, ScriptNode::Kind::kUnion);
  ASSERT_EQ(root.children.size(), std::size_t(2));
  ASSERT_EQ(root.children[1].kind, ScriptNode::Kind::kTranslate);
  EXPECT_EQ(root.children[1].offset, (ScriptVector{5, 0, 0}));
  ASSERT_EQ(root.children[1].children.size(), std::size_t(1));
  EXPECT_EQ(root.children[1].children[0].offset, (ScriptVector{0, 3, 0}));
}

TEST(ScriptModel, ReportsLineNumbersForSyntaxAndNameErrors) {
  EXPECT_EQ(failure_of("cube([1,2,3);\n").line, 1);
  EXPECT_NE(failure_of("cube([1,2,3);\n").message.find("line"),
            std::string::npos);
  const auto unknown_module = failure_of("\n\nmissing();\n");
  EXPECT_EQ(unknown_module.line, 3);
  EXPECT_NE(unknown_module.message.find("missing"), std::string::npos);
  const auto unknown_variable = failure_of("cube([a, 1, 1]);");
  EXPECT_EQ(unknown_variable.line, 1);
  EXPECT_NE(unknown_variable.message.find("variable"), std::string::npos);
}

TEST(ScriptModel, RejectsInvalidGeometryAndUnsupportedCode) {
  EXPECT_EQ(failure_of("cube([1/0, 1, 1]);").line, 1);
  EXPECT_EQ(failure_of("cube([0, 1, 1]);").line, 1);
  EXPECT_EQ(failure_of("cylinder(h=10);").line, 1);
  EXPECT_EQ(failure_of("cylinder(h=10, d=-1);").line, 1);
  EXPECT_EQ(failure_of("cube([1, 2, 3, 4]);").line, 1);
  EXPECT_EQ(failure_of("difference() { }").line, 1);
  EXPECT_EQ(failure_of("translate([1,2,3]) ;").line, 1);
  EXPECT_EQ(failure_of("for (i = [0:3]) cube([1,1,1]);").line, 1);
  EXPECT_EQ(failure_of("import(\"part.stl\");").line, 1);
  EXPECT_EQ(failure_of("module r() { r(); }\nr();").line, 1);
}

TEST(ScriptModel, EnforcesLimits) {
  std::string many;
  for (int index = 0; index < 101; ++index)
    many += "module m" + std::to_string(index) + "() { cube([1,1,1]); }\n";
  EXPECT_GT(failure_of(many).line, 0);
  const std::string too_long(kScriptMaxBytes + 1, ' ');
  EXPECT_TRUE(std::holds_alternative<ScriptFailure>(parse_script(too_long)));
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

TEST(ScriptModel, ParsesForLoopsCylinderCenterAndDollarArguments) {
  const auto parsed = parse_script(kEnclosureScript);
  ASSERT_TRUE(std::holds_alternative<ScriptProgram>(parsed));
  if (const auto* failure = std::get_if<ScriptFailure>(&parsed))
    FAIL() << failure->line << ": " << failure->message;
  EXPECT_EQ(std::get<ScriptProgram>(parsed).roots.size(), std::size_t(3));

  const auto loop = parse_script(R"(
for (x = [1, 3]) {
    translate([x, 0, 0]) cylinder(h = 2, d = 4, center = true, $fn = 8);
}
)");
  ASSERT_TRUE(std::holds_alternative<ScriptProgram>(loop));
  const auto& roots = std::get<ScriptProgram>(loop).roots;
  ASSERT_EQ(roots.size(), std::size_t(2));
  EXPECT_EQ(roots[0].kind, ScriptNode::Kind::kTranslate);
  EXPECT_EQ(roots[0].offset, (ScriptVector{1, 0, 0}));
  EXPECT_EQ(roots[1].offset, (ScriptVector{3, 0, 0}));
}

TEST(ScriptModel, RejectsUnknownCylinderArgumentsAndRanges) {
  EXPECT_EQ(failure_of("cylinder(h=1, d=2, foo=3);").line, 1);
  const auto range = failure_of("for (x = [0:2]) cube([1,1,1]);");
  EXPECT_NE(range.message.find("line"), std::string::npos);
}

}  // namespace
}  // namespace sketchcad
