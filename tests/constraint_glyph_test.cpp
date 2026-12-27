#include "sketchcad/constraint_glyph.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <optional>

#include "sketchcad/sketch.h"
using namespace sketchcad;
namespace {
EntityId must(const std::optional<EntityId>& id) {
  EXPECT_TRUE(id.has_value());
  return id.value_or(0);
}
const ConstraintGlyph* find_glyph(const std::vector<ConstraintGlyph>& glyphs,
                                  EntityId id) {
  for (const auto& glyph : glyphs)
    if (glyph.constraint == id) return &glyph;
  return nullptr;
}
}  // namespace

TEST(ConstraintGlyphTest, EmptySketchHasNoGlyphs) {
  Sketch sketch;
  ViewTransform view;
  EXPECT_TRUE(layout_constraint_glyphs(sketch, view).empty());
}

TEST(ConstraintGlyphTest, DimensionConstraintsDoNotCreateGlyphs) {
  Sketch sketch;
  const auto a = must(sketch.create_point({0, 0}));
  const auto b = must(sketch.create_point({10, 0}));
  const auto line = must(sketch.create_line(a, b));
  must(sketch.add_dimension(ConstraintKind::kLength, line, 0, 10));
  ViewTransform view;
  EXPECT_TRUE(layout_constraint_glyphs(sketch, view).empty());
}

TEST(ConstraintGlyphTest, HorizontalAndVerticalAreOffsetFromTheLine) {
  Sketch sketch;
  const auto a = must(sketch.create_point({0, 0}));
  const auto b = must(sketch.create_point({10, 0}));
  const auto line = must(sketch.create_line(a, b));
  const auto horizontal = must(sketch.add_constraint(ConstraintKind::kHorizontal, line));
  const auto c = must(sketch.create_point({100, 0}));
  const auto d = must(sketch.create_point({100, 10}));
  const auto vertical_line = must(sketch.create_line(c, d));
  const auto vertical = must(sketch.add_constraint(ConstraintKind::kVertical, vertical_line));

  ViewTransform view;
  const auto glyphs = layout_constraint_glyphs(sketch, view);
  ASSERT_EQ(glyphs.size(), 2u);
  const auto* h = find_glyph(glyphs, horizontal);
  ASSERT_NE(h, nullptr);
  EXPECT_NEAR(h->position.x, view.to_screen({5, 0}).x, 1e-9);
  EXPECT_NEAR(h->position.y, view.to_screen({5, 0}).y - 24, 1e-9);
  const auto* v = find_glyph(glyphs, vertical);
  ASSERT_NE(v, nullptr);
  EXPECT_NEAR(v->position.x, view.to_screen({100, 5}).x + 24, 1e-9);
  EXPECT_NEAR(v->position.y, view.to_screen({100, 5}).y, 1e-9);
}

TEST(ConstraintGlyphTest, PointRelationsAnchorAtThePoint) {
  Sketch sketch;
  const auto a = must(sketch.create_point({0, 0}));
  const auto b = must(sketch.create_point({0, 0}));
  const auto coincident = must(sketch.add_constraint(ConstraintKind::kCoincident, a, b));
  const auto c = must(sketch.create_point({10, 0}));
  const auto d = must(sketch.create_point({20, 0}));
  const auto line = must(sketch.create_line(c, d));
  const auto on_line = must(sketch.create_point({15, 0}));
  const auto on_curve = must(sketch.add_constraint(ConstraintKind::kOnCurve, on_line, line));
  const auto fixed = must(sketch.create_point({5, 20}));
  const auto fix = must(sketch.add_constraint(ConstraintKind::kFix, fixed));

  ViewTransform view;
  const auto glyphs = layout_constraint_glyphs(sketch, view);
  ASSERT_EQ(glyphs.size(), 3u);
  const auto* coin = find_glyph(glyphs, coincident);
  ASSERT_NE(coin, nullptr);
  EXPECT_NEAR(coin->position.x, view.to_screen({0, 0}).x, 1e-9);
  EXPECT_NEAR(coin->position.y, view.to_screen({0, 0}).y - 24, 1e-9);
  const auto* on = find_glyph(glyphs, on_curve);
  ASSERT_NE(on, nullptr);
  EXPECT_NEAR(on->position.x, view.to_screen({15, 0}).x, 1e-9);
  EXPECT_NEAR(on->position.y, view.to_screen({15, 0}).y - 24, 1e-9);
  const auto* f = find_glyph(glyphs, fix);
  ASSERT_NE(f, nullptr);
  EXPECT_NEAR(f->position.x, view.to_screen({5, 20}).x + 24, 1e-9);
  EXPECT_NEAR(f->position.y, view.to_screen({5, 20}).y - 24, 1e-9);
}

TEST(ConstraintGlyphTest, CurveRelationsUseTheFirstEntityAnchor) {
  Sketch sketch;
  // Parallel on the first line at y = 0.
  const auto a = must(sketch.create_point({0, 0}));
  const auto b = must(sketch.create_point({10, 0}));
  const auto parallel_first = must(sketch.create_line(a, b));
  const auto c = must(sketch.create_point({0, -10}));
  const auto d = must(sketch.create_point({10, -10}));
  const auto parallel_second = must(sketch.create_line(c, d));
  const auto parallel = must(
      sketch.add_constraint(ConstraintKind::kParallel, parallel_first, parallel_second));
  // Perpendicular on another first line far away.
  const auto e = must(sketch.create_point({0, 100}));
  const auto f = must(sketch.create_point({10, 100}));
  const auto perpendicular_first = must(sketch.create_line(e, f));
  const auto g = must(sketch.create_point({20, 100}));
  const auto h = must(sketch.create_point({20, 110}));
  const auto perpendicular_second = must(sketch.create_line(g, h));
  const auto perpendicular = must(sketch.add_constraint(
      ConstraintKind::kPerpendicular, perpendicular_first, perpendicular_second));
  // Tangent on a line at y = -100 and a circle.
  const auto i = must(sketch.create_point({0, -100}));
  const auto j = must(sketch.create_point({10, -100}));
  const auto tangent_line = must(sketch.create_line(i, j));
  const auto tangent_center = must(sketch.create_point({30, -100}));
  const auto tangent_circle = must(sketch.create_circle(tangent_center, 5));
  const auto tangent = must(
      sketch.add_constraint(ConstraintKind::kTangent, tangent_line, tangent_circle));
  // Equal circles: anchor on the first circle at +45 degrees.
  const auto circle_center = must(sketch.create_point({300, 0}));
  const auto circle = must(sketch.create_circle(circle_center, 5));
  const auto other_center = must(sketch.create_point({320, 0}));
  const auto other_circle = must(sketch.create_circle(other_center, 5));
  const auto equal = must(sketch.add_constraint(ConstraintKind::kEqual, circle, other_circle));
  // Equal arc: anchor at the middle of the arc sweep.
  const auto arc_center = must(sketch.create_point({500, 0}));
  const auto arc = must(sketch.create_arc(arc_center, 10, 0, 3.14159265358979323846 / 2));
  const auto arc_circle_center = must(sketch.create_point({520, 0}));
  const auto arc_circle = must(sketch.create_circle(arc_circle_center, 10));
  const auto arc_equal = must(sketch.add_constraint(ConstraintKind::kEqual, arc, arc_circle));

  ViewTransform view;
  const auto glyphs = layout_constraint_glyphs(sketch, view);
  const auto check = [&](EntityId id, Position anchor) {
    const auto* glyph = find_glyph(glyphs, id);
    ASSERT_NE(glyph, nullptr);
    const auto screen = view.to_screen(anchor);
    EXPECT_NEAR(glyph->position.x, screen.x, 1e-6);
    EXPECT_NEAR(glyph->position.y, screen.y - 24, 1e-6);
  };
  check(parallel, {5, 0});
  check(perpendicular, {5, 100});
  check(tangent, {5, -100});
  check(equal, {300 + 5 * std::cos(3.14159265358979323846 / 4),
                5 * std::sin(3.14159265358979323846 / 4)});
  check(arc_equal, {500 + 10 * std::cos(3.14159265358979323846 / 4),
                    10 * std::sin(3.14159265358979323846 / 4)});
}

TEST(ConstraintGlyphTest, CoincidentGlyphsAreSeparated) {
  Sketch sketch;
  const auto a = must(sketch.create_point({0, 0}));
  const auto b = must(sketch.create_point({0, 0}));
  must(sketch.add_constraint(ConstraintKind::kFix, a));
  must(sketch.add_constraint(ConstraintKind::kFix, b));
  ViewTransform view;
  const auto glyphs = layout_constraint_glyphs(sketch, view);
  ASSERT_EQ(glyphs.size(), 2u);
  const double d = std::hypot(glyphs[0].position.x - glyphs[1].position.x,
                              glyphs[0].position.y - glyphs[1].position.y);
  EXPECT_GE(d, 28 - 1e-9);
  EXPECT_FALSE(glyphs[0].position.x == glyphs[1].position.x &&
               glyphs[0].position.y == glyphs[1].position.y);
}

TEST(ConstraintGlyphTest, PositionsFollowTheViewTransform) {
  Sketch sketch;
  const auto a = must(sketch.create_point({0, 0}));
  const auto b = must(sketch.create_point({10, 0}));
  const auto line = must(sketch.create_line(a, b));
  const auto horizontal = must(sketch.add_constraint(ConstraintKind::kHorizontal, line));
  ViewTransform view;
  const auto before = layout_constraint_glyphs(sketch, view).front();
  view.pan(37, -21);
  view.zoom_at({120, 80}, 1.5);
  const auto after = layout_constraint_glyphs(sketch, view).front();
  EXPECT_EQ(after.constraint, horizontal);
  const ScreenPoint anchor = view.to_screen({5, 0});
  EXPECT_NEAR(after.position.x, anchor.x, 1e-9);
  EXPECT_NEAR(after.position.y, anchor.y - 24, 1e-9);
  EXPECT_FALSE(before.position.x == after.position.x &&
               before.position.y == after.position.y);
}
