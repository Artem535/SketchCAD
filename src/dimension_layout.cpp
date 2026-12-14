#include "sketchcad/dimension_layout.h"

#include <algorithm>
#include <cmath>
#include <map>

#include "sketchcad/solver.h"

namespace sketchcad {
namespace {
constexpr double kPi = std::numbers::pi;
constexpr double kEps = 1e-9;
// Free space next to a dimension line for its arrows and text, px.
constexpr double kRoom = 8;
constexpr double kTail = 10;     // Dimension line past outside arrows.
constexpr double kLeader = 24;   // Outside radius leader past the arrow.
constexpr double kRadiusShare = 0.6;

using P = ScreenPoint;
P operator+(P a, P b) { return {a.x + b.x, a.y + b.y}; }
P operator-(P a, P b) { return {a.x - b.x, a.y - b.y}; }
P operator*(P a, double k) { return {a.x * k, a.y * k}; }
double dot(P a, P b) { return a.x * b.x + a.y * b.y; }
double cross(P a, P b) { return a.x * b.y - a.y * b.x; }
double norm(P a) { return std::hypot(a.x, a.y); }
P unit(P a) { return a * (1 / norm(a)); }
P mid(P a, P b) { return (a + b) * 0.5; }
P polar(double angle) { return {std::cos(angle), std::sin(angle)}; }

// ESKD: text along the dimension line, never upside down; vertical reads
// bottom to top.
double readable(double angle) {
  while (angle >= kPi / 2) angle -= kPi;
  while (angle < -kPi / 2) angle += kPi;
  return angle;
}
// The text's own up direction on screen.
P up(double text_angle) { return {std::sin(text_angle), -std::cos(text_angle)}; }

class Builder {
 public:
  Builder(const DimensionStyle& style, DimensionGraphic& g)
      : style_(style), g_(g) {}

  void segment(P a, P b) { g_.segments.push_back({a, b}); }

  void arrow(P tip, P direction) {
    const P base = tip - direction * style_.arrow_length;
    const P side = P{-direction.y, direction.x} *
                   (style_.arrow_length * std::tan(style_.arrow_half_angle));
    g_.arrows.push_back({tip, base + side, base - side});
  }

  void text(P at, double direction) {
    g_.text_angle = readable(direction);
    g_.text_position = at + up(g_.text_angle) * style_.text_gap;
  }

  // Dimension line between a and b with arrows at both ends; outside
  // arrows pointing inward when there is no room between them.
  void dimension_line(P a, P b, double along = 0.5) {
    const double length = norm(b - a);
    if (length < kEps) {
      text(a, 0);
      return;
    }
    const P u = unit(b - a);
    if (length >= 2 * style_.arrow_length + kRoom) {
      segment(a, b);
      arrow(a, u * -1);
      arrow(b, u);
    } else {
      const double tail = style_.arrow_length + kTail;
      segment(a - u * tail, b + u * tail);
      arrow(a, u);
      arrow(b, u * -1);
    }
    text(a + (b - a) * along, std::atan2(u.y, u.x));
  }

  // Aligned linear dimension of a-b, `offset` px along the unit normal n.
  void linear(P a, P b, P n, double offset, double along = 0.5) {
    const double reach = offset + style_.overshoot;
    segment(a, a + n * reach);
    segment(b, b + n * reach);
    dimension_line(a + n * offset, b + n * offset, along);
  }

  // Extension along `ray` from the segment's farthest point on it to just
  // past `radius`, when the segment does not reach the arc.
  void ray_extension(P vertex, P ray, P e1, P e2, double radius) {
    const double reach = std::max({dot(e1 - vertex, ray), dot(e2 - vertex, ray), 0.0});
    if (reach < radius)
      segment(vertex + ray * reach, vertex + ray * (radius + style_.overshoot));
  }

 private:
  const DimensionStyle& style_;
  DimensionGraphic& g_;
};

// Normal of a-b facing away from `centre`; up, or left for vertical, on a
// tie.
P outward(P a, P b, P centre) {
  const P u = unit(b - a);
  P n{-u.y, u.x};
  const double side = dot(n, mid(a, b) - centre);
  if (std::abs(side) > 1e-6) return side > 0 ? n : n * -1;
  if (std::abs(n.y) > 1e-9) return n.y < 0 ? n : n * -1;
  return n.x < 0 ? n : n * -1;
}
// Centroid (screen) of each point's connected group: points linked by line
// endpoints and by curves sharing a centre (issue #41).
std::map<EntityId, P> group_centres(const Sketch& sketch,
                                    const ViewTransform& view) {
  std::map<EntityId, EntityId> parent;
  const auto find = [&](EntityId id) {
    while (parent[id] != id) id = parent[id] = parent[parent[id]];
    return id;
  };
  for (const auto& [id, e] : sketch.entities())
    if (std::holds_alternative<SketchPoint>(e)) parent[id] = id;
  for (const auto& [id, e] : sketch.entities())
    if (const auto* l = std::get_if<SketchLine>(&e))
      parent[find(l->start)] = find(l->end);
  std::map<EntityId, std::pair<P, int>> sums;
  for (const auto& [id, root] : parent) {
    auto& [sum, n] = sums[find(id)];
    sum = sum +
          view.to_screen(std::get<SketchPoint>(*sketch.entity(id)).position);
    ++n;
  }
  std::map<EntityId, P> centres;
  for (const auto& [id, root] : parent) {
    const auto& [sum, n] = sums[find(id)];
    centres[id] = sum * (1.0 / n);
  }
  return centres;
}
}  // namespace

std::optional<DimensionPlacement> dimension_placement_at(const Sketch& sketch,
                                                         const Constraint& c,
                                                         Position at) {
  const auto point = [&](EntityId id) -> std::optional<Position> {
    const auto e = sketch.entity(id);
    if (!e || !std::holds_alternative<SketchPoint>(*e)) return std::nullopt;
    return std::get<SketchPoint>(*e).position;
  };
  const auto e = sketch.entity(c.first);
  if (!e) return std::nullopt;
  if (c.kind == ConstraintKind::kRadius) {
    EntityId centre = 0;
    if (const auto* k = std::get_if<SketchCircle>(&*e)) centre = k->center;
    if (const auto* k = std::get_if<SketchArc>(&*e)) centre = k->center;
    const auto o = point(centre);
    if (!o) return std::nullopt;
    const double dx = at.x - o->x, dy = at.y - o->y;
    return DimensionPlacement{std::max(std::hypot(dx, dy), 0.5), 0.5,
                              std::atan2(dy, dx)};
  }
  std::optional<Position> a, b;
  if (c.kind == ConstraintKind::kLength) {
    const auto* l = std::get_if<SketchLine>(&*e);
    if (!l) return std::nullopt;
    a = point(l->start);
    b = point(l->end);
  } else if (c.kind == ConstraintKind::kDistance) {
    a = point(c.first);
    b = point(c.second);
  }
  if (!a || !b) return std::nullopt;
  const double dx = b->x - a->x, dy = b->y - a->y;
  const double length2 = dx * dx + dy * dy;
  if (length2 <= 0) return std::nullopt;
  const double px = at.x - a->x, py = at.y - a->y;
  // Signed distance along the left normal of a -> b; position along a -> b.
  return DimensionPlacement{(px * -dy + py * dx) / std::sqrt(length2),
                            std::clamp((px * dx + py * dy) / length2, 0.0, 1.0),
                            0};
}

std::vector<DimensionGraphic> layout_dimensions(const Sketch& sketch,
                                                const ViewTransform& view,
                                                const DimensionStyle& style) {
  std::vector<DimensionGraphic> result;
  const std::map<EntityId, P> centres = group_centres(sketch, view);
  const auto point = [&](EntityId id) {
    return view.to_screen(std::get<SketchPoint>(*sketch.entity(id)).position);
  };
  const auto ends = [&](EntityId line) {
    const auto l = std::get<SketchLine>(*sketch.entity(line));
    return std::pair{point(l.start), point(l.end)};
  };
  const auto is_line = [&](EntityId id) {
    return std::holds_alternative<SketchLine>(*sketch.entity(id));
  };
  // Screen direction of a world vector.
  const auto screen_direction = [&](Position v) {
    return unit(view.to_screen(v) - view.to_screen({0, 0}));
  };
  // Linear dimension of a-b, placed (U09) or automatic (U06).
  const auto linear = [&](Builder& b, const Constraint& c, P a, P e,
                          P centre) {
    if (!c.placement) {
      b.linear(a, e, outward(a, e, centre), style.offset);
      return;
    }
    const Position wa = view.to_world(a), we = view.to_world(e);
    const P n = screen_direction({-(we.y - wa.y), we.x - wa.x});
    const double offset = c.placement->offset * view.scale();
    b.linear(a, e, offset < 0 ? n * -1 : n, std::abs(offset),
             c.placement->along);
  };

  for (const auto& [id, c] : sketch.constraints()) {
    if (!is_dimension(c.kind)) continue;
    DimensionGraphic g;
    g.id = id;
    g.kind = c.kind;
    g.value = c.value;
    g.reference = c.reference;
    if (c.reference)
      g.value = measure(sketch, c.kind, c.first, c.second).value_or(c.value);
    Builder b(style, g);
    switch (c.kind) {
      case ConstraintKind::kLength: {
        const auto [s, e] = ends(c.first);
        const P centre =
            centres.at(std::get<SketchLine>(*sketch.entity(c.first)).start);
        if (norm(e - s) < kEps) b.text(s, 0);
        else linear(b, c, s, e, centre);
        break;
      }
      case ConstraintKind::kDistance: {
        if (is_line(c.first) && is_line(c.second)) {
          const auto [a0, a1] = ends(c.first);
          const auto [b0, b1] = ends(c.second);
          const P p = mid(a0, a1);
          const P d = b1 - b0;
          if (norm(d) < kEps) break;
          const double t = dot(p - b0, d) / dot(d, d);
          const P foot = b0 + d * t;
          if (norm(foot - p) < kEps) b.text(p, 0);
          else b.dimension_line(p, foot);
          break;
        }
        const P p = point(c.first);
        if (!is_line(c.second)) {
          const P q = point(c.second);
          if (norm(q - p) < kEps) b.text(p, 0);
          else linear(b, c, p, q, centres.at(c.first));
          break;
        }
        const auto [s, e] = ends(c.second);
        const P d = e - s;
        const double t = norm(d) < kEps ? 0 : dot(p - s, d) / dot(d, d);
        const P foot = s + d * t;
        if (t < 0 || t > 1) {
          const P from = t < 0 ? s : e;
          b.segment(from, foot + unit(foot - from) * style.overshoot);
        }
        b.dimension_line(p, foot);
        break;
      }
      case ConstraintKind::kRadius: {
        const Entity e = *sketch.entity(c.first);
        const auto* circle = std::get_if<SketchCircle>(&e);
        const auto* arc = std::get_if<SketchArc>(&e);
        const P centre_px = point(circle ? circle->center : arc->center);
        const double r = (circle ? circle->radius : arc->radius) * view.scale();
        // World angles are counter-clockwise; screen Y is flipped.
        const double world =
            c.placement ? c.placement->angle
            : circle    ? kPi / 4
                        : arc->start_angle + arc->sweep_angle / 2;
        const P u{std::cos(world), -std::sin(world)};
        const P tip = centre_px + u * r;
        const double direction = std::atan2(u.y, u.x);
        if (c.placement) {
          // The text sits `offset` from the centre, inside or outside.
          const P text = centre_px + u * (c.placement->offset * view.scale());
          if (norm(text - centre_px) <= r) {
            b.segment(centre_px, tip);
            b.arrow(tip, u);
          } else {
            b.segment(tip, text);
            b.arrow(tip, u * -1);
          }
          b.text(text, direction);
        } else if (r >= 2 * style.arrow_length) {
          b.segment(centre_px, tip);
          b.arrow(tip, u);
          b.text(mid(centre_px, tip), direction);
        } else {
          const P end = centre_px + u * (r + style.arrow_length + kLeader);
          b.segment(tip, end);
          b.arrow(tip, u * -1);
          b.text(mid(tip + u * style.arrow_length, end), direction);
        }
        break;
      }
      case ConstraintKind::kAngle: {
        const auto [a1, b1] = ends(c.first);
        const auto [a2, b2] = ends(c.second);
        const P d1 = b1 - a1, d2 = b2 - a2;
        const double det = cross(d1, d2);
        if (std::abs(det) <= 1e-9 * norm(d1) * norm(d2)) {
          b.text(mid(mid(a1, b1), mid(a2, b2)), 0);
          break;
        }
        const P vertex = a1 + d1 * (cross(a2 - a1, d2) / det);
        const auto ray = [&](P s, P e) {
          return unit(norm(s - vertex) > norm(e - vertex) ? s - vertex
                                                          : e - vertex);
        };
        const P r1 = ray(a1, b1);
        P r2 = ray(a2, b2);
        const double between = std::acos(std::clamp(dot(r1, r2), -1.0, 1.0));
        if (std::abs(between - c.value) > 1e-6) r2 = r2 * -1;
        const double reach1 = std::max(dot(a1 - vertex, r1), dot(b1 - vertex, r1));
        const double reach2 = std::max(dot(a2 - vertex, r2), dot(b2 - vertex, r2));
        const double shorter = std::min(std::max(reach1, 0.0), std::max(reach2, 0.0));
        const double radius =
            c.placement ? c.placement->offset * view.scale()
                        : std::clamp(kRadiusShare * shorter,
                                     style.angle_radius_min,
                                     style.angle_radius_max);
        const double start = std::atan2(r1.y, r1.x);
        double sweep = std::atan2(r2.y, r2.x) - start;
        while (sweep > kPi) sweep -= 2 * kPi;
        while (sweep <= -kPi) sweep += 2 * kPi;
        g.arcs.push_back({vertex, radius, start, sweep});
        b.ray_extension(vertex, r1, a1, b1, radius);
        b.ray_extension(vertex, r2, a2, b2, radius);
        // Tangents at the ends, pointing away from the arc's middle; inward
        // from outside when the arc is too short.
        const double sign = sweep >= 0 ? 1 : -1;
        const bool room =
            radius * std::abs(sweep) >= 2 * style.arrow_length + kRoom;
        const auto tangent = [](double angle) {
          return P{-std::sin(angle), std::cos(angle)};
        };
        const double end = start + sweep;
        b.arrow(vertex + polar(start) * radius,
                tangent(start) * (room ? -sign : sign));
        b.arrow(vertex + polar(end) * radius,
                tangent(end) * (room ? sign : -sign));
        const double middle = start + sweep / 2;
        b.text(vertex + polar(middle) * radius, middle + kPi / 2);
        break;
      }
      default:
        break;
    }
    result.push_back(std::move(g));
  }
  return result;
}
}  // namespace sketchcad
