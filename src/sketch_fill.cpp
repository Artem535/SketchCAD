#include "sketchcad/sketch_fill.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <set>
#include <vector>

#include "sketchcad/sketch_profile.h"

namespace sketchcad {
namespace {

struct Box {
  double min_x = 0;
  double max_x = 0;
  double min_y = 0;
  double max_y = 0;
};

void extend(Box& box, Position point) {
  box.min_x = std::min(box.min_x, point.x);
  box.max_x = std::max(box.max_x, point.x);
  box.min_y = std::min(box.min_y, point.y);
  box.max_y = std::max(box.max_y, point.y);
}

Box loop_box(const ProfileLoop& loop) {
  Box box;
  bool first = true;
  const auto add = [&](Position point) {
    if (first) {
      box = {point.x, point.x, point.y, point.y};
      first = false;
    } else {
      extend(box, point);
    }
  };
  for (const ProfileEdge& edge : loop.edges) {
    if (edge.kind == ProfileEdgeKind::kLine) {
      add(edge.start);
      add(edge.end);
    } else if (edge.kind == ProfileEdgeKind::kCircle) {
      add({edge.center.x - edge.radius, edge.center.y - edge.radius});
      add({edge.center.x + edge.radius, edge.center.y + edge.radius});
    } else {
      // Conservative full-circle bounds; exact arc extents are not needed for
      // candidate generation because containment is checked per point.
      add({edge.center.x - edge.radius, edge.center.y - edge.radius});
      add({edge.center.x + edge.radius, edge.center.y + edge.radius});
    }
  }
  return box;
}

bool diamond_inside(const ProfileFace& face, Position center, double half_x,
                    double half_y) {
  const std::array<Position, 9> probes{{
      center,
      {center.x - half_x, center.y},
      {center.x + half_x, center.y},
      {center.x, center.y - half_y},
      {center.x, center.y + half_y},
      {center.x - half_x / 2, center.y - half_y / 2},
      {center.x + half_x / 2, center.y - half_y / 2},
      {center.x - half_x / 2, center.y + half_y / 2},
      {center.x + half_x / 2, center.y + half_y / 2},
  }};
  for (const Position& point : probes)
    if (!profile_face_contains_point(face, point)) return false;
  return true;
}

bool loop_matches_seeds(const ProfileLoop& loop,
                        const std::set<EntityId>& seeds) {
  for (const ProfileEdge& edge : loop.edges)
    if (seeds.contains(edge.entity_id)) return true;
  return false;
}

bool face_matches_seeds(const ProfileFace& face,
                        const std::set<EntityId>& seeds) {
  if (seeds.empty()) return true;
  if (loop_matches_seeds(face.outer, seeds)) return true;
  for (const auto& hole : face.holes)
    if (loop_matches_seeds(hole, seeds)) return true;
  return false;
}

}  // namespace

std::optional<Sketch> diamond_fill(const Sketch& boundary,
                                   std::span<const EntityId> seeds,
                                   const DiamondFillParams& params) {
  if (!std::isfinite(params.step_x) || !std::isfinite(params.step_y) ||
      !std::isfinite(params.width) || !std::isfinite(params.height) ||
      !std::isfinite(params.margin) || !(params.step_x > 0) ||
      !(params.step_y > 0) || !(params.width > 0) || !(params.height > 0) ||
      params.margin < 0 || params.width >= params.step_x ||
      params.height >= params.step_y)
    return std::nullopt;
  const auto analysis = analyze_profiles(boundary);
  if (!analysis.ready_for_extrude() || analysis.faces.empty())
    return std::nullopt;
  std::set<EntityId> selected(seeds.begin(), seeds.end());
  Sketch result;
  const double half_x = params.width / 2.0 + params.margin;
  const double half_y = params.height / 2.0 + params.margin;
  const int max_diamonds = 5000;
  int accepted = 0;
  for (const auto& face : analysis.faces) {
    if (!face_matches_seeds(face, selected)) continue;
    const Box box = loop_box(face.outer);
    if (!(box.max_x > box.min_x) || !(box.max_y > box.min_y))
      return std::nullopt;
    const double center_x = (box.min_x + box.max_x) / 2.0;
    const double center_y = (box.min_y + box.max_y) / 2.0;
    const auto i_begin = static_cast<long long>(std::ceil(
        (box.min_x - center_x) / params.step_x));
    const auto i_end = static_cast<long long>(std::floor(
        (box.max_x - center_x) / params.step_x));
    const auto j_begin = static_cast<long long>(std::ceil(
        (box.min_y - center_y) / params.step_y));
    const auto j_end = static_cast<long long>(std::floor(
        (box.max_y - center_y) / params.step_y));
    const long long columns = i_end - i_begin + 1;
    const long long rows = j_end - j_begin + 1;
    if (columns <= 0 || rows <= 0 || columns > 2000 || rows > 2000 ||
        columns * rows > 200000)
      return std::nullopt;
    for (long long i = i_begin; i <= i_end; ++i) {
      const double x = center_x + static_cast<double>(i) * params.step_x;
      for (long long j = j_begin; j <= j_end; ++j) {
        const double y = center_y + static_cast<double>(j) * params.step_y;
        const Position center{x, y};
        if (!diamond_inside(face, center, half_x, half_y)) continue;
        const double half_w = params.width / 2.0;
        const double half_h = params.height / 2.0;
        const std::array<Position, 4> points{{
            {x - half_w, y},
            {x, y - half_h},
            {x + half_w, y},
            {x, y + half_h},
        }};
        if (!result.create_polyline(std::span<const Position>(points), true))
          return std::nullopt;
        if (++accepted > max_diamonds) return std::nullopt;
      }
    }
  }
  if (accepted == 0) return std::nullopt;
  return result;
}

}  // namespace sketchcad
