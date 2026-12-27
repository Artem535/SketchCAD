#include "sketchcad/constraint_glyph.h"

#include <cmath>
#include <optional>

namespace sketchcad {
namespace {
std::optional<Position> point_position(const Sketch& sketch, EntityId id) {
  const auto entity = sketch.entity(id);
  if (!entity) return std::nullopt;
  if (const auto* point = std::get_if<SketchPoint>(&*entity))
    return point->position;
  return std::nullopt;
}

// World position of the glyph's first-entity anchor (U14 anchor rules).
std::optional<Position> anchor_of(const Sketch& sketch, const Constraint& c) {
  const auto entity = sketch.entity(c.first);
  if (!entity) return std::nullopt;
  if (const auto* point = std::get_if<SketchPoint>(&*entity))
    return point->position;
  if (const auto* line = std::get_if<SketchLine>(&*entity)) {
    const auto start = point_position(sketch, line->start);
    const auto end = point_position(sketch, line->end);
    if (!start || !end) return std::nullopt;
    return Position{(start->x + end->x) / 2, (start->y + end->y) / 2};
  }
  if (const auto* circle = std::get_if<SketchCircle>(&*entity)) {
    const auto center = point_position(sketch, circle->center);
    if (!center) return std::nullopt;
    constexpr double kDiagonal = 0.70710678118654752440;  // cos(45 degrees)
    return Position{center->x + circle->radius * kDiagonal,
                    center->y + circle->radius * kDiagonal};
  }
  if (const auto* arc = std::get_if<SketchArc>(&*entity)) {
    const auto center = point_position(sketch, arc->center);
    if (!center) return std::nullopt;
    const double angle = arc->start_angle + arc->sweep_angle / 2;
    return Position{center->x + arc->radius * std::cos(angle),
                    center->y + arc->radius * std::sin(angle)};
  }
  if (const auto* spline = std::get_if<SketchSpline>(&*entity)) {
    if (spline->points.empty()) return std::nullopt;
    return point_position(sketch, spline->points.front());
  }
  return std::nullopt;
}

ScreenPoint offset_for(ConstraintKind kind, ScreenPoint anchor, double offset) {
  switch (kind) {
    case ConstraintKind::kHorizontal:
      return {anchor.x, anchor.y - offset};
    case ConstraintKind::kVertical:
      return {anchor.x + offset, anchor.y};
    case ConstraintKind::kFix:
      return {anchor.x + offset, anchor.y - offset};
    default:
      return {anchor.x, anchor.y - offset};
  }
}
}  // namespace

std::vector<ConstraintGlyph> layout_constraint_glyphs(
    const Sketch& sketch, const ViewTransform& view,
    const ConstraintGlyphStyle& style) {
  std::vector<ConstraintGlyph> glyphs;
  const double spacing = style.spacing_px;
  const auto free = [&](ScreenPoint candidate) {
    if (!(spacing > 0)) return true;
    for (const auto& glyph : glyphs)
      if (std::hypot(glyph.position.x - candidate.x,
                     glyph.position.y - candidate.y) < spacing)
        return false;
    return true;
  };
  for (const auto& [id, constraint] : sketch.constraints()) {
    if (is_dimension(constraint.kind)) continue;
    const auto anchor = anchor_of(sketch, constraint);
    if (!anchor) continue;
    ScreenPoint position =
        offset_for(constraint.kind, view.to_screen(*anchor), style.offset_px);
    if (!free(position)) {
      // Four upward steps, then one step right and the upward steps repeat
      // (U14). The cap only guards against a caller passing a huge style.
      for (int right = 0; right < 16 && !free(position); ++right) {
        for (int up = 0; up < 4 && !free(position); ++up)
          position.y -= spacing;
        if (!free(position)) position.x += spacing;
      }
    }
    glyphs.push_back(ConstraintGlyph{id, constraint.kind, position});
  }
  return glyphs;
}

}  // namespace sketchcad
