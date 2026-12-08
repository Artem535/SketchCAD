#include "sketchcad/spline.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>

namespace sketchcad {
namespace {

std::optional<Position> point_position(const Sketch& sketch, EntityId id) {
  const auto entity = sketch.entity(id);
  if (!entity) return std::nullopt;
  const auto* point = std::get_if<SketchPoint>(&*entity);
  if (!point) return std::nullopt;
  return point->position;
}

double point_segment_distance(Position p, Position a, Position b) {
  const double dx = b.x - a.x;
  const double dy = b.y - a.y;
  const double length2 = dx * dx + dy * dy;
  if (length2 <= 0.0) return std::hypot(p.x - a.x, p.y - a.y);
  const double t =
      std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / length2, 0.0, 1.0);
  return std::hypot(p.x - (a.x + t * dx), p.y - (a.y + t * dy));
}

// Centripetal knot spacing (alpha = 0.5). Uniform Catmull-Rom loops when
// traced vertices are unevenly spaced, which showed up as spikes on a traced
// keychain outline.
double knot_distance(Position a, Position b) {
  return std::sqrt(std::hypot(b.x - a.x, b.y - a.y));
}

Position tangent(Position previous, Position current, Position next,
                 double d_previous, double d_next) {
  if (d_previous <= 1e-12 || d_next <= 1e-12) return {0, 0};
  return {
      (current.x - previous.x) / d_previous -
          (next.x - previous.x) / (d_previous + d_next) +
          (next.x - current.x) / d_next,
      (current.y - previous.y) / d_previous -
          (next.y - previous.y) / (d_previous + d_next) +
          (next.y - current.y) / d_next};
}

CubicBezier segment(Position start, Position end, Position start_tangent,
                    Position end_tangent, double delta) {
  CubicBezier bezier;
  bezier.p0 = start;
  bezier.p3 = end;
  bezier.p1 = {start.x + start_tangent.x * delta / 3.0,
               start.y + start_tangent.y * delta / 3.0};
  bezier.p2 = {end.x - end_tangent.x * delta / 3.0,
               end.y - end_tangent.y * delta / 3.0};
  return bezier;
}

void split(const CubicBezier& bezier, CubicBezier& left, CubicBezier& right) {
  const Position a = {0.5 * (bezier.p0.x + bezier.p1.x),
                      0.5 * (bezier.p0.y + bezier.p1.y)};
  const Position b = {0.5 * (bezier.p1.x + bezier.p2.x),
                      0.5 * (bezier.p1.y + bezier.p2.y)};
  const Position c = {0.5 * (bezier.p2.x + bezier.p3.x),
                      0.5 * (bezier.p2.y + bezier.p3.y)};
  const Position d = {0.5 * (a.x + b.x), 0.5 * (a.y + b.y)};
  const Position e = {0.5 * (b.x + c.x), 0.5 * (b.y + c.y)};
  const Position f = {0.5 * (d.x + e.x), 0.5 * (d.y + e.y)};
  left = {bezier.p0, a, d, f};
  right = {f, e, c, bezier.p3};
}

void flatten(const CubicBezier& bezier, double tolerance, int depth,
             std::vector<Position>& out) {
  const double deviation =
      std::max(point_segment_distance(bezier.p1, bezier.p0, bezier.p3),
               point_segment_distance(bezier.p2, bezier.p0, bezier.p3));
  if (deviation <= tolerance || depth >= 16) {
    out.push_back(bezier.p3);
    return;
  }
  CubicBezier left, right;
  split(bezier, left, right);
  flatten(left, tolerance, depth + 1, out);
  flatten(right, tolerance, depth + 1, out);
}

}  // namespace

std::vector<CubicBezier> spline_segments(const Sketch& sketch,
                                         const SketchSpline& spline) {
  const std::size_t count = spline.points.size();
  if (count < (spline.closed ? 3u : 2u)) return {};
  std::vector<Position> points;
  points.reserve(count);
  for (const EntityId id : spline.points) {
    const auto position = point_position(sketch, id);
    if (!position) return {};
    points.push_back(*position);
  }

  std::vector<CubicBezier> segments;
  segments.reserve(spline.closed ? count : count - 1);
  const auto wrap = [count](std::ptrdiff_t index) {
    return (index % static_cast<std::ptrdiff_t>(count) +
            static_cast<std::ptrdiff_t>(count)) %
           static_cast<std::ptrdiff_t>(count);
  };
  if (spline.closed) {
    std::vector<double> distances(count);
    for (std::size_t i = 0; i < count; ++i)
      distances[i] = knot_distance(points[i], points[(i + 1) % count]);
    std::vector<Position> tangents(count);
    for (std::size_t i = 0; i < count; ++i)
      tangents[i] = tangent(
          points[wrap(static_cast<std::ptrdiff_t>(i) - 1)], points[i],
          points[(i + 1) % count],
          distances[wrap(static_cast<std::ptrdiff_t>(i) - 1)], distances[i]);
    for (std::size_t i = 0; i < count; ++i) {
      const std::size_t next = (i + 1) % count;
      segments.push_back(segment(points[i], points[next], tangents[i],
                                 tangents[next], distances[i]));
    }
    return segments;
  }

  std::vector<Position> extended;
  extended.reserve(count + 2);
  extended.push_back({2.0 * points[0].x - points[1].x,
                      2.0 * points[0].y - points[1].y});
  extended.insert(extended.end(), points.begin(), points.end());
  extended.push_back(
      {2.0 * points[count - 1].x - points[count - 2].x,
       2.0 * points[count - 1].y - points[count - 2].y});
  std::vector<double> distances(count + 1);
  for (std::size_t i = 0; i <= count; ++i)
    distances[i] = knot_distance(extended[i], extended[i + 1]);
  for (std::size_t i = 0; i + 1 < count; ++i) {
    const Position start = points[i], end = points[i + 1];
    const Position start_tangent = tangent(extended[i], extended[i + 1],
                                           extended[i + 2], distances[i],
                                           distances[i + 1]);
    const Position end_tangent = tangent(extended[i + 1], extended[i + 2],
                                         extended[i + 3], distances[i + 1],
                                         distances[i + 2]);
    segments.push_back(
        segment(start, end, start_tangent, end_tangent, distances[i + 1]));
  }
  return segments;
}

Position bezier_point(const CubicBezier& bezier, double t) {
  const double u = 1.0 - t;
  const double a = u * u * u;
  const double b = 3.0 * u * u * t;
  const double c = 3.0 * u * t * t;
  const double d = t * t * t;
  return {a * bezier.p0.x + b * bezier.p1.x + c * bezier.p2.x +
              d * bezier.p3.x,
          a * bezier.p0.y + b * bezier.p1.y + c * bezier.p2.y +
              d * bezier.p3.y};
}

std::vector<Position> tessellate_bezier(const CubicBezier& bezier,
                                        double tolerance) {
  std::vector<Position> points;
  if (!std::isfinite(tolerance) || tolerance <= 0.0) return points;
  flatten(bezier, tolerance, 0, points);
  return points;
}

std::optional<SplineHit> nearest_spline_point(const Sketch& sketch,
                                              const SketchSpline& spline,
                                              Position point,
                                              double max_distance) {
  const auto segments = spline_segments(sketch, spline);
  if (segments.empty()) return std::nullopt;
  constexpr int kSamples = 48;
  SplineHit best;
  best.distance = std::numeric_limits<double>::infinity();
  for (std::size_t segment = 0; segment < segments.size(); ++segment) {
    for (int sample = 0; sample <= kSamples; ++sample) {
      const double t = static_cast<double>(sample) / kSamples;
      const Position on_curve = bezier_point(segments[segment], t);
      const double distance =
          std::hypot(on_curve.x - point.x, on_curve.y - point.y);
      if (distance < best.distance) {
        best = {segment, t, on_curve, distance};
      }
    }
  }
  if (!std::isfinite(best.distance) || best.distance > max_distance)
    return std::nullopt;
  return best;
}

std::vector<Position> tessellate_spline(const Sketch& sketch,
                                        const SketchSpline& spline,
                                        double tolerance) {
  if (!std::isfinite(tolerance) || tolerance <= 0.0) return {};
  const auto segments = spline_segments(sketch, spline);
  if (segments.empty()) return {};
  std::vector<Position> result;
  result.push_back(segments.front().p0);
  double current = tolerance;
  for (int attempt = 0; attempt < 24; ++attempt) {
    result.resize(1);
    for (const CubicBezier& bezier : segments)
      flatten(bezier, current, 0, result);
    if (result.size() <= kSplineMaxChords) return result;
    current *= 2.0;
  }

  // Guaranteed bound for a pathological curve: keep the endpoints and sample
  // the parameter uniformly. This is a safety valve, not the normal path.
  result.clear();
  const std::size_t samples = kSplineMaxChords;
  result.reserve(samples + 1);
  const std::size_t segment_count = segments.size();
  for (std::size_t i = 0; i <= samples; ++i) {
    const double u =
        static_cast<double>(i) * static_cast<double>(segment_count) / samples;
    const std::size_t segment =
        std::min(static_cast<std::size_t>(u), segment_count - 1);
    const double local = u - static_cast<double>(segment);
    result.push_back(bezier_point(segments[segment], local));
  }
  return result;
}

}  // namespace sketchcad
