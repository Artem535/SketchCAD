#include "sketchcad/script_model.h"

#include <gtest/gtest.h>

#include <string>
#include <variant>

namespace sketchcad {
namespace {

constexpr const char* kModuleScript = R"scad(
module cut_block() {
    difference() {
        cube([20, 10, 10]);
        translate([5, 0, 5]) cube([10, 10, 5]);
    }
}
cut_block();
translate([0, 20, 0]) cut_block();
translate([0, 40, 0]) cube([20, 10, 4]);
)scad";

ScriptFailure failure_of(std::string_view code) {
  const auto parsed = parse_script(code);
  EXPECT_TRUE(std::holds_alternative<ScriptFailure>(parsed)) << code;
  if (const auto* failure = std::get_if<ScriptFailure>(&parsed)) return *failure;
  return {};
}

TEST(ScriptModel, ParsesModulesDifferenceAndTranslate) {
  const auto parsed = parse_script(kModuleScript);
  ASSERT_TRUE(std::holds_alternative<ScriptProgram>(parsed));
  if (const auto* failure = std::get_if<ScriptFailure>(&parsed))
    FAIL() << failure->line << ": " << failure->message;
  const auto& program = std::get<ScriptProgram>(parsed);
  ASSERT_EQ(program.roots.size(), std::size_t(3));

  const auto& first = program.roots[0];
  ASSERT_EQ(first.kind, ScriptNode::Kind::kDifference);
  ASSERT_EQ(first.children.size(), std::size_t(2));
  EXPECT_EQ(first.children[0].kind, ScriptNode::Kind::kBox);
  EXPECT_EQ(first.children[0].size, (ScriptVector{20, 10, 10}));
  EXPECT_EQ(first.children[1].kind, ScriptNode::Kind::kTranslate);
  EXPECT_EQ(first.children[1].offset, (ScriptVector{5, 0, 5}));
  ASSERT_EQ(first.children[1].children.size(), std::size_t(1));
  EXPECT_EQ(first.children[1].children[0].size, (ScriptVector{10, 10, 5}));

  const auto& second = program.roots[1];
  ASSERT_EQ(second.kind, ScriptNode::Kind::kTranslate);
  EXPECT_EQ(second.offset, (ScriptVector{0, 20, 0}));
  ASSERT_EQ(second.children.size(), std::size_t(1));
  ASSERT_EQ(second.children[0].kind, ScriptNode::Kind::kDifference);

  const auto& third = program.roots[2];
  ASSERT_EQ(third.kind, ScriptNode::Kind::kTranslate);
  EXPECT_EQ(third.offset, (ScriptVector{0, 40, 0}));
  ASSERT_EQ(third.children.size(), std::size_t(1));
  ASSERT_EQ(third.children[0].kind, ScriptNode::Kind::kBox);
  EXPECT_EQ(third.children[0].size, (ScriptVector{20, 10, 4}));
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

TEST(ScriptModel, ExposesOnlyTopLevelScalarParameters) {
  const auto parsed = parse_script(R"(
// dimensions
width = 80;
half = width / 2;
name = "plate";
size = [1, 2, 3];
module inner() {
    hidden = 9;
    cube([hidden, 1, 1]);
}
{ block_local = 4; }
inner();
cube([width, half, 1]);
)");
  ASSERT_TRUE(std::holds_alternative<ScriptProgram>(parsed));
  const auto& parameters = std::get<ScriptProgram>(parsed).parameters;
  ASSERT_EQ(parameters.size(), std::size_t(2));
  EXPECT_EQ(parameters[0].name, "width");
  EXPECT_DOUBLE_EQ(parameters[0].value, 80.0);
  EXPECT_EQ(parameters[0].expression, "80");
  EXPECT_EQ(parameters[1].name, "half");
  EXPECT_DOUBLE_EQ(parameters[1].value, 40.0);
  EXPECT_EQ(parameters[1].expression, "width / 2");
  const std::string source = R"(
// dimensions
width = 80;
half = width / 2;
name = "plate";
size = [1, 2, 3];
module inner() {
    hidden = 9;
    cube([hidden, 1, 1]);
}
{ block_local = 4; }
inner();
cube([width, half, 1]);
)";
  EXPECT_EQ(source.substr(parameters[0].begin,
                          parameters[0].end - parameters[0].begin),
            "80");
  EXPECT_EQ(source.substr(parameters[1].begin,
                          parameters[1].end - parameters[1].begin),
            "width / 2");
}

TEST(ScriptModel, RewritesOneParameterExpressionAndValidatesTheResult) {
  const std::string source = R"(// keep this comment
width = 80; // and this one
height = 20;
cube([width, height, 10]);
)";
  const auto rewritten = rewrite_script_parameter(source, "width", "10 + 5");
  ASSERT_TRUE(rewritten);
  EXPECT_NE(rewritten->find("// keep this comment"), std::string::npos);
  EXPECT_NE(rewritten->find("width = 10 + 5; // and this one"),
            std::string::npos);
  const auto parsed = parse_script(*rewritten);
  ASSERT_TRUE(std::holds_alternative<ScriptProgram>(parsed));
  const auto& roots = std::get<ScriptProgram>(parsed).roots;
  ASSERT_EQ(roots.size(), std::size_t(1));
  EXPECT_EQ(roots[0].size, (ScriptVector{15, 20, 10}));
  EXPECT_FALSE(rewrite_script_parameter(source, "width", "1/0"));
  EXPECT_FALSE(rewrite_script_parameter(source, "width", "80; cube([1,1,1]);"));
  EXPECT_FALSE(rewrite_script_parameter(source, "missing", "1"));
  EXPECT_FALSE(rewrite_script_parameter(source, "width", ""));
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


TEST(ScriptModel, ParsesForLoopsCylinderCenterAndDollarArguments) {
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


TEST(ScriptModel, ParsesPolygonPointListAndTwoComponentVectors) {
  const auto parsed = parse_script(R"(
polygon([[0, 0], [10, 0], [10, 10], [0, 10]]);
translate([5, 7]) square([10, 20]);
)");
  ASSERT_TRUE(std::holds_alternative<ScriptProgram>(parsed));
  const auto& roots = std::get<ScriptProgram>(parsed).roots;
  ASSERT_EQ(roots.size(), std::size_t(2));
  EXPECT_EQ(roots[0].kind, ScriptNode::Kind::kPolygon);
  ASSERT_EQ(roots[0].points.size(), std::size_t(4));
  EXPECT_EQ(roots[0].points[1], (ScriptVector{10, 0, 0}));
  EXPECT_EQ(roots[1].kind, ScriptNode::Kind::kTranslate);
  EXPECT_EQ(roots[1].offset, (ScriptVector{5, 7, 0}));
  ASSERT_EQ(roots[1].children.size(), std::size_t(1));
  EXPECT_EQ(roots[1].children[0].kind, ScriptNode::Kind::kSquare2D);
  EXPECT_EQ(roots[1].children[0].size, (ScriptVector{10, 20, 0}));
}

TEST(ScriptModel, RejectsBadPolygonPoints) {
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("polygon([[0,0],[1,0]]);")));
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("polygon([[0,0,1],[1,0,0],[0,1,0]]);")));
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("polygon([0,0, 1,0, 0,1]);")));
}

TEST(ScriptModel, Parses2DShapesAndExtrusion) {
  const auto parsed = parse_script(R"(
linear_extrude(height = 5, center = true)
  difference() {
    square([20, 20], center = false);
    circle(d = 10);
  }
)");
  ASSERT_TRUE(std::holds_alternative<ScriptProgram>(parsed));
  const auto& root = std::get<ScriptProgram>(parsed).roots.front();
  EXPECT_EQ(root.kind, ScriptNode::Kind::kLinearExtrude);
  EXPECT_DOUBLE_EQ(root.height, 5.0);
  EXPECT_TRUE(root.centered);
  ASSERT_EQ(root.children.size(), std::size_t(1));
  const auto& diff = root.children.front();
  EXPECT_EQ(diff.kind, ScriptNode::Kind::kDifference);
  EXPECT_EQ(diff.children[0].kind, ScriptNode::Kind::kSquare2D);
  EXPECT_EQ(diff.children[1].kind, ScriptNode::Kind::kCircle2D);
  EXPECT_DOUBLE_EQ(diff.children[1].radius, 5.0);
}

TEST(ScriptModel, RejectsInvalid2DArguments) {
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("linear_extrude() square([10,10]);")));
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("linear_extrude(height=5, twist=10) square([10,10]);")));
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("linear_extrude(height=5);")));
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("circle(r=1, d=1);")));
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("square([0,10]);")));
}

TEST(ScriptModel, ParsesRotateExtrudeAndDefaultAngle) {
  const auto parsed = parse_script(R"(
rotate_extrude(angle = 180) translate([10, 0]) square([10, 20]);
rotate_extrude() square([10, 20]);
)");
  ASSERT_TRUE(std::holds_alternative<ScriptProgram>(parsed));
  const auto& roots = std::get<ScriptProgram>(parsed).roots;
  ASSERT_EQ(roots.size(), std::size_t(2));
  EXPECT_EQ(roots[0].kind, ScriptNode::Kind::kRotateExtrude);
  EXPECT_DOUBLE_EQ(roots[0].angle, 180.0);
  ASSERT_EQ(roots[0].children.size(), std::size_t(1));
  EXPECT_EQ(roots[0].children[0].kind, ScriptNode::Kind::kTranslate);
  EXPECT_EQ(roots[1].kind, ScriptNode::Kind::kRotateExtrude);
  EXPECT_DOUBLE_EQ(roots[1].angle, 360.0);
}

TEST(ScriptModel, RejectsInvalidRotateExtrudeArguments) {
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("rotate_extrude(angle=0) square([10,10]);")));
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("rotate_extrude(angle=-45) square([10,10]);")));
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("rotate_extrude(angle=400) square([10,10]);")));
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("rotate_extrude(start=10) square([10,10]);")));
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("rotate_extrude(angle=90);")));
}

TEST(ScriptModel, ParsesChamferAndFillet) {
  const auto parsed = parse_script(R"(
chamfer(2) cube([20, 20, 20]);
fillet(radius = 3) translate([0, 0, 0]) cube([10, 10, 10]);
chamfer(2, $fn = 16) cube([20, 20, 20]);
)");
  ASSERT_TRUE(std::holds_alternative<ScriptProgram>(parsed));
  const auto& roots = std::get<ScriptProgram>(parsed).roots;
  ASSERT_EQ(roots.size(), std::size_t(3));
  EXPECT_EQ(roots[0].kind, ScriptNode::Kind::kChamfer);
  EXPECT_DOUBLE_EQ(roots[0].distance, 2.0);
  ASSERT_EQ(roots[0].children.size(), std::size_t(1));
  EXPECT_EQ(roots[0].children[0].kind, ScriptNode::Kind::kBox);
  EXPECT_EQ(roots[1].kind, ScriptNode::Kind::kFillet);
  EXPECT_DOUBLE_EQ(roots[1].radius, 3.0);
  ASSERT_EQ(roots[1].children.size(), std::size_t(1));
  EXPECT_EQ(roots[1].children[0].kind, ScriptNode::Kind::kTranslate);
  EXPECT_EQ(roots[2].kind, ScriptNode::Kind::kChamfer);
  EXPECT_DOUBLE_EQ(roots[2].distance, 2.0);
}

TEST(ScriptModel, RejectsInvalidEdgeToolArguments) {
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("chamfer() cube([20,20,20]);")));
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("chamfer(2);")));
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("chamfer(0) cube([20,20,20]);")));
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("fillet(-1) cube([20,20,20]);")));
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("chamfer(foo=2) cube([20,20,20]);")));
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("fillet(radius=1, distance=2) cube([20,20,20]);")));
}

TEST(ScriptModel, ParsesMirror) {
  const auto parsed = parse_script(R"(
mirror([1, 0, 0]) translate([20, 0, 0]) cube([10, 10, 10]);
mirror([0, 1]) cube([5, 5, 5]);
)");
  ASSERT_TRUE(std::holds_alternative<ScriptProgram>(parsed));
  const auto& roots = std::get<ScriptProgram>(parsed).roots;
  ASSERT_EQ(roots.size(), std::size_t(2));
  EXPECT_EQ(roots[0].kind, ScriptNode::Kind::kMirror);
  EXPECT_EQ(roots[0].normal, (ScriptVector{1, 0, 0}));
  ASSERT_EQ(roots[0].children.size(), std::size_t(1));
  EXPECT_EQ(roots[0].children[0].kind, ScriptNode::Kind::kTranslate);
  EXPECT_EQ(roots[1].kind, ScriptNode::Kind::kMirror);
  EXPECT_EQ(roots[1].normal, (ScriptVector{0, 1, 0}));
}

TEST(ScriptModel, RejectsInvalidMirrorArguments) {
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("mirror([0,0,0]) cube([10,10,10]);")));
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("mirror(1) cube([10,10,10]);")));
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("mirror([1,0,0]);")));
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("mirror([1,0,0], foo=2) cube([10,10,10]);")));
}


TEST(ScriptModel, ParsesShellAndOpening) {
  const auto parsed = parse_script(R"(
shell(2) cube([20, 20, 20]);
shell(thickness = 2, opening = "bottom") cube([20, 20, 20]);
shell(2, "front") cube([20, 20, 20]);
)");
  ASSERT_TRUE(std::holds_alternative<ScriptProgram>(parsed));
  const auto& roots = std::get<ScriptProgram>(parsed).roots;
  ASSERT_EQ(roots.size(), std::size_t(3));
  for (const auto& root : roots) {
    EXPECT_EQ(root.kind, ScriptNode::Kind::kShell);
    EXPECT_DOUBLE_EQ(root.thickness, 2.0);
    ASSERT_EQ(root.children.size(), std::size_t(1));
    EXPECT_EQ(root.children[0].kind, ScriptNode::Kind::kBox);
  }
  EXPECT_EQ(roots[0].opening, "top");
  EXPECT_EQ(roots[1].opening, "bottom");
  EXPECT_EQ(roots[2].opening, "front");
}

TEST(ScriptModel, RejectsInvalidShellArguments) {
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("shell() cube([20,20,20]);")));
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("shell(2);")));
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("shell(0) cube([20,20,20]);")));
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("shell(-1) cube([20,20,20]);")));
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("shell(2, opening=\"side\") cube([20,20,20]);")));
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("shell(foo=2) cube([20,20,20]);")));
}

}  // namespace
}  // namespace sketchcad
