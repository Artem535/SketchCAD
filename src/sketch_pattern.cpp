#include "sketchcad/sketch_pattern.h"

#include <cmath>
#include <numbers>
#include <map>
#include <set>

namespace sketchcad {
namespace {

constexpr int kMaxPatternCount = 1000;

bool finite(double value) { return std::isfinite(value); }

std::vector<EntityId> component_of(const Sketch& sketch,
                                   std::span<const EntityId> seeds) {
  std::set<EntityId> entities;
  std::set<EntityId> points;
  bool changed = true;
  for (const EntityId seed : seeds)
    if (sketch.entity(seed)) entities.insert(seed);
  while (changed) {
    changed = false;
    for (const EntityId id : entities) {
      const auto entity = sketch.entity(id);
      if (!entity) continue;
      std::vector<EntityId> refs;
      if (const auto* point = std::get_if<SketchPoint>(&*entity)) {
        refs.push_back(point->id);
      } else if (const auto* line = std::get_if<SketchLine>(&*entity)) {
        refs = {line->start, line->end};
      } else if (const auto* circle = std::get_if<SketchCircle>(&*entity)) {
        refs = {circle->center};
      } else if (const auto* arc = std::get_if<SketchArc>(&*entity)) {
        refs = {arc->center};
      } else if (const auto* spline = std::get_if<SketchSpline>(&*entity)) {
        refs = spline->points;
      }
      for (const EntityId ref : refs)
        if (points.insert(ref).second) changed = true;
    }
    for (const auto& [id, entity] : sketch.entities()) {
      if (entities.contains(id)) continue;
      bool touches = false;
      if (const auto* line = std::get_if<SketchLine>(&entity))
        touches = points.contains(line->start) || points.contains(line->end);
      else if (const auto* circle = std::get_if<SketchCircle>(&entity))
        touches = points.contains(circle->center);
      else if (const auto* arc = std::get_if<SketchArc>(&entity))
        touches = points.contains(arc->center);
      else if (const auto* spline = std::get_if<SketchSpline>(&entity))
        for (const EntityId point : spline->points)
          touches = touches || points.contains(point);
      if (touches && entities.insert(id).second) changed = true;
    }
    if (changed) continue;
  }
  for (const EntityId point : points)
    if (sketch.entity(point)) entities.insert(point);
  return std::vector<EntityId>(entities.begin(), entities.end());
}

}  // namespace

std::optional<std::vector<EntityId>> mirror_component(
    Sketch& sketch, std::span<const EntityId> seeds, bool mirror_x) {
  const auto component = component_of(sketch, seeds);
  if (component.empty()) return std::nullopt;
  Sketch candidate = sketch;
  std::vector<EntityId> created;
  std::map<EntityId, EntityId> points;
  for (const EntityId id : component) {
    const auto entity = sketch.entity(id);
    if (!entity) continue;
    if (const auto* point = std::get_if<SketchPoint>(&*entity)) {
      Position position = point->position;
      if (mirror_x) position.y = -position.y;
      else position.x = -position.x;
      const auto next = candidate.create_point(position, point->construction);
      if (!next) return std::nullopt;
      points[id] = *next;
      created.push_back(*next);
    }
  }
  for (const EntityId id : component) {
    const auto entity = sketch.entity(id);
    if (!entity) continue;
    std::optional<EntityId> next;
    if (const auto* line = std::get_if<SketchLine>(&*entity)) {
      const auto start = points.find(line->start);
      const auto end = points.find(line->end);
      if (start == points.end() || end == points.end()) return std::nullopt;
      next = candidate.create_line(start->second, end->second,
                                   line->construction);
    } else if (const auto* circle = std::get_if<SketchCircle>(&*entity)) {
      const auto center = points.find(circle->center);
      if (center == points.end()) return std::nullopt;
      next = candidate.create_circle(center->second, circle->radius,
                                     circle->construction);
    } else if (const auto* arc = std::get_if<SketchArc>(&*entity)) {
      const auto center = points.find(arc->center);
      if (center == points.end()) return std::nullopt;
      next = candidate.create_arc(center->second, arc->radius,
                                  mirror_x ? -arc->start_angle
                                           : std::numbers::pi - arc->start_angle,
                                  -arc->sweep_angle, arc->construction);
    } else if (const auto* spline = std::get_if<SketchSpline>(&*entity)) {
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

std::optional<std::vector<EntityId>> pattern_linear_seeded(
    Sketch& sketch, std::span<const EntityId> seeds, int count_x, int count_y,
    double step_x, double step_y) {
  if (count_x < 1 || count_y < 1 || count_x > 500 || count_y > 500 ||
      !std::isfinite(step_x) || !std::isfinite(step_y))
    return std::nullopt;
  if ((count_x > 1 && step_x == 0) || (count_y > 1 && step_y == 0))
    return std::nullopt;
  const auto component = component_of(sketch, seeds);
  if (component.empty()) return std::nullopt;
  Sketch candidate = sketch;
  std::vector<EntityId> created;
  for (int ix = 0; ix < count_x; ++ix) {
    for (int iy = 0; iy < count_y; ++iy) {
      if (ix == 0 && iy == 0) continue;
      const double dx = ix * step_x;
      const double dy = iy * step_y;
      std::map<EntityId, EntityId> points;
      for (const EntityId id : component) {
        const auto entity = sketch.entity(id);
        if (!entity) continue;
        if (const auto* point = std::get_if<SketchPoint>(&*entity)) {
          const auto next = candidate.create_point(
              {point->position.x + dx, point->position.y + dy},
              point->construction);
          if (!next) return std::nullopt;
          points[id] = *next;
          created.push_back(*next);
        }
      }
      for (const EntityId id : component) {
        const auto entity = sketch.entity(id);
        if (!entity) continue;
        std::optional<EntityId> next;
        if (const auto* line = std::get_if<SketchLine>(&*entity)) {
          const auto start = points.find(line->start);
          const auto end = points.find(line->end);
          if (start == points.end() || end == points.end()) return std::nullopt;
          next = candidate.create_line(start->second, end->second,
                                       line->construction);
        } else if (const auto* circle = std::get_if<SketchCircle>(&*entity)) {
          const auto center = points.find(circle->center);
          if (center == points.end()) return std::nullopt;
          next = candidate.create_circle(center->second, circle->radius,
                                         circle->construction);
        } else if (const auto* arc = std::get_if<SketchArc>(&*entity)) {
          const auto center = points.find(arc->center);
          if (center == points.end()) return std::nullopt;
          next = candidate.create_arc(center->second, arc->radius,
                                      arc->start_angle, arc->sweep_angle,
                                      arc->construction);
        } else if (const auto* spline = std::get_if<SketchSpline>(&*entity)) {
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
    }
  }
  if (created.empty()) return std::nullopt;
  sketch = std::move(candidate);
  return created;
}

std::optional<std::vector<EntityId>> pattern_circular(
    Sketch& sketch, std::span<const EntityId> seeds, int count,
    Position center, double step_degrees) {
  if (count < 2 || count > 500 || !std::isfinite(step_degrees) ||
      !std::isfinite(center.x) || !std::isfinite(center.y) ||
      step_degrees == 0)
    return std::nullopt;
  const auto component = component_of(sketch, seeds);

  if (component.empty()) return std::nullopt;
  Sketch candidate = sketch;
  std::vector<EntityId> created;
  std::set<EntityId> members(component.begin(), component.end());
  for (int copy = 1; copy < count; ++copy) {
    const double angle = step_degrees * copy * std::numbers::pi / 180.0;
    const double c = std::cos(angle);
    const double s = std::sin(angle);
    const auto rotate = [&](Position p) {
      const double x = p.x - center.x;
      const double y = p.y - center.y;
      return Position{center.x + c * x - s * y, center.y + s * x + c * y};
    };
    std::map<EntityId, EntityId> points;
    for (const EntityId id : component) {
      const auto entity = sketch.entity(id);
      if (!entity) continue;
      if (const auto* point = std::get_if<SketchPoint>(&*entity)) {
        const auto next = candidate.create_point(rotate(point->position),
                                                 point->construction);
        if (!next) return std::nullopt;
        points[id] = *next;
        created.push_back(*next);
      }
    }
    for (const EntityId id : component) {
      const auto entity = sketch.entity(id);
      if (!entity) continue;
      std::optional<EntityId> next;
      if (const auto* line = std::get_if<SketchLine>(&*entity)) {
        const auto start = points.find(line->start);
        const auto end = points.find(line->end);
        if (start == points.end() || end == points.end())
          return std::nullopt;
        next = candidate.create_line(start->second, end->second,
                                     line->construction);
      } else if (const auto* circle = std::get_if<SketchCircle>(&*entity)) {
        const auto center_id = points.find(circle->center);
        if (center_id == points.end()) return std::nullopt;
        next = candidate.create_circle(center_id->second, circle->radius,
                                       circle->construction);
      } else if (const auto* arc = std::get_if<SketchArc>(&*entity)) {
        const auto center_id = points.find(arc->center);
        if (center_id == points.end()) return std::nullopt;
        next = candidate.create_arc(center_id->second, arc->radius,
                                    arc->start_angle + angle, arc->sweep_angle,
                                    arc->construction);
      } else if (const auto* spline = std::get_if<SketchSpline>(&*entity)) {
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
  }
  if (created.empty()) return std::nullopt;
  sketch = std::move(candidate);
  return created;
}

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
