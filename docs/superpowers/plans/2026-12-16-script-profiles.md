# Script 2D Profiles and linear_extrude Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Добавить в скрипт 2D-примитивы `polygon`/`square`/`circle`, 2D-булевы операции, плоскостные преобразования и `linear_extrude`, чтобы сложные профили с отверстиями можно было строить в скрипте и через AI.

**Architecture:** Parser `src/script_model.cpp` (без Qt/OCCT) получает новые виды AST-узлов и двумерные точки. Builder `src/modeling/script_build.cpp` отличает 2D-поддерево от 3D: `linear_extrude` обходит 2D-поддерево рекурсивно и поднимает `union`/`difference`/`translate`/`rotate` в 3D (экструзия детей + Fuse/Cut/Transform), поэтому отдельный 2D-булев движок не нужен. 2D вне `linear_extrude` отклоняется.

**Tech Stack:** C++20, OCCT (BRepBuilderAPI_MakePolygon/MakeFace/MakeEdge/MakeWire, BRepPrimAPI_MakePrism, BRepAlgoAPI_Fuse/Cut), GoogleTest, существующие Qt/QML-обёртки без новых зависимостей.

## Global Constraints

- `include/sketchcad/script_model.h` и `src/script_model.cpp` должны остаться без Qt и OCCT.
- Единицы — миллиметры; все размеры конечные и положительные; ошибки не публикуют частичную модель.
- Существующие `cube`, `cylinder`, `for`, `module`, `color`, `$fn`, арифметика и векторные аргументы не ломаются.
- Вектор в скрипте может иметь 2 или 3 компонента; у двумерного Z = 0.
- `rotate_extrude`, `twist`, `scale`, `hull`, `minkowski`, `import`, 2D-текст и самостоятельные 2D-тела не входят в этот инкремент.
- Все изменения — в ветке `feat/user-feedback-six-improvements`, отдельный issue #195, `Closes #195` в PR #192.
- Документация: `docs/modules/ROOT/pages/script-profiles.adoc` (уже создана), обновить `script-model.adoc` и `ai-script-tool.adoc`; промпт AI — `src/openai_provider.cpp`.

---

### Task 1: Parser Value: двумерные векторы и списки точек

**Files:**
- Modify: `include/sketchcad/script_model.h:12-55`
- Modify: `src/script_model.cpp:200-700`
- Test: `tests/script_model_test.cpp`

**Interfaces:**
- Consumes: существующие `ScriptVector`, `parse_vector`, `parse_value`, `Value`.
- Produces: `ScriptNode::points` типа `std::vector<ScriptVector>`; `Value` включает `std::vector<ScriptVector>`; `parse_vector` принимает 2/3 компонента; вложенный список `[[x,y],...]` разбирается в список точек.

- [ ] **Step 1: Write failing parser tests**

Добавить в `tests/script_model_test.cpp`:

```cpp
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
  EXPECT_EQ(roots[1].kind, ScriptNode::Kind::kSquare2D);
  EXPECT_EQ(roots[1].size, (ScriptVector{10, 20, 0}));
}

TEST(ScriptModel, RejectsBadPolygonPoints) {
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("polygon([[0,0],[1,0]]);")));
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("polygon([[0,0,1],[1,0,0],[0,1,0]]);")));
  EXPECT_FALSE(std::holds_alternative<ScriptProgram>(
      parse_script("polygon([0,0, 1,0, 0,1]);")));
}
```

- [ ] **Step 2: Run tests and verify RED**

Run: `cmake --build build/m01-release --target script_model_test -j 4 && ./build/m01-release/src/modeling/script_model_test --gtest_filter=ScriptModel.*Polygon*`
Expected: compile error or failure because `points`, `kPolygon`, `kSquare2D`, and two-component vectors are not implemented.

- [ ] **Step 3: Implement parser value changes**

В `include/sketchcad/script_model.h`:

```cpp
enum class Kind {
  kBox,
  kCylinder,
  kPolygon,
  kSquare2D,
  kCircle2D,
  kLinearExtrude,
  kTranslate,
  kRotate,
  kDifference,
  kUnion
};
std::vector<ScriptVector> points;  // kPolygon, XY only
```

В `src/script_model.cpp` заменить `Value`:

```cpp
using Value =
    std::variant<double, ScriptVector, std::string, std::vector<ScriptVector>>;
```

`parse_vector` должен принять 2 или 3 компонента; при двух компонентах `z = 0`:

```cpp
bool parse_vector(Environment& environment, ScriptVector& out) {
  ++position_;
  std::array<double, 3> components{};
  int count = 0;
  while (true) {
    if (count >= 3) return fail("vector needs two or three components");
    if (!parse_expression(environment, components[static_cast<std::size_t>(count)]))
      return false;
    ++count;
    if (!at(TokenKind::kComma)) break;
    ++position_;
  }
  if (count < 2) return fail("vector needs two or three components");
  if (!at(TokenKind::kRBracket)) return fail("vector needs two or three components");
  ++position_;
  out = ScriptVector{components[0], components[1], components[2]};
  return true;
}
```

В `parse_value` распознать вложенный список:

```cpp
if (at(TokenKind::kLBracket) && peek(1).kind == TokenKind::kLBracket) {
  std::vector<ScriptVector> points;
  ++position_;
  if (at(TokenKind::kRBracket)) return fail("point list needs points");
  while (true) {
    if (!at(TokenKind::kLBracket)) return fail("point must be [x, y]");
    ScriptVector point;
    if (!parse_vector(environment, point)) return false;
    if (point.z != 0) return fail("polygon points must be 2D");
    points.push_back(point);
    if (!at(TokenKind::kComma)) break;
    ++position_;
  }
  if (!at(TokenKind::kRBracket)) return fail("point list needs ']'");
  ++position_;
  out = std::move(points);
  return true;
}
```

Добавить helper:

```cpp
static bool as_points(const Value& value, std::vector<ScriptVector>& out) {
  if (const auto* points = std::get_if<std::vector<ScriptVector>>(&value)) {
    out = *points;
    return true;
  }
  return false;
}
```

- [ ] **Step 4: Run tests to verify the parser value tests pass**

Run: `cmake --build build/m01-release --target script_model_test -j 4 && ./build/m01-release/src/modeling/script_model_test --gtest_filter=ScriptModel.*Polygon*`
Expected: PASS; existing vector arity tests too.

- [ ] **Step 5: Commit**

```bash
git add include/sketchcad/script_model.h src/script_model.cpp tests/script_model_test.cpp
git commit -m "feat: parse 2D points and vectors in scripts (#195)"
```

---

### Task 2: Parser nodes for 2D primitives and linear_extrude

**Files:**
- Modify: `src/script_model.cpp` (`dispatch`, helpers)
- Test: `tests/script_model_test.cpp`

**Interfaces:**
- Produces:
  - `kPolygon`: `points`, no children
  - `kSquare2D`: `size`, `centered`
  - `kCircle2D`: `radius`
  - `kLinearExtrude`: `height`, `centered`, `children`

- [ ] **Step 1: Add failing parser tests**

```cpp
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
```

Also add errors: `linear_extrude()` without height, unsupported `twist`, no child, `circle(r=1,d=1)`.

- [ ] **Step 2: Run RED**

Run: `cmake --build build/m01-release --target script_model_test -j 4 && ./build/m01-release/src/modeling/script_model_test --gtest_filter=ScriptModel.*2D*`
Expected: FAIL because the new primitives are unknown.

- [ ] **Step 3: Implement dispatch branches**

In `dispatch`, before modules fallback, add `polygon`, `square`, `circle`, `linear_extrude`:

```cpp
if (name == "polygon") {
  if (!child.empty()) return fail_at(line, "polygon takes no child");
  if (arguments.size() != 1) return fail_at(line, "polygon needs points");
  std::vector<ScriptVector> points;
  if (!as_points(arguments.front().value, points))
    return fail_at(line, "polygon needs [[x, y], ...]");
  if (points.size() < 3)
    return fail_at(line, "polygon needs at least three points");
  ScriptNode node;
  node.kind = ScriptNode::Kind::kPolygon;
  node.points = std::move(points);
  return append(out, std::move(node));
}
if (name == "square") {
  if (!child.empty()) return fail_at(line, "square takes no child");
  // size: positional or named "size"; scalar or [x,y]
  // center: optional numeric boolean; default false; each side positive.
  // Reject unknown arguments except $...; z of size must be 0.
}
if (name == "circle") {
  if (!child.empty()) return fail_at(line, "circle takes no child");
  // exactly one of r/d (or positional radius), positive finite; $... ignored.
}
if (name == "linear_extrude") {
  if (child.empty()) return fail_at(line, "linear_extrude needs a child");
  // height required (named or positional), positive finite;
  // center optional; ignore $... and convexity; reject twist/scale/slices.
  ScriptNode node;
  node.kind = ScriptNode::Kind::kLinearExtrude;
  node.height = height;
  node.centered = centered;
  node.children = std::move(child);
  return append(out, std::move(node));
}
```

Do not add `rotate_extrude`; unknown remains error.

- [ ] **Step 4: Run tests and fix errors**

Run: `cmake --build build/m01-release --target script_model_test -j 4 && ./build/m01-release/src/modeling/script_model_test --gtest_filter=ScriptModel.*`
Expected: all PASS.

- [ ] **Step 5: Commit**

```bash
git add src/script_model.cpp tests/script_model_test.cpp
git commit -m "feat: parse polygon, square, circle and linear_extrude (#195)"
```

---

### Task 3: Builder: 2D faces and linear extrusion

**Files:**
- Modify: `src/modeling/script_build.cpp`
- Test: `tests/script_build_test.cpp`

**Interfaces:**
- Consumes: `ScriptNode::Kind::kPolygon`, `kSquare2D`, `kCircle2D`, `kLinearExtrude`, parser helpers.
- Produces: `evaluate(node, depth)` cases for `kLinearExtrude`; `extrude_2d`/`extrude_children` helpers; 2D shapes outside extrusion fail with "2D shape must be inside linear_extrude".

- [ ] **Step 1: Add failing volume tests**

```cpp
TEST(ScriptBuild, ExtrudesSquarePolygonAndCircleProfiles) {
  const auto square = build("linear_extrude(height=5) square([10,10]);");
  EXPECT_NEAR(square.volume, 500.0, 1e-6);
  const auto circle = build("linear_extrude(height=5) circle(d=10);");
  EXPECT_NEAR(circle.volume, std::numbers::pi_v<double> * 25.0 * 5.0, 1e-2);
  const auto polygon = build(R"(
linear_extrude(height=5) polygon([[0,0],[10,0],[10,10],[0,10]]);
)");
  EXPECT_NEAR(polygon.volume, 500.0, 1e-6);
}

TEST(ScriptBuild, ExtrudesProfileWithHoleAndCenter) {
  const auto with_hole = build(R"(
linear_extrude(height=5) difference() {
  square([20,20]);
  circle(d=10);
}
)");
  ASSERT_EQ(with_hole.solids.size(), std::size_t(1));
  EXPECT_NEAR(with_hole.volume,
              (20.0 * 20.0 - std::numbers::pi_v<double> * 25.0) * 5.0, 1e-1);
  const auto centered = build("linear_extrude(height=5, center=true) square([10,10]);");
  EXPECT_NEAR(centered.bounds[2], -2.5, 1e-6);
  EXPECT_NEAR(centered.bounds[5], 2.5, 1e-6);
}
```

- [ ] **Step 2: Run RED**

`script_build_test` should fail with "unknown script node" or "2D shape must be..." after parser work.

- [ ] **Step 3: Add builder helpers**

Includes needed: `BRepBuilderAPI_MakeFace.hxx`, `BRepBuilderAPI_MakePolygon.hxx`, `BRepBuilderAPI_MakeEdge.hxx`, `BRepBuilderAPI_MakeWire.hxx`, `BRepPrimAPI_MakePrism.hxx`, `gp_Circ.hxx`.

Helpers:

```cpp
std::optional<TopoDS_Face> polygon_face(const std::vector<ScriptVector>& points) {
  if (points.size() < 3) return std::nullopt;
  BRepBuilderAPI_MakePolygon polygon;
  for (const auto& p : points) polygon.Add(gp_Pnt(p.x, p.y, 0));
  polygon.Close();
  if (!polygon.IsDone()) return std::nullopt;
  BRepBuilderAPI_MakeFace face(polygon.Wire(), true);
  if (!face.IsDone()) return std::nullopt;
  return face.Face();
}

std::optional<TopoDS_Face> circle_face(double radius) {
  BRepBuilderAPI_MakeEdge edge(gp_Circ(gp_Ax2(gp_Pnt(0,0,0), gp::DZ()), radius));
  if (!edge.IsDone()) return std::nullopt;
  BRepBuilderAPI_MakeWire wire(edge.Edge());
  if (!wire.IsDone()) return std::nullopt;
  BRepBuilderAPI_MakeFace face(wire.Wire(), true);
  if (!face.IsDone()) return std::nullopt;
  return face.Face();
}

std::optional<TopoDS_Shape> prism(const TopoDS_Shape& face, double height,
                                  bool centered) {
  BRepPrimAPI_MakePrism make(face, gp_Vec(0, 0, height));
  if (!make.IsDone() || make.Shape().IsNull()) return std::nullopt;
  TopoDS_Shape shape = make.Shape();
  if (centered) {
    gp_Trsf move;
    move.SetTranslation(gp_Vec(0, 0, -height / 2));
    BRepBuilderAPI_Transform shifted(shape, move, true);
    if (!shifted.IsDone() || shifted.Shape().IsNull()) return std::nullopt;
    shape = shifted.Shape();
  }
  return shape;
}
```

`extrude_2d` should:
- primitive kinds → face + prism;
- `kUnion` → extrude all children + fuse;
- `kDifference` → extrude first + cut fused tools;
- `kTranslate`/`kRotate` → validate XY/Z rotation only, extrude children + fuse + transform;
- other kinds (including 3D) → failure "linear_extrude needs a 2D shape".

`kSquare2D` builds 4 points; if `centered`, subtract half extents. `kCircle2D` uses radius. `kPolygon` uses points.

- [ ] **Step 4: Wire general evaluate**

In `evaluate`:
- `kLinearExtrude`: validate height positive and call `extrude_2d` on `node.children` with `height`, `centered`.
- `kPolygon`/`kSquare2D`/`kCircle2D`: return failure "2D shape must be inside linear_extrude" (they are handled only by extrude_2d).
- Existing cases unchanged.

- [ ] **Step 5: Run tests**

Run `ctest --test-dir build/m01-release -R "script_(model|build|controller)" --output-on-failure` or targeted gtest binaries.
Expected: new tests pass, existing script tests pass.

- [ ] **Step 6: Commit**

```bash
git add src/modeling/script_build.cpp tests/script_build_test.cpp
git commit -m "feat: extrude 2D script profiles (#195)"
```

---

### Task 4: 2D transforms, boolean and error contracts

**Files:**
- Modify: `src/modeling/script_build.cpp`
- Test: `tests/script_build_test.cpp`

- [ ] **Step 1: Add failing tests**

```cpp
TEST(ScriptBuild, ExtrudesTransformedAndUnionedProfiles) {
  const auto moved = build("linear_extrude(height=5) translate([10,0]) square([10,10]);");
  EXPECT_NEAR(moved.bounds[0], 10.0, 1e-6);
  EXPECT_NEAR(moved.bounds[3], 20.0, 1e-6);
  const auto rotated = build("linear_extrude(height=5) rotate([0,0,90]) square([10,20]);");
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
  EXPECT_TRUE(std::holds_alternative<ScriptFailure>(build_result("square([10,10]);")));
  EXPECT_TRUE(std::holds_alternative<ScriptFailure>(build_result(
      "linear_extrude(height=5) cube([10,10,10]);")));
  EXPECT_TRUE(std::holds_alternative<ScriptFailure>(build_result(
      "linear_extrude(height=5) translate([0,0,1]) square([10,10]);")));
  EXPECT_TRUE(std::holds_alternative<ScriptFailure>(build_result(
      "linear_extrude(height=5) rotate([0,90,0]) square([10,10]);")));
  EXPECT_TRUE(std::holds_alternative<ScriptFailure>(build_result(
      "difference() { cube([10,10,10]); square([5,5]); }")));
}
```

Add a test helper `ScriptFailureOrBuild build_result(...)` or use existing `build_script_model` and `std::get_if`.

- [ ] **Step 2: Run RED**

Expected: transform tests fail until `extrude_2d` applies transforms; error tests fail until dimension checks are added.

- [ ] **Step 3: Implement in `extrude_2d`**

For `kTranslate`: require `offset.z == 0`; extrude children, fuse, apply translation XY. For `kRotate`: require `angles.x == 0 && angles.y == 0`; extrude children, fuse, apply Z rotation. Apply only to 2D subtree; `linear_extrude` itself returns 3D.

- [ ] **Step 4: Run all script tests and full CTest**

Run:
```
cmake --build build/m01-release -j 4
ctest --test-dir build/m01-release --output-on-failure
```
Expected: all tests pass.

- [ ] **Step 5: Commit**

```bash
git add src/modeling/script_build.cpp tests/script_build_test.cpp
git commit -m "feat: support 2D booleans and transforms in extrusion (#195)"
```

---

### Task 5: Docs, AI prompt and AI/tool contract

**Files:**
- Modify: `docs/modules/ROOT/pages/script-model.adoc`
- Modify: `docs/modules/ROOT/pages/ai-script-tool.adoc`
- Modify: `src/openai_provider.cpp:370-400`
- Possibly modify: `tests/ai_controller_test.cpp` or prompt tests if any refer to unsupported 2D.
- Update `docs/modules/ROOT/pages/handoff.adoc` with the new state.

- [ ] **Step 1: Update docs and prompt**

In `script-model.adoc`:
- add new primitives and 2D transforms/boolean/linear_extrude;
- remove 2D/linear_extrude from "не входит";
- mention vectors accept 2/3 components and 2D must be inside linear_extrude.

In `ai-script-tool.adoc`:
- remove `linear_extrude` and 2D primitives from "not included"; mention them as supported, including 2D booleans and final 3D placement.

In `src/openai_provider.cpp`:
- update the "Primitives", "Transforms", "Booleans" lines;
- remove `linear_extrude` from "NOT available";
- add that 2D shapes must be wrapped in `linear_extrude` and 2D operations are allowed there.

- [ ] **Step 2: Run docs/AI tests and inspect prompt**

Run relevant tests (`ai_controller_test`, `ai_provider_test` if present) and maybe compile. Ensure prompt still fits its intended model limit; the added lines are short.

- [ ] **Step 3: Commit**

```bash
git add docs/modules/ROOT/pages/script-model.adoc docs/modules/ROOT/pages/ai-script-tool.adoc docs/modules/ROOT/pages/handoff.adoc src/openai_provider.cpp
git commit -m "docs: document 2D script profiles and extrusion (#195)"
```

---

### Task 6: Final verification, PR and issue evidence

- [ ] **Step 1: Build and run all required suites**

```bash
cmake --build build/m01-release -j 4
ctest --test-dir build/m01-release --output-on-failure
cmake --build build/m01-werror -j 4
cmake --build build/m01-core-only -j 4
ctest --test-dir build/m01-core-only --output-on-failure
cmake --build build/fedora -j 4
ctest --test-dir build/fedora --output-on-failure
npm run docs
```
Expected: all green; record counts and any failure.

- [ ] **Step 2: Update issue #195 with evidence and limitations**

Comment with: parser/build tests added, key volumes, error cases, test counts, `git diff --check`, docs/AI prompt. Add `git diff --check` and links to spec.

- [ ] **Step 3: Commit/push and update PR #192**

```bash
git push
gh pr view 192 --json body -q .body > /tmp/pr192-body.md
# append: Closes #195 and a bullet for 2D profiles
gh pr edit 192 --body-file ...
```
Add `Closes #195` to the PR description.

- [ ] **Step 4: Wait for CI and record results**

```bash
gh pr checks 192 --watch
```
Expected: desktop and docs pass. Record in issue/handoff.

---

## Self-Review

- Spec coverage: every spec behavior maps to Tasks 1–5; acceptance/verification to Task 6.
- Type consistency: `ScriptNode::Kind::kPolygon/kSquare2D/kCircle2D/kLinearExtrude`, `ScriptNode::points`, `ScriptNode::height`, `ScriptNode::centered`, `ScriptNode::size`, `ScriptNode::children`; builder helpers use the same names.
- No unplanned dependency; no 2D planar boolean engine. `rotate_extrude` intentionally deferred.
