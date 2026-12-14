#include "sketchcad/sketch_pattern.h"

#include <cmath>
#include <numbers>
#include <map>

namespace sketchcad {
namespace {

constexpr int kMaxPatternCount = 1000;

bool finite(double value) { return std::isfinite(value); }

}  // namespace

std::optional<std::vector<EntityId>> mirror_sketch(Sketch& sketch,
                                                   MirrorAxis axis) {
  Sketch candidate = sketch;
  std::map<EntityId, EntityId> points;
  std::vector<EntityId> created;
  const auto transform = [axis](Position position) {
    if (axis == MirrorAxis::kX) position.y = -position.y;
    else position.x = -position.x;
    return position;
  };
  const auto angle = [axis](double value) {
    return axis == MirrorAxis::kX ? -value : std::numbers::pi - value;
  };
  for (const auto& [id, entity] : sketch.entities()) {
    const auto* point = std::get_if<SketchPoint>(&entity);
    if (!point) continue;
    const auto next =
        candidate.create_point(transform(point->position), point->construction);
    if (!next) return std::nullopt;
    points[id] = *next;
    created.push_back(*next);
  }
  for (const auto& [id, entity] : sketch.entities()) {
    (void)id;
    std::optional<EntityId> next;
    if (const auto* line = std::get_if<SketchLine>(&entity)) {
      const auto start = points.find(line->start);
      const auto end = points.find(line->end);
      if (start == points.end() || end == points.end()) return std::nullopt;
      next = candidate.create_line(start->second, end->second,
                                   line->construction);
    } else if (const auto* circle = std::get_if<SketchCircle>(&entity)) {
      const auto center = points.find(circle->center);
      if (center == points.end()) return std::nullopt;
      next = candidate.create_circle(center->second, circle->radius,
                                     circle->construction);
    } else if (const auto* arc = std::get_if<SketchArc>(&entity)) {
      const auto center = points.find(arc->center);
      if (center == points.end()) return std::nullopt;
      next = candidate.create_arc(center->second, arc->radius,
                                  angle(arc->start_angle), -arc->sweep_angle,
                                  arc->construction);
    } else if (const auto* spline = std::get_if<SketchSpline>(&entity)) {
      std::vector<EntityId> mapped;
      for (const EntityId point : spline->points) {
        const auto found = points.find(point);
        if (found == points.end()) return std::nullopt;
        mapped.push_back(found->second);
      }
      next = candidate.create_spline_from_points(mapped, spline->closed,
                                                 spline->construction);
    }
    if (next) created.push_back(*next);
  }
  if (created.empty()) return std::nullopt;
  sketch = std::move(candidate);
  return created;
}

std::optional<std::vector<EntityId>> pattern_linear(
    Sketch& sketch, const LinearPattern& pattern) {
  if (pattern.count_x < 1 || pattern.count_y < 1 ||
      pattern.count_x > kMaxPatternCount ||
      pattern.count_y > kMaxPatternCount ||
      !finite(pattern.step_x) || !finite(pattern.step_y))
    return std::nullopt;
  const bool expand_x = pattern.count_x > 1;
  const bool expand_y = pattern.count_y > 1;
  if (!expand_x && !expand_y) return std::nullopt;
  if ((expand_x && pattern.step_x == 0) ||
      (expand_y && pattern.step_y == 0))
    return std::nullopt;

  Sketch candidate = sketch;
  std::vector<EntityId> created;
  for (int ix = 0; ix < pattern.count_x; ++ix) {
    for (int iy = 0; iy < pattern.count_y; ++iy) {
      if (ix == 0 && iy == 0) continue;
      const double dx = ix * pattern.step_x;
      const double dy = iy * pattern.step_y;
      std::map<EntityId, EntityId> points;
      for (const auto& [id, entity] : sketch.entities()) {
        const auto* point = std::get_if<SketchPoint>(&entity);
        if (!point) continue;
        const auto next = candidate.create_point(
            {point->position.x + dx, point->position.y + dy},
            point->construction);
        if (!next) return std::nullopt;
        points[id] = *next;
        created.push_back(*next);
      }
      for (const auto& [id, entity] : sketch.entities()) {
        (void)id;
        std::optional<EntityId> next;
        if (const auto* line = std::get_if<SketchLine>(&entity)) {
          const auto start = points.find(line->start);
          const auto end = points.find(line->end);
          if (start == points.end() || end == points.end())
            return std::nullopt;
          next = candidate.create_line(start->second, end->second,
                                       line->construction);
        } else if (const auto* circle = std::get_if<SketchCircle>(&entity)) {
          const auto center = points.find(circle->center);
          if (center == points.end()) return std::nullopt;
          next = candidate.create_circle(center->second, circle->radius,
                                         circle->construction);
        } else if (const auto* arc = std::get_if<SketchArc>(&entity)) {
          const auto center = points.find(arc->center);
          if (center == points.end()) return std::nullopt;
          next = candidate.create_arc(center->second, arc->radius,
                                      arc->start_angle, arc->sweep_angle,
                                      arc->construction);
        } else if (const auto* spline = std::get_if<SketchSpline>(&entity)) {
          std::vector<EntityId> mapped;
          mapped.reserve(spline->points.size());
          for (const EntityId point : spline->points) {
            const auto found = points.find(point);
            if (found == points.end()) return std::nullopt;
            mapped.push_back(found->second);
          }
          next = candidate.create_spline_from_points(
              mapped, spline->closed, spline->construction);
        }
        if (next) created.push_back(*next);
      }
      if (created.size() > 100000) return std::nullopt;
    }
  }
  sketch = std::move(candidate);
  return created;
}

}  // namespace sketchcad
