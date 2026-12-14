#include "sketchcad/sketch_fill.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <set>
#include <utility>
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


bool near_value(double a, double b) { return std::abs(a - b) <= 1e-6; }

double pitch_of(std::vector<double> values) {
  std::sort(values.begin(), values.end());
  std::vector<double> unique;
  for (const double value : values)
    if (unique.empty() || std::abs(unique.back() - value) > 1e-6)
      unique.push_back(value);
  if (unique.size() < 2) return 0.0;
  double smallest = std::numeric_limits<double>::infinity();
  for (std::size_t index = 1; index < unique.size(); ++index) {
    const double delta = unique[index] - unique[index - 1];
    if (delta > 1e-6) smallest = std::min(smallest, delta);
  }
  return std::isfinite(smallest) ? smallest : 0.0;
}


std::array<Position, 6> regular_hexagon(Position center, double radius,
                                        bool flat_top) {
  const double start = flat_top ? 0.0 : std::numbers::pi / 2.0;
  std::array<Position, 6> points{};
  for (int index = 0; index < 6; ++index) {
    const double angle = start + index * std::numbers::pi / 3.0;
    points[index] = {center.x + radius * std::cos(angle),
                     center.y + radius * std::sin(angle)};
  }
  return points;
}

bool hexagon_inside_face(const ProfileFace& face, Position center,
                         const std::array<Position, 6>& points) {
  if (!profile_face_contains_point(face, center)) return false;
  for (std::size_t index = 0; index < points.size(); ++index) {
    if (!profile_face_contains_point(face, points[index])) return false;
    const Position next = points[(index + 1) % points.size()];
    const Position middle{(points[index].x + next.x) / 2.0,
                          (points[index].y + next.y) / 2.0};
    if (!profile_face_contains_point(face, middle)) return false;
  }
  return true;
}
}

std::vector<DiamondGroup> detect_diamond_groups(const Sketch& sketch) {
  struct Group {
    double width = 0;
    double height = 0;
    std::vector<Position> centers;
  };
  std::map<std::pair<long long, long long>, Group> groups;
  const auto profile = analyze_profiles(sketch);
  for (const auto& face : profile.faces) {
    if (!face.holes.empty() || face.outer.edges.size() != 4) continue;
    bool all_lines = true;
    for (const auto& edge : face.outer.edges)
      all_lines = all_lines && edge.kind == ProfileEdgeKind::kLine;
    if (!all_lines) continue;
    std::vector<Position> vertices;
    for (const auto& edge : face.outer.edges) {
      vertices.push_back(edge.start);
      vertices.push_back(edge.end);
    }
    std::sort(vertices.begin(), vertices.end(),
              [](const Position& a, const Position& b) {
                return a.x < b.x || (a.x == b.x && a.y < b.y);
              });
    vertices.erase(
        std::unique(vertices.begin(), vertices.end(),
                    [](const Position& a, const Position& b) {
                      return near_value(a.x, b.x) && near_value(a.y, b.y);
                    }),
        vertices.end());
    if (vertices.size() != 4) continue;
    double min_x = vertices.front().x;
    double max_x = vertices.front().x;
    double min_y = vertices.front().y;
    double max_y = vertices.front().y;
    for (const auto& point : vertices) {
      min_x = std::min(min_x, point.x);
      max_x = std::max(max_x, point.x);
      min_y = std::min(min_y, point.y);
      max_y = std::max(max_y, point.y);
    }
    const double width = max_x - min_x;
    const double height = max_y - min_y;
    if (!(width > 0) || !(height > 0)) continue;
    const double expected_area = width * height / 2.0;
    if (std::abs(std::abs(face.area) - expected_area) >
        std::max(1e-4, expected_area * 1e-3))
      continue;
    const double cx = (min_x + max_x) / 2.0;
    const double cy = (min_y + max_y) / 2.0;
    bool left = false, right = false, bottom = false, top = false;
    for (const auto& point : vertices) {
      left = left || (near_value(point.x, min_x) && near_value(point.y, cy));
      right = right || (near_value(point.x, max_x) && near_value(point.y, cy));
      bottom =
          bottom || (near_value(point.x, cx) && near_value(point.y, min_y));
      top = top || (near_value(point.x, cx) && near_value(point.y, max_y));
    }
    if (!(left && right && bottom && top)) continue;
    const auto key = std::pair{
        static_cast<long long>(std::llround(width * 1000.0)),
        static_cast<long long>(std::llround(height * 1000.0))};
    auto& group = groups[key];
    group.width = width;
    group.height = height;
    group.centers.push_back({cx, cy});
  }
  std::vector<DiamondGroup> result;
  for (const auto& [key, group] : groups) {
    (void)key;
    std::vector<double> xs;
    std::vector<double> ys;
    for (const auto& center : group.centers) {
      xs.push_back(center.x);
      ys.push_back(center.y);
    }
    result.push_back({group.width, group.height, pitch_of(xs), pitch_of(ys),
                      group.centers});
  }
  return result;
}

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

std::optional<Sketch> honeycomb_fill(const Sketch& boundary,
                                     std::span<const EntityId> seeds,
                                     const HoneycombFillParams& params) {
  if (!std::isfinite(params.cell) || !std::isfinite(params.wall) ||
      !std::isfinite(params.margin) || !(params.cell > 0) ||
      !(params.wall > 0) || params.margin < 0)
    return std::nullopt;
  const auto analysis = analyze_profiles(boundary);
  if (!analysis.ready_for_extrude() || analysis.faces.empty())
    return std::nullopt;
  const std::set<EntityId> selected(seeds.begin(), seeds.end());
  Sketch result;
  const double sqrt_three = std::numbers::sqrt3;
  const double hole_radius = params.cell / sqrt_three;
  const double probe_radius =
      (params.cell / 2.0 + params.margin) / (sqrt_three / 2.0);
  const double pitch = params.cell + params.wall;
  const Position u = params.flat_top
                         ? Position{pitch * sqrt_three / 2.0, pitch / 2.0}
                         : Position{pitch, 0.0};
  const Position v = params.flat_top
                         ? Position{0.0, pitch}
                         : Position{pitch / 2.0, pitch * sqrt_three / 2.0};
  const double determinant = u.x * v.y - u.y * v.x;
  if (!(std::abs(determinant) > 1e-12)) return std::nullopt;
  constexpr int kMaxCells = 5000;
  int accepted = 0;
  for (const auto& face : analysis.faces) {
    if (!face_matches_seeds(face, selected)) continue;
    const Box box = loop_box(face.outer);
    if (!(box.max_x > box.min_x) || !(box.max_y > box.min_y))
      return std::nullopt;
    const Position origin{(box.min_x + box.max_x) / 2.0,
                          (box.min_y + box.max_y) / 2.0};
    const std::array<Position, 4> corners{{
        {box.min_x, box.min_y},
        {box.max_x, box.min_y},
        {box.min_x, box.max_y},
        {box.max_x, box.max_y},
    }};
    double min_i = std::numeric_limits<double>::infinity();
    double max_i = -std::numeric_limits<double>::infinity();
    double min_j = std::numeric_limits<double>::infinity();
    double max_j = -std::numeric_limits<double>::infinity();
    for (const Position& corner : corners) {
      const Position delta{corner.x - origin.x, corner.y - origin.y};
      const double i = (delta.x * v.y - delta.y * v.x) / determinant;
      const double j = (u.x * delta.y - u.y * delta.x) / determinant;
      min_i = std::min(min_i, i);
      max_i = std::max(max_i, i);
      min_j = std::min(min_j, j);
      max_j = std::max(max_j, j);
    }
    const long long i_begin = static_cast<long long>(std::floor(min_i));
    const long long i_end = static_cast<long long>(std::ceil(max_i));
    const long long j_begin = static_cast<long long>(std::floor(min_j));
    const long long j_end = static_cast<long long>(std::ceil(max_j));
    const long long columns = i_end - i_begin + 1;
    const long long rows = j_end - j_begin + 1;
    if (columns <= 0 || rows <= 0 || columns > 2000 || rows > 2000 ||
        columns * rows > 200000)
      return std::nullopt;
    for (long long i = i_begin; i <= i_end; ++i) {
      for (long long j = j_begin; j <= j_end; ++j) {
        const Position center{
            origin.x + static_cast<double>(i) * u.x +
                static_cast<double>(j) * v.x,
            origin.y + static_cast<double>(i) * u.y +
                static_cast<double>(j) * v.y};
        if (!profile_face_contains_point(face, center)) continue;
        const auto probe =
            regular_hexagon(center, probe_radius, params.flat_top);
        if (!hexagon_inside_face(face, center, probe)) continue;
        const auto points = regular_hexagon(center, hole_radius, params.flat_top);
        if (!result.create_polyline(points, true)) return std::nullopt;
        if (++accepted > kMaxCells) return std::nullopt;
      }
    }
  }
  if (accepted == 0) return std::nullopt;
  return result;
}

}  // namespace sketchcad
